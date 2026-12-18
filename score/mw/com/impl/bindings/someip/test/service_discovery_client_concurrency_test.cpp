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

#include "score/message_passing/i_client_connection.h"
#include "score/message_passing/mock/client_connection_mock.h"
#include "score/message_passing/mock/client_factory_mock.h"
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
#include "score/mw/com/impl/i_service_discovery.h"
#include "score/mw/com/impl/instance_identifier.h"
#include "score/mw/com/impl/instance_specifier.h"
#include "score/os/errno.h"
#include "score/result/result.h"
#include "score/someip/sd_control_protocol/sd_control_protocol.h"

#include <score/expected.hpp>
#include <score/memory.hpp>
#include <score/span.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest-spi.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <future>
#include <initializer_list>
#include <iterator>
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
constexpr std::chrono::seconds kWaitTimeout{5};
constexpr std::chrono::seconds kGateTimeout{15};
constexpr std::chrono::seconds kWatchdogTimeout{30};
constexpr std::chrono::milliseconds kObservationWindow{100};

// Teardown releases test gates before joining, but cannot cancel a deadlocked production call.
// On timeout this helper terminates the process; it does not join that worker.
void Join(std::future<void>& worker)
{
    if (worker.valid())
    {
        if (worker.wait_for(kWaitTimeout) != std::future_status::ready)
        {
            std::fputs("Test worker did not finish during cleanup; terminating.\n", stderr);
            std::fflush(stderr);
            std::_Exit(EXIT_FAILURE);
        }
        worker.get();
    }
}

// Last-resort diagnostic for a unit deadlock, not a substitute for releasing gates and joining the workers.
class Watchdog final
{
  public:
    Watchdog()
        : worker_{std::async(std::launch::async, [this]() {
              if (finished_.wait_for(kWatchdogTimeout) != std::future_status::ready)
              {
                  std::fputs("Test watchdog expired; a thread did not reach cleanup.\n", stderr);
                  std::fflush(stderr);
                  std::_Exit(EXIT_FAILURE);
              }
          })}
    {
    }

    ~Watchdog()
    {
        finished_promise_.set_value();
        Join(worker_);
    }

    Watchdog(const Watchdog&) = delete;
    Watchdog(Watchdog&&) = delete;
    Watchdog& operator=(const Watchdog&) = delete;
    Watchdog& operator=(Watchdog&&) = delete;

  private:
    std::promise<void> finished_promise_{};
    std::future<void> finished_{finished_promise_.get_future()};
    std::future<void> worker_;
};

class Gate final
{
  public:
    void ArriveAndWait()
    {
        std::unique_lock<std::mutex> lock{mutex_};
        arrived_ = true;
        condition_.notify_all();
        timed_out_ = !condition_.wait_for(lock, kGateTimeout, [this]() {
            return open_;
        });
    }

    bool WaitForArrival()
    {
        std::unique_lock<std::mutex> lock{mutex_};
        return condition_.wait_for(lock, kWaitTimeout, [this]() {
            return arrived_;
        });
    }

    void Open()
    {
        std::lock_guard<std::mutex> lock{mutex_};
        open_ = true;
        condition_.notify_all();
    }

    bool TimedOut()
    {
        std::lock_guard<std::mutex> lock{mutex_};
        return timed_out_;
    }

  private:
    std::mutex mutex_{};
    std::condition_variable condition_{};
    bool arrived_{false};
    bool open_{false};
    bool timed_out_{false};
};

struct PeerSnapshot final
{
    bool requested{false};
    bool offered{false};
    std::size_t processed{0U};
    std::vector<bool> queued{};
    std::vector<Opcode> sent{};
};

// A controlled peer for one specific service and instance. It assumes that the daemon receives successful sends in
// order and emits a notification for each offer transition while the request is active. The repository contains no SD
// daemon implementation establishing those semantics. In particular Send itself is not a daemon acknowledgement.
//
// The peer never invokes a notification from Send: one worker drains the encoded notifications in FIFO order, just
// as the Unix-domain connection invokes NOTIFY inline on its engine thread. A gate is before Notify, not in the unit.
class FifoPeer final
{
  public:
    FifoPeer(Gate& notification_gate, Gate& handler_gate)
        : notification_gate_{notification_gate}, handler_gate_{handler_gate}
    {
    }

    ~FifoPeer()
    {
        Stop();
    }

    FifoPeer(const FifoPeer&) = delete;
    FifoPeer(FifoPeer&&) = delete;
    FifoPeer& operator=(const FifoPeer&) = delete;
    FifoPeer& operator=(FifoPeer&&) = delete;

    void Start(IClientConnection::StateCallback state, IClientConnection::NotifyCallback notify)
    {
        state_callback_ = std::move(state);
        notify_callback_ = std::move(notify);
        state_callback_(IClientConnection::State::kStarting);
        worker_ = std::async(std::launch::async, [this]() {
            Run();
        });
    }

