/********************************************************************************
 * Copyright (c) 2026 Contributors to the Eclipse Foundation
 *
 * See the NOTICE file(s) distributed with this work for additional
 * information regarding copyright ownership.
 *
 * This program and the accompanying materials are made available under the
 * terms of the Apache License Version 2.0 which is available at
 * https://www.apache.org/licenses/LICENSE-2.0
 *
 * SPDX-License-Identifier: Apache-2.0
 ********************************************************************************/
#include "score/mw/com/impl/bindings/someip/service_discovery_client.h"

#include "score/mw/com/impl/com_error.h"
#include "score/mw/com/impl/configuration/quality_type.h"
#include "score/mw/com/impl/configuration/service_identifier_type.h"
#include "score/mw/com/impl/configuration/service_instance_deployment.h"
#include "score/mw/com/impl/configuration/service_instance_id.h"
#include "score/mw/com/impl/configuration/service_type_deployment.h"
#include "score/mw/com/impl/configuration/someip_service_id.h"
#include "score/mw/com/impl/configuration/someip_service_instance_deployment.h"
#include "score/mw/com/impl/configuration/someip_service_instance_id.h"
#include "score/mw/com/impl/configuration/someip_service_type_deployment.h"
#include "score/mw/com/impl/enriched_instance_identifier.h"
#include "score/mw/com/impl/find_service_handle.h"
#include "score/mw/com/impl/find_service_handler.h"
#include "score/mw/com/impl/handle_type.h"
#include "score/mw/com/impl/instance_identifier.h"
#include "score/mw/com/impl/instance_specifier.h"

#include "score/message_passing/i_client_connection.h"
#include "score/message_passing/mock/client_connection_mock.h"
#include "score/message_passing/mock/client_factory_mock.h"
#include "score/os/errno.h"
#include "score/someip/sd_control_protocol/sd_control_protocol.h"