    void Stop()
    {
        if (!worker_.valid())
        {
            return;
        }
        {
            std::lock_guard<std::mutex> lock{mutex_};
            stopping_ = true;
            ready_ = false;
        }
        notification_gate_.Open();
        handler_gate_.Open();
        condition_.notify_all();
        Join(worker_);
        state_callback_ = IClientConnection::StateCallback{};
        notify_callback_ = IClientConnection::NotifyCallback{};
    }

    score::cpp::expected_blank<score::os::Error> Send(const score::cpp::span<const std::uint8_t> data)
    {
        const auto message = score::someip::sd_control_protocol::Decode(data);
        EXPECT_TRUE(message.has_value());
        if (!message.has_value())
        {
            return score::cpp::make_unexpected(score::os::Error::createFromErrno(EINVAL));
        }
        EXPECT_THAT(message->service, Eq(kServiceId));
        EXPECT_THAT(message->instance, Eq(kInstanceId));
        std::lock_guard<std::mutex> lock{mutex_};
        if (!ready_ || stopping_)
        {
            return score::cpp::make_unexpected(score::os::Error::createFromErrno(ENOTCONN));
        }
        sent_.push_back(message->opcode);
        switch (message->opcode)
        {
            case Opcode::kRequestService:
                requested_ = true;
                if (offered_)
                {
                    Enqueue(true);
                }
                break;
            case Opcode::kReleaseService:
                requested_ = false;
                break;
            case Opcode::kOfferService:
                if (!offered_ && requested_)
                {
                    Enqueue(true);
                }
                offered_ = true;
                break;
            case Opcode::kStopOfferService:
                if (offered_ && requested_)
                {
                    Enqueue(false);
                }
                offered_ = false;
                break;
            case Opcode::kRegister:
            case Opcode::kSubscribe:
            case Opcode::kUnsubscribe:
            case Opcode::kAvailability:
            case Opcode::kSubscriptionState:
            default:
                ADD_FAILURE() << "Unexpected peer command";
                return score::cpp::make_unexpected(score::os::Error::createFromErrno(EINVAL));
        }
        condition_.notify_all();
        return {};
    }

    void GateNext(const bool available)
    {
        std::lock_guard<std::mutex> lock{mutex_};
        (available ? gate_available_ : gate_withdrawal_) = true;
    }

    bool WaitForProcessed(const std::size_t count)
    {
        std::unique_lock<std::mutex> lock{mutex_};
        return condition_.wait_for(lock, kWaitTimeout, [this, count]() {
            return processed_ >= count;
        });
    }

    PeerSnapshot Snapshot()
    {
        std::lock_guard<std::mutex> lock{mutex_};
        return PeerSnapshot{requested_, offered_, processed_, queued_, sent_};
    }

    bool Ready()
    {
        std::lock_guard<std::mutex> lock{mutex_};
        return ready_ && !stopping_;
    }

    std::thread::id WorkerId()
    {
        std::lock_guard<std::mutex> lock{mutex_};
        return worker_id_;
    }

  private:
    struct Notification final
    {
        score::someip::sd_control_protocol::Buffer buffer{};
        bool gated{false};
    };

    // Called with mutex_ held.
    void Enqueue(const bool available)
    {
        Message message{};
        message.opcode = Opcode::kAvailability;
        message.service = kServiceId;
        message.instance = kInstanceId;
        message.flag = available ? 1U : 0U;
        auto& gated = available ? gate_available_ : gate_withdrawal_;
        pending_.push_back(Notification{score::someip::sd_control_protocol::Encode(message).value(), gated});
        gated = false;
        queued_.push_back(available);
    }

    void Run()
    {
        bool announce_ready{false};
        {
            std::lock_guard<std::mutex> lock{mutex_};
            worker_id_ = std::this_thread::get_id();
            announce_ready = !stopping_;
            ready_ = announce_ready;
        }
        if (announce_ready)
        {
            state_callback_(IClientConnection::State::kReady);
        }

        for (;;)
        {
            Notification notification{};
            {
                std::unique_lock<std::mutex> lock{mutex_};
                if (!condition_.wait_for(lock, kGateTimeout, [this]() {
                        return stopping_ || !pending_.empty();
                    }))
                {
                    ADD_FAILURE() << "Timed out waiting for peer work or shutdown";
                    stopping_ = true;
                    ready_ = false;
                }
                if (stopping_)
                {
                    break;
                }
                notification = pending_.front();
                pending_.pop_front();
            }
            if (notification.gated)
            {
                notification_gate_.ArriveAndWait();
            }
            {
                std::lock_guard<std::mutex> lock{mutex_};
                if (stopping_)
                {
                    break;
                }
            }
            notify_callback_(
                score::cpp::span<const std::uint8_t>{notification.buffer.data(), notification.buffer.size()});
            {
                std::lock_guard<std::mutex> lock{mutex_};
                ++processed_;
            }
            condition_.notify_all();
        }
        // All callbacks after Starting use this worker, so Stopping follows any in-flight Ready/Notify callback.
        state_callback_(IClientConnection::State::kStopping);
        state_callback_(IClientConnection::State::kStopped);
    }

    Gate& notification_gate_;
    Gate& handler_gate_;
    std::mutex mutex_{};
    std::condition_variable condition_{};
    bool stopping_{false};
    bool ready_{false};
    bool requested_{false};
    bool offered_{false};
    std::size_t processed_{0U};
    std::deque<Notification> pending_{};
    std::vector<bool> queued_{};
    std::vector<Opcode> sent_{};
    bool gate_available_{false};
    bool gate_withdrawal_{false};
    IClientConnection::StateCallback state_callback_{};
    IClientConnection::NotifyCallback notify_callback_{};
    std::thread::id worker_id_{};
    std::future<void> worker_{};
};

enum class Search : std::uint8_t
{
    kAnchor,
    kFirst,
    kSecond,
};

struct Observation final
{
    Search search;
    bool available;
    bool valid;
    std::thread::id thread;
};

struct StopResult final
{
    bool succeeded{false};
    bool handler_exit_seen{false};
};

class SomeIpServiceDiscoveryConcurrencyFixture : public ::testing::Test
{
  protected:
    SomeIpServiceDiscoveryConcurrencyFixture()
    {
        ON_CALL(factory_, Create(_, _)).WillByDefault([this](auto&&...) {
            return score::cpp::pmr::make_unique<ClientConnectionMockFacade>(score::cpp::pmr::new_delete_resource(),
                                                                            connection_);
        });
        ON_CALL(connection_, Start(_, _))
            .WillByDefault([this](IClientConnection::StateCallback state, IClientConnection::NotifyCallback notify) {
                peer_.Start(std::move(state), std::move(notify));
            });
        ON_CALL(connection_, Stop()).WillByDefault([this]() noexcept {
            peer_.Stop();
        });
        ON_CALL(connection_, Send(_)).WillByDefault([this](const score::cpp::span<const std::uint8_t> data) {
            return peer_.Send(data);
        });
        ON_CALL(connection_, SendWaitReply(_, _))
            .WillByDefault(
                [this](const score::cpp::span<const std::uint8_t> request, const score::cpp::span<std::uint8_t> reply) {
                    const auto decoded = score::someip::sd_control_protocol::Decode(request);
                    EXPECT_TRUE(decoded.has_value());
                    if (!peer_.Ready() || !decoded.has_value() || (decoded->opcode != Opcode::kRegister))
                    {
                        return score::cpp::expected<score::cpp::span<const std::uint8_t>, score::os::Error>{
                            score::cpp::make_unexpected(score::os::Error::createFromErrno(EINVAL))};
                    }
                    Message response{};
                    response.opcode = Opcode::kRegister;
                    response.client_id = 7U;
                    const auto buffer = score::someip::sd_control_protocol::Encode(response).value();
                    std::copy(buffer.cbegin(), buffer.cend(), reply.begin());
                    return score::cpp::expected<score::cpp::span<const std::uint8_t>, score::os::Error>{
                        score::cpp::span<const std::uint8_t>{reply.data(), buffer.size()}};
                });
    }

  public:
    ~SomeIpServiceDiscoveryConcurrencyFixture() override
    {
        StopWorkers();
    }

    SomeIpServiceDiscoveryConcurrencyFixture(const SomeIpServiceDiscoveryConcurrencyFixture&) = delete;
    SomeIpServiceDiscoveryConcurrencyFixture(SomeIpServiceDiscoveryConcurrencyFixture&&) = delete;
    SomeIpServiceDiscoveryConcurrencyFixture& operator=(const SomeIpServiceDiscoveryConcurrencyFixture&) = delete;
    SomeIpServiceDiscoveryConcurrencyFixture& operator=(SomeIpServiceDiscoveryConcurrencyFixture&&) = delete;

  protected:
    void TearDown() override
    {
        StopWorkers();
    }

    void StopWorkers()
    {
        // GoogleTest calls TearDown after fatal assertions, while even the derived test object is still alive.
        notification_gate_.Open();
        handler_gate_.Open();
        Join(api_worker_);
        peer_.Stop();
    }

    EnrichedInstanceIdentifier Target() const
    {
        return EnrichedInstanceIdentifier{make_InstanceIdentifier(instance_deployment_, type_deployment_)};
    }

    Result<void> Start(const FindServiceHandle handle, FindServiceHandler<HandleType> handler)
    {
        return unit_.StartFindService(handle, std::move(handler), Target());
    }

    Result<void> Offer()
    {
        return unit_.OfferService(make_InstanceIdentifier(instance_deployment_, type_deployment_));
    }

    Result<void> Withdraw()
    {
        return unit_.StopOfferService(make_InstanceIdentifier(instance_deployment_, type_deployment_),
                                      IServiceDiscovery::QualityTypeSelector::kBoth);
    }

    void Observe(const Search search,
                 const FindServiceHandle expected,
                 const ServiceHandleContainer<HandleType>& handles,
                 const FindServiceHandle actual)
    {
        const bool instance_matches =
            handles.empty() || ((handles.size() == 1U) && (handles.front().GetInstanceId() ==
                                                           ServiceInstanceId{SomeIpServiceInstanceId{kInstanceId}}));
        std::lock_guard<std::mutex> lock{observations_mutex_};
        observations_.push_back(Observation{
            search, !handles.empty(), (actual == expected) && instance_matches, std::this_thread::get_id()});
    }