#include <score/callback.hpp>
#include <score/expected.hpp>
#include <score/memory.hpp>
#include <score/span.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <future>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace score::mw::com::impl::someip
{
namespace
{

using score::message_passing::ClientConnectionMock;
using score::message_passing::ClientConnectionMockFacade;
using score::message_passing::ClientFactoryMock;
using score::message_passing::IClientConnection;
using score::someip::sd_control_protocol::Message;
using score::someip::sd_control_protocol::Opcode;
using ::testing::_;
using ::testing::Eq;
using ::testing::NiceMock;

constexpr SomeIpServiceId kServiceId{0x1234U};
constexpr SomeIpServiceInstanceId::InstanceId kInstanceId{3U};
constexpr std::uint32_t kMajor{2U};
constexpr std::uint32_t kMinor{0x00010002U};
constexpr std::chrono::seconds kWaitTimeout{5};
constexpr std::chrono::seconds kWatchdogTimeout{30};
constexpr std::chrono::milliseconds kObservationWindow{100};

class FixtureWatchdog final
{
  public:
    FixtureWatchdog()
        : worker_{[this]() {
              if (finished_future_.wait_for(kWatchdogTimeout) != std::future_status::ready)
              {
                  // Do not invoke I/O or an installed abort handler on this hard timeout.
                  std::_Exit(EXIT_FAILURE);
              }
          }}
    {
    }

    ~FixtureWatchdog()
    {
        finished_promise_.set_value();
        worker_.join();
    }

    FixtureWatchdog(const FixtureWatchdog&) = delete;
    FixtureWatchdog(FixtureWatchdog&&) = delete;
    FixtureWatchdog& operator=(const FixtureWatchdog&) = delete;
    FixtureWatchdog& operator=(FixtureWatchdog&&) = delete;

  private:
    std::promise<void> finished_promise_{};
    std::future<void> finished_future_{finished_promise_.get_future()};
    std::thread worker_;
};

class JoinedConnection final : public ClientConnectionMockFacade
{
  public:
    JoinedConnection(ClientConnectionMock& mock, score::cpp::callback<void()> cleanup)
        : ClientConnectionMockFacade{mock}, cleanup_{std::move(cleanup)}
    {
    }

    ~JoinedConnection() override
    {
        cleanup_();
    }

    JoinedConnection(const JoinedConnection&) = delete;
    JoinedConnection(JoinedConnection&&) = delete;
    JoinedConnection& operator=(const JoinedConnection&) = delete;
    JoinedConnection& operator=(JoinedConnection&&) = delete;

  private:
    score::cpp::callback<void()> cleanup_;
};

struct HandlerObservation final
{
    std::thread::id thread_id{};
    bool handle_matches{false};
    bool instance_matches{false};
};

struct StartObservation final
{
    bool succeeded{false};
    bool binding_failure{false};
};

struct StopObservation final
{
    bool succeeded{false};
    bool handler_exit_action_seen{false};
};

struct SentMessage final
{
    Message message{};
    bool handler_exit_action_seen{false};
};

class SomeIpServiceDiscoveryClientAsyncFixture : public ::testing::Test
{
  protected:
    SomeIpServiceDiscoveryClientAsyncFixture()
    {
        ON_CALL(client_factory_mock_, Create(_, _)).WillByDefault([this](auto&&...) {
            return score::cpp::pmr::make_unique<JoinedConnection>(
                score::cpp::pmr::new_delete_resource(), connection_mock_, [this]() {
                    // Also guard connection destruction if the tested cleanup unexpectedly omits Stop().
                    ClearConnectionCallbacks();
                });
        });
        ON_CALL(connection_mock_, Start(_, _))
            .WillByDefault([this](IClientConnection::StateCallback state_callback,
                                  IClientConnection::NotifyCallback notify_callback) {
                StartConnection(std::move(state_callback), std::move(notify_callback));
            });
        ON_CALL(connection_mock_, Stop()).WillByDefault([this]() noexcept {
            // Finish any Ready/failed transition before Stop, and all notifications before Stopped.
            Join(state_worker_);
            connection_ready_.store(false, std::memory_order_release);
            if (!state_stopped_ && !state_callback_.empty())
            {
                auto state_callback = std::move(state_callback_);
                state_callback(IClientConnection::State::kStopping);
                Join(notify_worker_);
                state_callback(IClientConnection::State::kStopped);
                state_stopped_ = true;
            }
            else
            {
                Join(notify_worker_);
            }
            // Do not retain closures capturing SdClient after this connection is destroyed.
            state_callback_ = IClientConnection::StateCallback{};
            notify_callback_ = IClientConnection::NotifyCallback{};
            ++connection_stop_calls_;
        });
        ON_CALL(connection_mock_, SendWaitReply(_, _))
            .WillByDefault([this](score::cpp::span<const std::uint8_t> request, score::cpp::span<std::uint8_t> reply) {
                const bool ready_at_registration = connection_ready_.load(std::memory_order_acquire);
                const auto decoded = score::someip::sd_control_protocol::Decode(request);
                EXPECT_TRUE(decoded.has_value());
                if (decoded.has_value())
                {
                    EXPECT_THAT(decoded->opcode, Eq(Opcode::kRegister));
                }
                if (!ready_at_registration)
                {
                    registration_before_ready_.store(true);
                    return score::cpp::expected<score::cpp::span<const std::uint8_t>, score::os::Error>{
                        score::cpp::make_unexpected(score::os::Error::createFromErrno(ENOTCONN))};
                }
                Message message{};
                message.opcode = Opcode::kRegister;
                message.client_id = 7U;
                const auto buffer = score::someip::sd_control_protocol::Encode(message).value();
                std::copy(buffer.cbegin(), buffer.cend(), reply.begin());
                return score::cpp::expected<score::cpp::span<const std::uint8_t>, score::os::Error>{
                    score::cpp::span<const std::uint8_t>{reply.data(), buffer.size()}};
            });
        ON_CALL(connection_mock_, Send(_)).WillByDefault([this](score::cpp::span<const std::uint8_t> data) {
            // Capture at the first test-controlled point within the send, before decoding or locking.
            const bool exit_action_seen = handler_exit_action_reached_.load(std::memory_order_acquire);
            const auto message = score::someip::sd_control_protocol::Decode(data);
            EXPECT_TRUE(message.has_value());
            if (message.has_value())
            {
                std::lock_guard<std::mutex> lock{sent_mutex_};
                sent_messages_.push_back(SentMessage{message.value(), exit_action_seen});
            }
            return score::cpp::expected_blank<score::os::Error>{};
        });
    }

  public:
    ~SomeIpServiceDiscoveryClientAsyncFixture() override
    {
        // Fatal assertions release every gate before joining API workers, then callback workers.
        ReleaseHandler();
        ReleaseReady();
        ReleaseStopEntry();
        Join(start_worker_);
        Join(stop_worker_);
        Join(notify_worker_);
        Join(state_worker_);
    }

    SomeIpServiceDiscoveryClientAsyncFixture(const SomeIpServiceDiscoveryClientAsyncFixture&) = delete;
    SomeIpServiceDiscoveryClientAsyncFixture(SomeIpServiceDiscoveryClientAsyncFixture&&) = delete;
    SomeIpServiceDiscoveryClientAsyncFixture& operator=(const SomeIpServiceDiscoveryClientAsyncFixture&) = delete;
    SomeIpServiceDiscoveryClientAsyncFixture& operator=(SomeIpServiceDiscoveryClientAsyncFixture&&) = delete;

  protected:
    static void Join(std::thread& worker)
    {
        if (worker.joinable())
        {
            worker.join();
        }
    }

    void ClearConnectionCallbacks()
    {
        if (state_worker_.joinable() && (state_worker_.get_id() == std::this_thread::get_id()))
        {
            return;
        }
        Join(state_worker_);
        Join(notify_worker_);
        state_callback_ = IClientConnection::StateCallback{};
        notify_callback_ = IClientConnection::NotifyCallback{};
    }

    void StartConnection(IClientConnection::StateCallback state_callback,
                         IClientConnection::NotifyCallback notify_callback)
    {
        state_callback_ = std::move(state_callback);
        notify_callback_ = std::move(notify_callback);
        state_stopped_ = false;
        connection_ready_.store(false, std::memory_order_release);
        // Starting is delivered during Start; later transitions run on a worker, as on a connection failure/ready.
        state_callback_(IClientConnection::State::kStarting);
        const auto attempt = start_calls_++;
        const bool fail = fail_first_start_ && (attempt == 0U);
        const bool hold_ready = fail_first_start_ && (attempt == 1U);
        state_worker_ = std::thread{[this, fail, hold_ready]() {
            if (fail)
            {
                auto failed_connection_state_callback = std::move(state_callback_);
                failed_connection_state_callback(IClientConnection::State::kStopping);
                failed_connection_state_callback(IClientConnection::State::kStopped);
                state_stopped_ = true;
                notify_callback_ = IClientConnection::NotifyCallback{};
                return;
            }
            if (hold_ready)
            {
                ready_waiting_promise_.set_value();
                if (ready_release_future_.wait_for(kWaitTimeout) != std::future_status::ready)
                {
                    ready_wait_timed_out_.store(true);
                    return;
                }
            }
            const auto thread_id = std::this_thread::get_id();
            // The transport becomes Ready immediately before it delivers the Ready callback. Connect may
            // register before that callback returns, so marking readiness after the callback is too late.
            // This flag cannot prove that the callback has actually been entered.
            connection_ready_.store(true, std::memory_order_release);
            state_callback_(IClientConnection::State::kReady);
            ready_thread_promise_.set_value(thread_id);
        }};
    }

    void StartFirstSearch()
    {
        start_worker_ = std::thread{[this]() {
            const auto result = unit_.StartFindService(find_handle_, BlockingHandler(), SearchedInstance());
            first_start_promise_.set_value(StartObservation{
                result.has_value(), !result.has_value() && (result.error() == ComErrc::kBindingFailure)});
        }};
    }

    void StartStopWorker()
    {
        stop_worker_ = std::thread{[this]() {
            stop_worker_ready_promise_.set_value();
            if (stop_entry_future_.wait_for(kWaitTimeout) != std::future_status::ready)
            {
                stop_entry_wait_timed_out_.store(true);
                stop_finished_promise_.set_value(StopObservation{});
                return;
            }
            // The signal is immediately before the call; it cannot acknowledge entry into its private lock.
            stop_entering_promise_.set_value();
            const auto result = unit_.StopFindService(find_handle_);
            const bool exit_action_seen = handler_exit_action_reached_.load(std::memory_order_acquire);
            stop_finished_promise_.set_value(StopObservation{result.has_value(), exit_action_seen});
        }};
    }

    void ReleaseHandler()
    {
        if (!handler_released_)
        {
            handler_released_ = true;
            handler_release_promise_.set_value();
        }
    }

    void ReleaseReady()
    {
        if (!ready_released_)
        {
            ready_released_ = true;
            ready_release_promise_.set_value();
        }
    }

    void ReleaseStopEntry()
    {
        if (!stop_entry_released_)
        {
            stop_entry_released_ = true;
            stop_entry_promise_.set_value();
        }
    }

    EnrichedInstanceIdentifier SearchedInstance() const
    {
        return EnrichedInstanceIdentifier{make_InstanceIdentifier(instance_deployment_, type_deployment_)};
    }

    FindServiceHandler<HandleType> BlockingHandler()
    {
        return [this](const ServiceHandleContainer<HandleType>& handles, const FindServiceHandle handle) noexcept {
            if (handler_calls_.fetch_add(1U) != 0U)
            {
                return;
            }
            handler_observed_promise_.set_value(HandlerObservation{
                std::this_thread::get_id(),
                handle == find_handle_,
                (handles.size() == 1U) &&
                    (handles.front().GetInstanceId() == ServiceInstanceId{SomeIpServiceInstanceId{kInstanceId}})});
            handler_wait_timed_out_.store(handler_release_future_.wait_for(kWaitTimeout) != std::future_status::ready);
            // Last explicit action in the user handler, not a claim that the enclosing notification has returned.
            handler_exit_action_reached_.store(true, std::memory_order_release);
        };
    }

    void NotifyAvailability(const bool available)
    {
        Message message{};
        message.opcode = Opcode::kAvailability;
        message.service = kServiceId;
        message.instance = kInstanceId;
        message.flag = available ? 1U : 0U;
        const auto buffer = score::someip::sd_control_protocol::Encode(message).value();
        notify_callback_(score::cpp::span<const std::uint8_t>{buffer.data(), buffer.size()});
    }

    std::vector<SentMessage> SentMessages()
    {
        std::lock_guard<std::mutex> lock{sent_mutex_};
        return sent_messages_;
    }

    static void ExpectReleaseMessage(const SentMessage& sent)
    {
        EXPECT_THAT(sent.message.opcode, Eq(Opcode::kReleaseService));
        EXPECT_THAT(sent.message.service, Eq(kServiceId));
        EXPECT_THAT(sent.message.instance, Eq(kInstanceId));
    }

    // Declared first so the watchdog also covers fixture teardown and unit destruction.
    FixtureWatchdog watchdog_{};
    NiceMock<ClientConnectionMock> connection_mock_{};
    NiceMock<ClientFactoryMock> client_factory_mock_{};
    bool fail_first_start_{false};
    std::size_t start_calls_{0U};
    std::size_t connection_stop_calls_{0U};
    bool state_stopped_{true};
    IClientConnection::StateCallback state_callback_{};
    IClientConnection::NotifyCallback notify_callback_{};

    std::thread state_worker_{};
    std::thread notify_worker_{};
    std::thread stop_worker_{};
    std::thread start_worker_{};

    std::promise<void> handler_release_promise_{};
    std::shared_future<void> handler_release_future_{handler_release_promise_.get_future().share()};
    bool handler_released_{false};
    std::promise<void> ready_release_promise_{};
    std::shared_future<void> ready_release_future_{ready_release_promise_.get_future().share()};
    bool ready_released_{false};
    std::promise<void> stop_entry_promise_{};
    std::shared_future<void> stop_entry_future_{stop_entry_promise_.get_future().share()};
    bool stop_entry_released_{false};

    std::promise<StartObservation> first_start_promise_{};
    std::future<StartObservation> first_start_future_{first_start_promise_.get_future()};
    std::promise<HandlerObservation> handler_observed_promise_{};
    std::future<HandlerObservation> handler_observed_future_{handler_observed_promise_.get_future()};
    std::promise<void> notification_finished_promise_{};
    std::future<void> notification_finished_future_{notification_finished_promise_.get_future()};
    std::promise<void> post_stop_notification_finished_promise_{};
    std::future<void> post_stop_notification_finished_future_{post_stop_notification_finished_promise_.get_future()};
    std::promise<void> stop_worker_ready_promise_{};
    std::future<void> stop_worker_ready_future_{stop_worker_ready_promise_.get_future()};
    std::promise<void> stop_entering_promise_{};
    std::future<void> stop_entering_future_{stop_entering_promise_.get_future()};
    std::promise<StopObservation> stop_finished_promise_{};
    std::future<StopObservation> stop_finished_future_{stop_finished_promise_.get_future()};
    std::promise<void> ready_waiting_promise_{};
    std::future<void> ready_waiting_future_{ready_waiting_promise_.get_future()};
    std::promise<bool> retry_finished_promise_{};
    std::future<bool> retry_finished_future_{retry_finished_promise_.get_future()};
    std::promise<std::thread::id> ready_thread_promise_{};
    std::future<std::thread::id> ready_thread_future_{ready_thread_promise_.get_future()};

    std::atomic<std::size_t> handler_calls_{0U};
    std::atomic<bool> handler_exit_action_reached_{false};
    std::atomic<bool> connection_ready_{false};
    std::atomic<bool> handler_wait_timed_out_{false};
    std::atomic<bool> ready_wait_timed_out_{false};
    std::atomic<bool> stop_entry_wait_timed_out_{false};
    std::atomic<bool> registration_before_ready_{false};
    std::mutex sent_mutex_{};
    std::vector<SentMessage> sent_messages_{};

    ServiceTypeDeployment type_deployment_{SomeIpServiceTypeDeployment{kServiceId}};
    ServiceInstanceDeployment instance_deployment_{
        make_ServiceIdentifierType("SomeIpServiceDiscoveryClientAsyncTestService", kMajor, kMinor),
        SomeIpServiceInstanceDeployment{std::optional<SomeIpServiceInstanceId>{kInstanceId}},
        QualityType::kASIL_QM,
        InstanceSpecifier::Create(std::string{"/someip_service_discovery_client_async_test"}).value()};
    const FindServiceHandle find_handle_{make_FindServiceHandle(1U)};

    // Destroy the unit before its connection callbacks, deployments, and mocks.
    ServiceDiscoveryClient unit_{client_factory_mock_};
};

// Test-harness guard: an early registration must not receive a successful mock reply.
TEST_F(SomeIpServiceDiscoveryClientAsyncFixture, RegistrationProbeRejectsRequestsBeforeReady)
{
    // GIVEN the harness connection has not reached Ready.
    EXPECT_CALL(connection_mock_, SendWaitReply(_, _)).Times(1);
    Message request{};
    request.opcode = Opcode::kRegister;
    const auto buffer = score::someip::sd_control_protocol::Encode(request).value();
    score::someip::sd_control_protocol::Buffer reply{};

    // WHEN a synthetic registration round-trip bypasses the client.
    const auto result =
        connection_mock_.SendWaitReply(score::cpp::span<const std::uint8_t>{buffer.data(), buffer.size()},
                                       score::cpp::span<std::uint8_t>{reply.data(), reply.size()});

    // THEN the probe rejects it and records registration before readiness.
    EXPECT_FALSE(result.has_value());
    EXPECT_TRUE(registration_before_ready_.load());
}

// Test-harness guard: a synthetic release while the handler is gated is accepted.
// A real stop may send then, provided that it still waits for the handler before returning.
TEST_F(SomeIpServiceDiscoveryClientAsyncFixture, ReleaseProbeDetectsSendBeforeHandlerExitAction)
{
    // GIVEN a registered search whose worker handler can be held at its exit-action gate.
    EXPECT_CALL(client_factory_mock_, Create(_, _)).Times(1);
    EXPECT_CALL(connection_mock_, SendWaitReply(_, _)).Times(1);
    StartFirstSearch();
    ASSERT_EQ(first_start_future_.wait_for(kWaitTimeout), std::future_status::ready);
    Join(start_worker_);
    Join(state_worker_);
    ASSERT_TRUE(first_start_future_.get().succeeded);
    ASSERT_FALSE(notify_callback_.empty());

    notify_worker_ = std::thread{[this]() {
        NotifyAvailability(true);
        notification_finished_promise_.set_value();
    }};
    ASSERT_EQ(handler_observed_future_.wait_for(kWaitTimeout), std::future_status::ready);
    // WHEN a synthetic release is sent while that handler is still active.
    Message release_during_handler{};
    release_during_handler.opcode = Opcode::kReleaseService;
    release_during_handler.service = kServiceId;
    release_during_handler.instance = kInstanceId;
    const auto buffer = score::someip::sd_control_protocol::Encode(release_during_handler).value();
    ASSERT_TRUE(connection_mock_.Send(score::cpp::span<const std::uint8_t>{buffer.data(), buffer.size()}).has_value());
    // THEN the send probe records that the handler's exit action has not happened.
    const auto messages_during_handler = SentMessages();
    ASSERT_EQ(messages_during_handler.size(), 2U);
    ExpectReleaseMessage(messages_during_handler[1]);
    EXPECT_FALSE(messages_during_handler[1].handler_exit_action_seen);

    // WHEN the handler is released and a real stop runs, THEN its release sees the exit action.
    ReleaseHandler();
    ASSERT_EQ(notification_finished_future_.wait_for(kWaitTimeout), std::future_status::ready);
    Join(notify_worker_);
    StartStopWorker();
    ASSERT_EQ(stop_worker_ready_future_.wait_for(kWaitTimeout), std::future_status::ready);
    ReleaseStopEntry();
    ASSERT_EQ(stop_entering_future_.wait_for(kWaitTimeout), std::future_status::ready);
    ASSERT_EQ(stop_finished_future_.wait_for(kWaitTimeout), std::future_status::ready);
    EXPECT_TRUE(stop_finished_future_.get().succeeded);
    Join(stop_worker_);
    const auto messages = SentMessages();
    ASSERT_EQ(messages.size(), 3U);
    EXPECT_THAT(messages[2].message.opcode, Eq(Opcode::kReleaseService));
    EXPECT_TRUE(messages[2].handler_exit_action_seen);
    EXPECT_FALSE(handler_wait_timed_out_.load());
}

// Verifies: REQ-SOMEIP-SD-TBD, ASIL QM.
TEST_F(SomeIpServiceDiscoveryClientAsyncFixture, StopWaitsForWorkerHandlerAndPreventsLaterNotifications)
{
    // GIVEN a search registered after asynchronous connection readiness.
    EXPECT_CALL(client_factory_mock_, Create(_, _)).Times(1);
    EXPECT_CALL(connection_mock_, SendWaitReply(_, _)).Times(1);
    StartFirstSearch();
    ASSERT_EQ(first_start_future_.wait_for(kWaitTimeout), std::future_status::ready);
    Join(start_worker_);
    Join(state_worker_);
    ASSERT_TRUE(first_start_future_.get().succeeded);
    ASSERT_FALSE(notify_callback_.empty());
    EXPECT_FALSE(registration_before_ready_.load());

    // GIVEN a notification running a handler on the connection worker, keep the handler active.
    notify_worker_ = std::thread{[this]() {
        NotifyAvailability(true);
        notification_finished_promise_.set_value();
    }};
    const auto notify_thread_id = notify_worker_.get_id();
    ASSERT_EQ(handler_observed_future_.wait_for(kWaitTimeout), std::future_status::ready);
    const auto observation = handler_observed_future_.get();
    EXPECT_THAT(observation.thread_id, Eq(notify_thread_id));
    EXPECT_NE(observation.thread_id, std::this_thread::get_id());
    EXPECT_TRUE(observation.handle_matches);
    EXPECT_TRUE(observation.instance_matches);

    // WHEN another worker attempts to stop, the pre-call signal alone cannot prove entry into StopFindService.
    StartStopWorker();
    EXPECT_NE(stop_worker_.get_id(), notify_thread_id);
    ASSERT_EQ(stop_worker_ready_future_.wait_for(kWaitTimeout), std::future_status::ready);
    ReleaseStopEntry();
    ASSERT_EQ(stop_entering_future_.wait_for(kWaitTimeout), std::future_status::ready);
    EXPECT_THAT(stop_finished_future_.wait_for(kObservationWindow), Eq(std::future_status::timeout));
    EXPECT_FALSE(handler_exit_action_reached_.load(std::memory_order_acquire));

    // WHEN the handler is released, THEN stop completes having observed its last explicit action.
    ReleaseHandler();
    ASSERT_EQ(stop_finished_future_.wait_for(kWaitTimeout), std::future_status::ready);
    const auto stop_observation = stop_finished_future_.get();
    EXPECT_TRUE(stop_observation.succeeded);
    // This is the handler's last test action, not an observation of its return.
    EXPECT_TRUE(stop_observation.handler_exit_action_seen);
    Join(stop_worker_);
    ASSERT_EQ(notification_finished_future_.wait_for(kWaitTimeout), std::future_status::ready);
    Join(notify_worker_);

    // THEN later availability changes are processed but cannot reach the stopped search.
    notify_worker_ = std::thread{[this]() {
        NotifyAvailability(false);
        NotifyAvailability(true);
        post_stop_notification_finished_promise_.set_value();
    }};
    ASSERT_EQ(post_stop_notification_finished_future_.wait_for(kWaitTimeout), std::future_status::ready);
    Join(notify_worker_);
    EXPECT_THAT(handler_calls_.load(), Eq(1U));
    EXPECT_FALSE(handler_wait_timed_out_.load());
    EXPECT_FALSE(stop_entry_wait_timed_out_.load());

    const auto messages = SentMessages();
    ASSERT_EQ(messages.size(), 2U);
    EXPECT_THAT(messages[0].message.opcode, Eq(Opcode::kRequestService));
    ExpectReleaseMessage(messages[1]);
}

// Verifies: REQ-SOMEIP-SD-TBD, ASIL QM.
TEST_F(SomeIpServiceDiscoveryClientAsyncFixture, ConcurrentCallerRetriesAfterFailedRegistration)
{
    // GIVEN a first registration held at a gate that will return a transport error.
    std::promise<void> registration_entered{};
    auto registration_entered_future = registration_entered.get_future();
    std::promise<void> release_registration{};
    auto release_registration_future = release_registration.get_future();
    std::promise<void> second_call_entering{};
    auto second_call_entering_future = second_call_entering.get_future();

    ON_CALL(connection_mock_, Start(_, _))
        .WillByDefault(
            [this](IClientConnection::StateCallback state_callback, IClientConnection::NotifyCallback notify_callback) {
                state_callback_ = std::move(state_callback);
                notify_callback_ = std::move(notify_callback);
                state_stopped_ = false;
                state_callback_(IClientConnection::State::kStarting);
                connection_ready_.store(true, std::memory_order_release);
                state_callback_(IClientConnection::State::kReady);
            });
    EXPECT_CALL(client_factory_mock_, Create(_, _)).Times(2);
    EXPECT_CALL(connection_mock_, SendWaitReply(_, _))
        .WillOnce([&](auto&&...) {
            registration_entered.set_value();
            EXPECT_THAT(release_registration_future.wait_for(kWaitTimeout), Eq(std::future_status::ready));
            return score::cpp::expected<score::cpp::span<const std::uint8_t>, score::os::Error>{
                score::cpp::make_unexpected(score::os::Error::createFromErrno(EPIPE))};
        })
        .WillOnce(::testing::DoDefault());

    // WHEN another offer caller attempts to connect while the first registration is pending.
    auto first = std::async(std::launch::async, [this]() {
        return unit_.OfferService(make_InstanceIdentifier(instance_deployment_, type_deployment_)).has_value();
    });
    const auto registration_status = registration_entered_future.wait_for(kWaitTimeout);
    EXPECT_THAT(registration_status, Eq(std::future_status::ready));
    auto second = std::async(std::launch::async, [this, &second_call_entering]() {
        second_call_entering.set_value();
        return unit_.OfferService(make_InstanceIdentifier(instance_deployment_, type_deployment_)).has_value();
    });
    EXPECT_THAT(second_call_entering_future.wait_for(kWaitTimeout), Eq(std::future_status::ready));
    // The pre-call signal does not itself prove the second caller has reached the connection mutex.
    EXPECT_THAT(second.wait_for(kObservationWindow), Eq(std::future_status::timeout));
    release_registration.set_value();

    // THEN releasing registration fails the first call but lets the second reconnect and send one offer.
    ASSERT_THAT(first.wait_for(kWaitTimeout), Eq(std::future_status::ready));
    ASSERT_THAT(second.wait_for(kWaitTimeout), Eq(std::future_status::ready));
    EXPECT_FALSE(first.get());
    EXPECT_TRUE(second.get());
    const auto messages = SentMessages();
    ASSERT_EQ(messages.size(), 1U);
    EXPECT_THAT(messages.front().message.opcode, Eq(Opcode::kOfferService));
}

// Verifies: REQ-SOMEIP-SD-TBD, ASIL QM.
TEST_F(SomeIpServiceDiscoveryClientAsyncFixture, RetryWaitsForAsynchronousReadyAfterStoppedConnection)
{
    fail_first_start_ = true;
    EXPECT_CALL(client_factory_mock_, Create(_, _)).Times(2);
    EXPECT_CALL(connection_mock_, SendWaitReply(_, _)).Times(1);

    // GIVEN a failed connection that reaches Stopped and is closed.
    StartFirstSearch();
    ASSERT_EQ(first_start_future_.wait_for(kWaitTimeout), std::future_status::ready);
    Join(start_worker_);
    Join(state_worker_);
    const auto first_result = first_start_future_.get();
    ASSERT_FALSE(first_result.succeeded);
    EXPECT_TRUE(first_result.binding_failure);
    ASSERT_TRUE(state_stopped_);
    ASSERT_TRUE(state_callback_.empty());
    ASSERT_TRUE(notify_callback_.empty());
    EXPECT_TRUE(SentMessages().empty());

    // WHEN retrying, Starting is synchronous but Ready is held on a separate connection worker.
    // The test cannot observe whether Connect has entered its wait before Ready is released.
    start_worker_ = std::thread{[this]() {
        const auto result = unit_.StartFindService(find_handle_, BlockingHandler(), SearchedInstance());
        retry_finished_promise_.set_value(result.has_value());
    }};
    const auto retry_thread_id = start_worker_.get_id();
    const auto ready_wait_status = ready_waiting_future_.wait_for(kWaitTimeout);
    const bool ready_before_release = connection_ready_.load(std::memory_order_acquire);
    // Release before reporting assertions to minimize time spent against the binding's fixed deadline.
    ReleaseReady();
    ASSERT_EQ(ready_wait_status, std::future_status::ready);
    EXPECT_FALSE(ready_before_release);
    ASSERT_EQ(retry_finished_future_.wait_for(kWaitTimeout), std::future_status::ready);
    const bool retry_succeeded = retry_finished_future_.get();
    Join(start_worker_);
    Join(state_worker_);
    EXPECT_FALSE(registration_before_ready_.load());
    ASSERT_TRUE(retry_succeeded);
    ASSERT_EQ(ready_thread_future_.wait_for(kWaitTimeout), std::future_status::ready);
    const auto ready_thread_id = ready_thread_future_.get();
    EXPECT_NE(ready_thread_id, retry_thread_id);
    EXPECT_NE(ready_thread_id, std::this_thread::get_id());
    EXPECT_FALSE(ready_wait_timed_out_.load());
    EXPECT_THAT(start_calls_, Eq(2U));

    // THEN the retried search is functional and receives an actual availability notification.
    ASSERT_FALSE(notify_callback_.empty());
    ReleaseHandler();
    notify_worker_ = std::thread{[this]() {
        NotifyAvailability(true);
        notification_finished_promise_.set_value();
    }};
    const auto notify_thread_id = notify_worker_.get_id();
    ASSERT_EQ(handler_observed_future_.wait_for(kWaitTimeout), std::future_status::ready);
    const auto observation = handler_observed_future_.get();
    EXPECT_THAT(observation.thread_id, Eq(notify_thread_id));
    EXPECT_TRUE(observation.handle_matches);
    EXPECT_TRUE(observation.instance_matches);
    ASSERT_EQ(notification_finished_future_.wait_for(kWaitTimeout), std::future_status::ready);
    Join(notify_worker_);
    EXPECT_THAT(handler_calls_.load(), Eq(1U));
    EXPECT_FALSE(handler_wait_timed_out_.load());
    StartStopWorker();
    ASSERT_EQ(stop_worker_ready_future_.wait_for(kWaitTimeout), std::future_status::ready);
    ReleaseStopEntry();
    ASSERT_EQ(stop_entering_future_.wait_for(kWaitTimeout), std::future_status::ready);
    ASSERT_EQ(stop_finished_future_.wait_for(kWaitTimeout), std::future_status::ready);
    EXPECT_TRUE(stop_finished_future_.get().succeeded);
    Join(stop_worker_);

    const auto messages = SentMessages();
    ASSERT_EQ(messages.size(), 2U);
    EXPECT_THAT(messages[0].message.opcode, Eq(Opcode::kRequestService));
    EXPECT_THAT(messages[0].message.service, Eq(kServiceId));
    EXPECT_THAT(messages[0].message.instance, Eq(kInstanceId));
    EXPECT_THAT(messages[1].message.opcode, Eq(Opcode::kReleaseService));
}

}  // namespace
}  // namespace score::mw::com::impl::someip