    FindServiceHandler<HandleType> RecordingHandler(const Search search, const FindServiceHandle expected)
    {
        return [this, search, expected](const ServiceHandleContainer<HandleType>& handles,
                                        const FindServiceHandle actual) noexcept {
            Observe(search, expected, handles, actual);
        };
    }

    std::vector<Observation> ObservationsFor(const Search search)
    {
        std::vector<Observation> found{};
        {
            std::lock_guard<std::mutex> lock{observations_mutex_};
            std::copy_if(observations_.cbegin(), observations_.cend(), std::back_inserter(found), [search](auto& item) {
                return item.search == search;
            });
        }
        return found;
    }

    void ExpectObservations(const Search search,
                            const std::initializer_list<bool> expected,
                            const std::optional<std::thread::id> thread = std::nullopt)
    {
        const auto found = ObservationsFor(search);
        std::vector<bool> availability{};
        for (const auto& item : found)
        {
            availability.push_back(item.available);
            EXPECT_TRUE(item.valid);
            if (thread.has_value())
            {
                EXPECT_THAT(item.thread, Eq(thread.value()));
            }
        }
        EXPECT_THAT(availability, Eq(std::vector<bool>(expected)));
    }

    void ReplaceFromHandler(const ServiceHandleContainer<HandleType>& handles, const FindServiceHandle handle)
    {
        Observe(Search::kFirst, first_, handles, handle);
        const bool stopped = unit_.StopFindService(handle).has_value();
        const bool withdrew = Withdraw().has_value();
        const bool reoffered = Offer().has_value();
        const bool started = Start(second_, RecordingHandler(Search::kSecond, second_)).has_value();
        reentrant_succeeded_.store(stopped && withdrew && reoffered && started);
    }

    // The watchdog diagnoses a unit deadlock that prevents cooperative teardown from being reached.
    Watchdog watchdog_{};
    Gate notification_gate_{};
    Gate handler_gate_{};
    NiceMock<ClientConnectionMock> connection_{};
    NiceMock<ClientFactoryMock> factory_{};
    FifoPeer peer_{notification_gate_, handler_gate_};
    std::future<void> api_worker_{};
    std::promise<void> api_entering_promise_{};
    std::future<void> api_entering_{api_entering_promise_.get_future()};
    std::promise<bool> start_result_promise_{};
    std::future<bool> start_result_{start_result_promise_.get_future()};
    std::promise<StopResult> stop_result_promise_{};
    std::future<StopResult> stop_result_{stop_result_promise_.get_future()};
    std::atomic<bool> handler_exit_seen_{false};
    std::atomic<bool> stopping_seen_{false};
    std::atomic<bool> stopped_seen_{false};
    std::atomic<bool> reentrant_succeeded_{false};
    std::atomic<bool> reentrant_attempted_{false};
    std::mutex observations_mutex_{};
    std::vector<Observation> observations_{};
    ServiceTypeDeployment type_deployment_{SomeIpServiceTypeDeployment{kServiceId}};
    ServiceInstanceDeployment instance_deployment_{
        make_ServiceIdentifierType("SomeIpServiceDiscoveryConcurrencyTestService", 2U, 0x00010002U),
        SomeIpServiceInstanceDeployment{std::optional<SomeIpServiceInstanceId>{kInstanceId}},
        QualityType::kASIL_QM,
        InstanceSpecifier::Create(std::string{"/someip_service_discovery_concurrency_test"}).value()};
    const FindServiceHandle anchor_{make_FindServiceHandle(1U)};
    const FindServiceHandle first_{make_FindServiceHandle(2U)};
    const FindServiceHandle second_{make_FindServiceHandle(3U)};

    // The unit and its connection are destroyed before the observations, gates, peer, and mocks.
    ServiceDiscoveryClient unit_{factory_};
};

// Harness regressions support the scenarios; the ID is a placeholder, not formal Lobster coverage.
// Verifies: REQ-SOMEIP-SD-TBD
// ASIL: QM
TEST_F(SomeIpServiceDiscoveryConcurrencyFixture, PeerStopReleasesReadyGateAndWaitsForStopped)
{
    // GIVEN the peer worker is gated inside its Ready callback and records shutdown ordering.
    peer_.Start(
        [this](const IClientConnection::State state) {
            if (state == IClientConnection::State::kReady)
            {
                handler_gate_.ArriveAndWait();
                handler_exit_seen_.store(true);
            }
            if (state == IClientConnection::State::kStopping)
            {
                EXPECT_TRUE(handler_exit_seen_.load());
                stopping_seen_.store(true);
            }
            if (state == IClientConnection::State::kStopped)
            {
                EXPECT_TRUE(handler_exit_seen_.load());
                EXPECT_TRUE(stopping_seen_.load());
                stopped_seen_.store(true);
            }
        },
        [](score::cpp::span<const std::uint8_t>) {});
    ASSERT_TRUE(handler_gate_.WaitForArrival());
    // WHEN another worker stops the peer.
    api_worker_ = std::async(std::launch::async, [this]() {
        peer_.Stop();
        start_result_promise_.set_value(stopped_seen_.load());
    });
    // THEN Stop releases Ready and joins after ordered Stopping and Stopped callbacks.
    ASSERT_EQ(start_result_.wait_for(kWaitTimeout), std::future_status::ready);
    EXPECT_TRUE(start_result_.get());
    Join(api_worker_);
    EXPECT_FALSE(handler_gate_.TimedOut());
}

// Verifies: REQ-SOMEIP-SD-TBD
// ASIL: QM
TEST_F(SomeIpServiceDiscoveryConcurrencyFixture, PeerStopReleasesPreDispatchGateAndJoins)
{
    // GIVEN an offered search with availability gated before notification dispatch.
    ASSERT_TRUE(Start(first_, RecordingHandler(Search::kFirst, first_)).has_value());
    peer_.GateNext(true);
    ASSERT_TRUE(Offer().has_value());
    ASSERT_TRUE(notification_gate_.WaitForArrival());
    // WHEN another worker stops the peer.
    api_worker_ = std::async(std::launch::async, [this]() {
        peer_.Stop();
        start_result_promise_.set_value(true);
    });
    // THEN the gate is released and the peer joins without dispatching the pending handler.
    ASSERT_EQ(start_result_.wait_for(kWaitTimeout), std::future_status::ready);
    EXPECT_TRUE(start_result_.get());
    Join(api_worker_);
    EXPECT_FALSE(notification_gate_.TimedOut());
    ExpectObservations(Search::kFirst, {});
}

// Verifies: REQ-SOMEIP-SD-TBD
// ASIL: QM
TEST_F(SomeIpServiceDiscoveryConcurrencyFixture, PeerStopReleasesHandlerGateAndJoins)
{
    // GIVEN an offered search gated inside its running notification handler.
    ASSERT_TRUE(
        Start(first_,
              [this](const ServiceHandleContainer<HandleType>& handles, const FindServiceHandle handle) noexcept {
                  Observe(Search::kFirst, first_, handles, handle);
                  handler_gate_.ArriveAndWait();
                  handler_exit_seen_.store(true);
              })
            .has_value());
    ASSERT_TRUE(Offer().has_value());
    ASSERT_TRUE(handler_gate_.WaitForArrival());
    // WHEN another worker stops the peer.
    api_worker_ = std::async(std::launch::async, [this]() {
        peer_.Stop();
        start_result_promise_.set_value(handler_exit_seen_.load());
    });
    // THEN Stop releases the handler and joins after its exit action, with one availability observation.
    ASSERT_EQ(start_result_.wait_for(kWaitTimeout), std::future_status::ready);
    EXPECT_TRUE(start_result_.get());
    Join(api_worker_);
    EXPECT_FALSE(handler_gate_.TimedOut());
    ExpectObservations(Search::kFirst, {true});
}

// Verifies: REQ-SOMEIP-SD-TBD
// ASIL: QM
TEST_F(SomeIpServiceDiscoveryConcurrencyFixture, FatalAssertionTeardownReleasesAndJoinsWorkers)
{
    // GIVEN a captured fatal assertion with a gated handler and an API worker attempting to stop it.
    ::testing::TestPartResultArray failures{};
    {
        ::testing::ScopedFakeTestPartResultReporter reporter{
            ::testing::ScopedFakeTestPartResultReporter::INTERCEPT_ONLY_CURRENT_THREAD, &failures};
        [this]() {
            ASSERT_TRUE(
                Start(first_, [this](const ServiceHandleContainer<HandleType>&, const FindServiceHandle) noexcept {
                    handler_gate_.ArriveAndWait();
                    handler_exit_seen_.store(true);
                }).has_value());
            ASSERT_TRUE(Offer().has_value());
            ASSERT_TRUE(handler_gate_.WaitForArrival());
            api_worker_ = std::async(std::launch::async, [this]() {
                api_entering_promise_.set_value();
                start_result_promise_.set_value(unit_.StopFindService(first_).has_value());
            });
            ASSERT_EQ(api_entering_.wait_for(kWaitTimeout), std::future_status::ready);
            // WHEN the test body exits through an intentional fatal assertion.
            FAIL() << "intentional fatal assertion";
        }();
    }

    ASSERT_EQ(failures.size(), 1);
    ASSERT_TRUE(failures.GetTestPartResult(0).fatally_failed());
    EXPECT_THAT(failures.GetTestPartResult(0).message(), ::testing::HasSubstr("intentional fatal assertion"));
    EXPECT_FALSE(handler_exit_seen_.load());
    // THEN teardown releases the handler and joins both workers without a gate timeout.
    TearDown();
    EXPECT_TRUE(handler_exit_seen_.load());
    ASSERT_EQ(start_result_.wait_for(kWaitTimeout), std::future_status::ready);
    EXPECT_TRUE(start_result_.get());
    EXPECT_FALSE(handler_gate_.TimedOut());
}

// Verifies: REQ-SOMEIP-SD-TBD
// ASIL: QM
TEST_F(SomeIpServiceDiscoveryConcurrencyFixture, ExternalStopWaitsForRunningWorkerHandlerAndPreventsLaterCallbacks)
{
    // GIVEN an anchor search and another search gated inside its peer-worker handler.
    ASSERT_TRUE(Start(anchor_, RecordingHandler(Search::kAnchor, anchor_)).has_value());
    ASSERT_TRUE(
        Start(first_,
              [this](const ServiceHandleContainer<HandleType>& handles, const FindServiceHandle handle) noexcept {
                  Observe(Search::kFirst, first_, handles, handle);
                  handler_gate_.ArriveAndWait();
                  handler_exit_seen_.store(true);
              })
            .has_value());
    ASSERT_TRUE(Offer().has_value());
    ASSERT_TRUE(handler_gate_.WaitForArrival());
    EXPECT_NE(peer_.WorkerId(), std::this_thread::get_id());

    // WHEN an external worker attempts to stop the gated search.
    api_worker_ = std::async(std::launch::async, [this]() {
        // This signals the attempt, not entry into the unit's private lock.
        api_entering_promise_.set_value();
        const auto result = unit_.StopFindService(first_);
        stop_result_promise_.set_value(StopResult{result.has_value(), handler_exit_seen_.load()});
    });
    ASSERT_EQ(api_entering_.wait_for(kWaitTimeout), std::future_status::ready);
    // The worker may be descheduled before StopFindService; the timeout alone cannot prove lock entry.
    EXPECT_THAT(stop_result_.wait_for(kObservationWindow), Eq(std::future_status::timeout));
    EXPECT_FALSE(handler_exit_seen_.load());

    // WHEN the handler is released, THEN stop completes after its exit action.
    handler_gate_.Open();
    ASSERT_EQ(stop_result_.wait_for(kWaitTimeout), std::future_status::ready);
    const auto stopped = stop_result_.get();
    EXPECT_TRUE(stopped.succeeded);
    EXPECT_TRUE(stopped.handler_exit_seen);
    Join(api_worker_);
    ASSERT_TRUE(peer_.WaitForProcessed(1U));
    ASSERT_TRUE(Withdraw().has_value());
    ASSERT_TRUE(Offer().has_value());
    ASSERT_TRUE(peer_.WaitForProcessed(3U));
    // THEN later peer-generated transitions still reach the anchor but never the stopped search.
    ExpectObservations(Search::kFirst, {true}, peer_.WorkerId());
    ExpectObservations(Search::kAnchor, {true, false, true}, peer_.WorkerId());
    EXPECT_FALSE(handler_gate_.TimedOut());
}

// Verifies: REQ-SOMEIP-SD-TBD
// ASIL: QM
TEST_F(SomeIpServiceDiscoveryConcurrencyFixture, StartCompletesWhileNotificationIsGatedBeforeDispatch)
{
    // GIVEN a first search with its availability notification gated before entering the client.
    ASSERT_TRUE(Start(first_, RecordingHandler(Search::kFirst, first_)).has_value());
    peer_.GateNext(true);
    ASSERT_TRUE(Offer().has_value());
    ASSERT_TRUE(notification_gate_.WaitForArrival());
    EXPECT_THAT(peer_.Snapshot().processed, Eq(0U));

    // WHEN another worker starts a second search while dispatch remains gated.
    api_worker_ = std::async(std::launch::async, [this]() {
        const auto result = Start(second_, RecordingHandler(Search::kSecond, second_));
        start_result_promise_.set_value(result.has_value());
    });
    // THEN start completes without a callback or waiting for dispatch.
    ASSERT_EQ(start_result_.wait_for(kWaitTimeout), std::future_status::ready);
    EXPECT_TRUE(start_result_.get());
    Join(api_worker_);
    ExpectObservations(Search::kFirst, {});
    ExpectObservations(Search::kSecond, {});

    // WHEN dispatch resumes, THEN both handlers receive availability on the peer worker.
    notification_gate_.Open();
    ASSERT_TRUE(peer_.WaitForProcessed(1U));
    EXPECT_NE(peer_.WorkerId(), std::this_thread::get_id());
    ExpectObservations(Search::kFirst, {true}, peer_.WorkerId());
    ExpectObservations(Search::kSecond, {true}, peer_.WorkerId());
    EXPECT_FALSE(notification_gate_.TimedOut());
}

// Verifies: REQ-SOMEIP-SD-TBD
// ASIL: QM
TEST_F(SomeIpServiceDiscoveryConcurrencyFixture, WorkerHandlerStoppingOtherSearchPreventsSecondCallback)
{
    // GIVEN two search handlers that each stop the other search.
    const auto stop_other = [this](const Search search) {
        return
            [this, search](const ServiceHandleContainer<HandleType>& handles, const FindServiceHandle handle) noexcept {
                const auto self = search == Search::kFirst ? first_ : second_;
                const auto other = search == Search::kFirst ? second_ : first_;
                Observe(search, self, handles, handle);
                reentrant_succeeded_.store(unit_.StopFindService(other).has_value());
            };
    };
    ASSERT_TRUE(Start(first_, stop_other(Search::kFirst)).has_value());
    ASSERT_TRUE(Start(second_, stop_other(Search::kSecond)).has_value());
    // WHEN an offer queues availability for peer-worker dispatch.
    ASSERT_TRUE(Offer().has_value());
    ASSERT_TRUE(peer_.WaitForProcessed(1U));

    // THEN only one valid handler runs on that worker and its reentrant stop succeeds.
    EXPECT_TRUE(reentrant_succeeded_.load());
    std::lock_guard<std::mutex> lock{observations_mutex_};
    ASSERT_EQ(observations_.size(), 1U);
    EXPECT_TRUE(observations_.front().available);
    EXPECT_TRUE(observations_.front().valid);
    EXPECT_THAT(observations_.front().thread, Eq(peer_.WorkerId()));
    EXPECT_NE(observations_.front().thread, std::this_thread::get_id());
}

// Verifies: REQ-SOMEIP-SD-TBD
// ASIL: QM
TEST_F(SomeIpServiceDiscoveryConcurrencyFixture, WorkerHandlerStartsAnotherSearchAndNewHandlerRuns)
{
    // GIVEN a handler that starts a second search on its first availability callback.
    ASSERT_TRUE(
        Start(first_,
              [this](const ServiceHandleContainer<HandleType>& handles, const FindServiceHandle handle) noexcept {
                  Observe(Search::kFirst, first_, handles, handle);
                  if (!reentrant_attempted_.exchange(true))
                  {
                      reentrant_succeeded_.store(
                          Start(second_, RecordingHandler(Search::kSecond, second_)).has_value());
                  }
              })
            .has_value());
    // WHEN the peer dispatches availability from an offer.
    ASSERT_TRUE(Offer().has_value());
    ASSERT_TRUE(peer_.WaitForProcessed(1U));
    // THEN the reentrant start succeeds and both handlers observe availability on the peer worker.
    EXPECT_TRUE(reentrant_succeeded_.load());
    ExpectObservations(Search::kFirst, {true}, peer_.WorkerId());
    ExpectObservations(Search::kSecond, {true}, peer_.WorkerId());

    // WHEN the offer is withdrawn, THEN the new handler also receives the queued withdrawal.
    ASSERT_TRUE(Withdraw().has_value());
    ASSERT_TRUE(peer_.WaitForProcessed(2U));
    ExpectObservations(Search::kSecond, {true, false}, peer_.WorkerId());
}

// Verifies: REQ-SOMEIP-SD-TBD
// ASIL: QM
TEST_F(SomeIpServiceDiscoveryConcurrencyFixture, WorkerHandlerCanStopItselfAndReceiveNoLaterCallbacks)
{
    // GIVEN an anchor and a handler that stops its own search.
    ASSERT_TRUE(Start(anchor_, RecordingHandler(Search::kAnchor, anchor_)).has_value());
    ASSERT_TRUE(
        Start(first_,
              [this](const ServiceHandleContainer<HandleType>& handles, const FindServiceHandle handle) noexcept {
                  Observe(Search::kFirst, first_, handles, handle);
                  reentrant_succeeded_.store(unit_.StopFindService(handle).has_value());
              })
            .has_value());
    // WHEN the peer dispatches availability, then withdrawal and reoffer transitions.
    ASSERT_TRUE(Offer().has_value());
    ASSERT_TRUE(peer_.WaitForProcessed(1U));
    EXPECT_TRUE(reentrant_succeeded_.load());
    ASSERT_TRUE(Withdraw().has_value());
    ASSERT_TRUE(Offer().has_value());
    ASSERT_TRUE(peer_.WaitForProcessed(3U));
    // THEN self-stop succeeds, while only the anchor receives later transitions.
    ExpectObservations(Search::kFirst, {true}, peer_.WorkerId());
    ExpectObservations(Search::kAnchor, {true, false, true}, peer_.WorkerId());
}

// Verifies: REQ-SOMEIP-SD-TBD
// ASIL: QM
TEST_F(SomeIpServiceDiscoveryConcurrencyFixture, WorkerHandlerCanStopAndRestartTheSameHandle)
{
    // GIVEN an anchor and a handler that replaces its own search using the same handle.
    ASSERT_TRUE(Start(anchor_, RecordingHandler(Search::kAnchor, anchor_)).has_value());
    ASSERT_TRUE(
        Start(first_,
              [this](const ServiceHandleContainer<HandleType>& handles, const FindServiceHandle handle) noexcept {
                  Observe(Search::kFirst, first_, handles, handle);
                  const bool stopped = unit_.StopFindService(handle).has_value();
                  const bool restarted = Start(handle, RecordingHandler(Search::kSecond, handle)).has_value();
                  reentrant_succeeded_.store(stopped && restarted);
              })
            .has_value());
    // WHEN availability invokes the handler on the peer worker.
    ASSERT_TRUE(Offer().has_value());
    ASSERT_TRUE(peer_.WaitForProcessed(1U));
    // THEN stop and restart succeed, and the replacement immediately receives cached availability.
    EXPECT_TRUE(reentrant_succeeded_.load());
    ExpectObservations(Search::kFirst, {true}, peer_.WorkerId());
    ExpectObservations(Search::kSecond, {true}, peer_.WorkerId());

    // WHEN withdrawal and reoffer are dispatched, THEN only the replacement receives later callbacks.
    ASSERT_TRUE(Withdraw().has_value());
    ASSERT_TRUE(Offer().has_value());
    ASSERT_TRUE(peer_.WaitForProcessed(3U));
    ExpectObservations(Search::kFirst, {true}, peer_.WorkerId());
    ExpectObservations(Search::kSecond, {true, false, true}, peer_.WorkerId());
}

class SomeIpServiceDiscoveryReplacementFixture : public SomeIpServiceDiscoveryConcurrencyFixture,
                                                 public ::testing::WithParamInterface<bool>
{
};

// Verifies: REQ-SOMEIP-SD-TBD
// ASIL: QM
TEST_P(SomeIpServiceDiscoveryReplacementFixture, ReplacementReceivesQueuedWithdrawalWhileAnchorSearchRemainsActive)
{
    // GIVEN an anchor that keeps the request and availability cache alive across replacement.
    ::testing::Test::RecordProperty("given", "an active anchor search and a queued withdrawal followed by a reoffer");
    ::testing::Test::RecordProperty("when",
                                    "a replacement search starts before the queued notifications are dispatched");
    ::testing::Test::RecordProperty("then",
                                    "the replacement receives available, unavailable, and available transitions");
    ASSERT_TRUE(Start(anchor_, RecordingHandler(Search::kAnchor, anchor_)).has_value());
    peer_.GateNext(false);
    // WHEN replacement, withdrawal, and reoffer run reentrantly or externally before queued withdrawal dispatch.
    if (GetParam())
    {
        ASSERT_TRUE(
            Start(first_,
                  [this](const ServiceHandleContainer<HandleType>& handles, const FindServiceHandle handle) noexcept {
                      ReplaceFromHandler(handles, handle);
                  })
                .has_value());
        ASSERT_TRUE(Offer().has_value());
        // The worker has returned from the first callback and reached, but not dispatched, the old withdrawal.
        ASSERT_TRUE(notification_gate_.WaitForArrival());
        ASSERT_TRUE(reentrant_succeeded_.load());
    }
    else
    {
        ASSERT_TRUE(Start(first_, RecordingHandler(Search::kFirst, first_)).has_value());
        ASSERT_TRUE(Offer().has_value());
        ASSERT_TRUE(peer_.WaitForProcessed(1U));
        ASSERT_TRUE(Withdraw().has_value());
        ASSERT_TRUE(notification_gate_.WaitForArrival());
        ASSERT_TRUE(unit_.StopFindService(first_).has_value());
        ASSERT_TRUE(Offer().has_value());
        ASSERT_TRUE(Start(second_, RecordingHandler(Search::kSecond, second_)).has_value());
    }

    // THEN the replacement has seen cached availability on its calling thread while FIFO transitions remain queued.
    // The modeled peer has already processed a real reoffer command. The new handler has actually seen availability
    // from the anchor's cache, while the earlier withdrawal is still gated ahead of the reoffer notification.
    const auto before_drain = peer_.Snapshot();
    ASSERT_TRUE(before_drain.requested);
    ASSERT_TRUE(before_drain.offered);
    ASSERT_EQ(before_drain.processed, 1U);
    ASSERT_FALSE(notification_gate_.TimedOut());
    ASSERT_EQ(before_drain.queued, (std::vector<bool>{true, false, true}));
    ASSERT_EQ(before_drain.sent,
              (std::vector<Opcode>{
                  Opcode::kRequestService, Opcode::kOfferService, Opcode::kStopOfferService, Opcode::kOfferService}));
    const auto replacement_before_drain = ObservationsFor(Search::kSecond);
    ASSERT_EQ(replacement_before_drain.size(), 1U);
    ASSERT_TRUE(replacement_before_drain.front().available);
    ASSERT_TRUE(replacement_before_drain.front().valid);
    ASSERT_EQ(replacement_before_drain.front().thread, GetParam() ? peer_.WorkerId() : std::this_thread::get_id());

    // WHEN dispatch resumes, THEN the anchor and replacement receive the queued withdrawal and reoffer in order.
    notification_gate_.Open();
    ASSERT_TRUE(peer_.WaitForProcessed(3U));
    EXPECT_FALSE(notification_gate_.TimedOut());
    ExpectObservations(Search::kAnchor, {true, false, true}, peer_.WorkerId());
    ExpectObservations(Search::kSecond, {true, false, true});
}

INSTANTIATE_TEST_SUITE_P(ExternalAndReentrant,
                         SomeIpServiceDiscoveryReplacementFixture,
                         ::testing::Values(false, true));

}  // namespace
}  // namespace score::mw::com::impl::someip
