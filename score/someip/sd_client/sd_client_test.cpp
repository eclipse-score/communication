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
#include "score/someip/sd_client/sd_client.h"

#include "score/message_passing/mock/client_connection_mock.h"
#include "score/message_passing/mock/client_factory_mock.h"
#include "score/os/errno.h"
#include "score/someip/sd_control_protocol/sd_control_protocol.h"

#include <score/expected.hpp>
#include <score/memory.hpp>
#include <score/span.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <future>
#include <limits>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace score::someip_sd
{
namespace
{

namespace protocol = score::someip::sd_control_protocol;
using score::message_passing::ClientConnectionMock;
using score::message_passing::ClientConnectionMockFacade;
using score::message_passing::ClientFactoryMock;
using score::message_passing::IClientConnection;
using score::someip::sd_control_protocol::Message;
using score::someip::sd_control_protocol::Opcode;
using ::testing::_;
using ::testing::Eq;
using ::testing::NiceMock;

using ReplyResult = score::cpp::expected<score::cpp::span<const std::uint8_t>, score::os::Error>;

constexpr std::chrono::seconds kWaitTimeout{3};
constexpr std::uint16_t kAnyInstance{0xFFFFU};
constexpr std::uint16_t kService{0x1234U};

void Trace(const char* const requirements, const char* const given, const char* const when, const char* const then)
{
    ::testing::Test::RecordProperty("lobster-tracing", requirements);
    ::testing::Test::RecordProperty("given", given);
    ::testing::Test::RecordProperty("when", when);
    ::testing::Test::RecordProperty("then", then);
}

class Gate final
{
  public:
    void ArriveAndWait()
    {
        std::unique_lock<std::mutex> lock{mutex_};
        arrived_ = true;
        condition_.notify_all();
        condition_.wait(lock, [this]() {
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

  private:
    std::mutex mutex_{};
    std::condition_variable condition_{};
    bool arrived_{false};
    bool open_{false};
};

ReplyResult EncodeReply(score::cpp::span<std::uint8_t> reply, const Message& message)
{
    const auto buffer = protocol::Encode(message).value();
    std::copy(buffer.cbegin(), buffer.cend(), reply.begin());
    return score::cpp::span<const std::uint8_t>{reply.data(), buffer.size()};
}

class SdClientTest : public ::testing::Test
{
  protected:
    SdClientTest()
    {
        ON_CALL(factory_, Create(_, _)).WillByDefault([this](auto&&...) {
            ++connection_attempts_;
            return score::cpp::pmr::make_unique<ClientConnectionMockFacade>(score::cpp::pmr::new_delete_resource(),
                                                                            connection_);
        });
        ON_CALL(connection_, Start(_, _))
            .WillByDefault([this](IClientConnection::StateCallback state_callback,
                                  IClientConnection::NotifyCallback notify_callback) {
                state_callback_ = std::move(state_callback);
                notify_callback_ = std::move(notify_callback);
                state_callback_(start_state_);
            });
        ON_CALL(connection_, SendWaitReply(_, _))
            .WillByDefault([](score::cpp::span<const std::uint8_t>, score::cpp::span<std::uint8_t> reply) {
                Message message{};
                message.opcode = Opcode::kRegister;
                message.client_id = 7U;
                return EncodeReply(reply, message);
            });
        ON_CALL(connection_, Send(_)).WillByDefault([this](score::cpp::span<const std::uint8_t> data) {
            const auto message = protocol::Decode(data);
            EXPECT_TRUE(message.has_value());
            if (message.has_value())
            {
                sent_messages_.push_back(message.value());
            }
            return score::cpp::expected_blank<score::os::Error>{};
        });
        ON_CALL(connection_, Stop()).WillByDefault([this]() {
            state_callback_(IClientConnection::State::kStopping);
            state_callback_(IClientConnection::State::kStopped);
        });
    }

    void NotifyAvailability(const std::uint16_t service, const std::uint16_t instance, const bool available)
    {
        Message message{};
        message.opcode = Opcode::kAvailability;
        message.service = service;
        message.instance = instance;
        message.flag = available ? 1U : 0U;
        const auto buffer = protocol::Encode(message).value();
        notify_callback_(score::cpp::span<const std::uint8_t>{buffer.data(), buffer.size()});
    }

    NiceMock<ClientConnectionMock> connection_{};
    NiceMock<ClientFactoryMock> factory_{};
    IClientConnection::State start_state_{IClientConnection::State::kReady};
    IClientConnection::StateCallback state_callback_{};
    IClientConnection::NotifyCallback notify_callback_{};
    std::vector<Message> sent_messages_{};
    std::atomic<std::size_t> connection_attempts_{0U};
};

TEST_F(SdClientTest, FirstAndLastSearchSendRequestAndRelease)
{
    Trace(
        "SomeipSdClient.CR_SdClient_SearchRequestDeduplication,"
        "SomeipSdClient.CR_SdClient_SearchReleaseOnLastStop",
        "a client with no active searches for a service instance target",
        "two searches start with different versions for the same target and then stop in order",
        "only the first search sends kRequestService with its version and only the last stop sends kReleaseService");
    // GIVEN a client with no searches for this service instance.
    SdClient client{factory_, {}};
    // WHEN two searches request the same target with different versions.
    EXPECT_TRUE(client.StartSearch(1U, kService, 3U, 2U, 0x10002U, {}));
    EXPECT_TRUE(client.StartSearch(2U, kService, 3U, 9U, 0x20003U, {}));
    // THEN only the first search sends a request, using its version.
    ASSERT_THAT(sent_messages_.size(), Eq(1U));
    EXPECT_THAT(sent_messages_[0].opcode, Eq(Opcode::kRequestService));
    EXPECT_THAT(sent_messages_[0].major, Eq(2U));
    EXPECT_THAT(sent_messages_[0].minor, Eq(0x10002U));

    // WHEN the searches stop in order, THEN only the last stop releases the target.
    EXPECT_TRUE(client.StopSearch(1U));
    EXPECT_THAT(sent_messages_.size(), Eq(1U));
    EXPECT_TRUE(client.StopSearch(2U));
    ASSERT_THAT(sent_messages_.size(), Eq(2U));
    EXPECT_THAT(sent_messages_[1].opcode, Eq(Opcode::kReleaseService));
    EXPECT_THAT(sent_messages_[1].service, Eq(kService));
    EXPECT_THAT(sent_messages_[1].instance, Eq(3U));
}

TEST_F(SdClientTest, WildcardSearchMatchesOnlyItsServiceAndCachesInstances)
{
    Trace(
        "SomeipSdClient.CR_SdClient_AvailabilityMatchingAndCache",
        "a wildcard search for one service",
        "two matching instances and one unrelated service become available and then one matching instance is withdrawn",
        "GetAvailableInstances returns only currently available matching instances for wildcard and specific queries");
    // GIVEN a wildcard search for one service.
    SdClient client{factory_, {}};
    EXPECT_TRUE(client.StartSearch(1U, kService, kAnyInstance, 1U, 2U, {}));
    // WHEN two matching instances and one unrelated service become available.
    NotifyAvailability(kService, 3U, true);
    NotifyAvailability(kService, 4U, true);
    NotifyAvailability(kService + 1U, 5U, true);

    // THEN wildcard and specific snapshots contain only matching instances.
    EXPECT_THAT(client.GetAvailableInstances(kService, kAnyInstance), ::testing::ElementsAre(3U, 4U));
    EXPECT_THAT(client.GetAvailableInstances(kService, 3U), ::testing::ElementsAre(3U));
    // WHEN one instance is withdrawn, THEN only the other remains cached.
    NotifyAvailability(kService, 3U, false);
    EXPECT_THAT(client.GetAvailableInstances(kService, kAnyInstance), ::testing::ElementsAre(4U));
}

TEST_F(SdClientTest, CachedAvailabilityIsReportedImmediatelyToNewMatchingSearch)
{
    Trace("SomeipSdClient.CR_SdClient_AvailabilityNotification",
          "a wildcard search that has cached an available service instance",
          "a new specific search starts for the cached instance",
          "the new search handler immediately receives the cached instance");
    // GIVEN a wildcard search that has cached an available instance.
    SdClient client{factory_, {}};
    std::vector<std::vector<std::uint16_t>> notifications{};
    EXPECT_TRUE(client.StartSearch(1U, kService, kAnyInstance, 1U, 2U, {}));
    NotifyAvailability(kService, 3U, true);
    // WHEN a new specific search starts for the cached instance.
    EXPECT_TRUE(client.StartSearch(2U, kService, 3U, 4U, 5U, [&notifications](const auto& instances) {
        notifications.push_back(instances);
    }));
    // THEN its handler immediately receives the cached instance.
    EXPECT_THAT(notifications, ::testing::ElementsAre(std::vector<std::uint16_t>{3U}));
}

TEST_F(SdClientTest, ReentrantHandlerCanStartAndStopSearches)
{
    Trace("SomeipSdClient.CR_SdClient_ReentrantSearchMutation",
          "an active search whose handler starts another search target and stops its own search",
          "an availability notification invokes the handler",
          "both reentrant calls succeed without deadlocking and send the nested request and original release");
    // GIVEN a handler that starts another target and stops its own search.
    SdClient client{factory_, {}};
    bool nested_start_succeeded{false};
    bool nested_stop_succeeded{false};
    EXPECT_TRUE(client.StartSearch(
        1U, kService, kAnyInstance, 1U, 2U, [&client, &nested_start_succeeded, &nested_stop_succeeded](const auto&) {
            nested_start_succeeded = client.StartSearch(2U, kService, 8U, 1U, 2U, {});
            nested_stop_succeeded = client.StopSearch(1U);
        }));

    // WHEN availability invokes that handler.
    NotifyAvailability(kService, 3U, true);
    // THEN both reentrant calls succeed and send the nested request and original release.
    EXPECT_TRUE(nested_start_succeeded);
    EXPECT_TRUE(nested_stop_succeeded);
    ASSERT_THAT(sent_messages_.size(), Eq(3U));
    EXPECT_THAT(sent_messages_[0].opcode, Eq(Opcode::kRequestService));
    EXPECT_THAT(sent_messages_[1].opcode, Eq(Opcode::kRequestService));
    EXPECT_THAT(sent_messages_[2].opcode, Eq(Opcode::kReleaseService));
}

TEST_F(SdClientTest, DisconnectedReentrantHandlerFailsWithoutConnecting)
{
    Trace("SomeipSdClient.CR_SdClient_DisconnectedReentrantFailFast",
          "a search handler suspended on the dispatching thread when the connection stops",
          "the handler reentrantly invokes OfferService while disconnected and a non-handler caller later offers",
          "the reentrant call fails fast without creating a connection while the non-handler caller reconnects");
    // GIVEN an active handler held before a reentrant offer.
    SdClient client{factory_, {}};
    std::promise<void> handler_entered{};
    auto handler_entered_future = handler_entered.get_future();
    std::promise<void> release_handler{};
    auto release_handler_future = release_handler.get_future();
    bool reentrant_operation_succeeded{true};
    EXPECT_TRUE(client.StartSearch(
        1U,
        kService,
        3U,
        1U,
        2U,
        [&client, &handler_entered, &release_handler_future, &reentrant_operation_succeeded](const auto&) {
            handler_entered.set_value();
            EXPECT_THAT(release_handler_future.wait_for(kWaitTimeout), Eq(std::future_status::ready));
            reentrant_operation_succeeded = client.OfferService(kService, 3U, 1U, 2U);
        }));
    auto notify = std::async(std::launch::async, [this]() {
        NotifyAvailability(kService, 3U, true);
    });
    ASSERT_THAT(handler_entered_future.wait_for(kWaitTimeout), Eq(std::future_status::ready));
    // WHEN the connection stops before the handler resumes.
    state_callback_(IClientConnection::State::kStopped);
    release_handler.set_value();
    EXPECT_THAT(notify.wait_for(kWaitTimeout), Eq(std::future_status::ready));
    notify.get();
    // THEN the reentrant offer fails without creating a connection.
    EXPECT_FALSE(reentrant_operation_succeeded);
    EXPECT_THAT(connection_attempts_.load(), Eq(1U));

    // WHEN a non-handler caller offers, THEN it can reconnect successfully.
    EXPECT_TRUE(client.OfferService(kService, 3U, 1U, 2U));
    EXPECT_THAT(connection_attempts_.load(), Eq(2U));
}

TEST_F(SdClientTest, OperationsConnectLazilyAndReconnectAfterStoppedState)
{
    Trace(
        "SomeipSdClient.CR_SdClient_LazyConnect,"
        "SomeipSdClient.CR_SdClient_ReconnectAfterStop",
        "a newly constructed SD client with no connection",
        "OfferService is called, the connection transitions to kStopped, and OfferService is called again",
        "the first call connects lazily and the second call creates a fresh connection and sends the offer");
    // GIVEN a client that has not connected.
    SdClient client{factory_, {}};
    EXPECT_THAT(connection_attempts_.load(), Eq(0U));
    // WHEN an offer is made, THEN the first connection is created lazily.
    EXPECT_TRUE(client.OfferService(kService, 3U, 1U, 2U));
    EXPECT_THAT(connection_attempts_.load(), Eq(1U));
    // WHEN that connection stops and another offer is made, THEN a new connection sends the offer.
    state_callback_(IClientConnection::State::kStopped);
    EXPECT_TRUE(client.OfferService(kService, 3U, 1U, 2U));
    EXPECT_THAT(connection_attempts_.load(), Eq(2U));
    EXPECT_THAT(sent_messages_.size(), Eq(2U));
}

TEST_F(SdClientTest, DestructorDropsSearchesBeforeStoppingConnection)
{
    Trace("SomeipSdClient.CR_SdClient_ShutdownCleanup",
          "an SD client with an active search whose connection dispatches an availability notification during Stop",
          "the SD client is destroyed",
          "the shutdown notification completes without invoking the removed search handler");
    // GIVEN a connection whose Stop dispatches availability asynchronously and waits for it.
    std::size_t handler_calls{0U};
    std::promise<void> notify_callback_finished{};
    auto notify_callback_finished_future = notify_callback_finished.get_future();
    std::thread notify_thread{};
    EXPECT_CALL(connection_, Stop())
        .WillOnce([this, &notify_callback_finished, &notify_callback_finished_future, &notify_thread]() {
            notify_thread = std::thread{[this, &notify_callback_finished]() {
                Message message{};
                message.opcode = Opcode::kAvailability;
                message.service = kService;
                message.instance = 3U;
                message.flag = 1U;
                const auto buffer = protocol::Encode(message).value();
                notify_callback_(score::cpp::span<const std::uint8_t>{buffer.data(), buffer.size()});
                notify_callback_finished.set_value();
            }};
            notify_callback_finished_future.wait();
            state_callback_(IClientConnection::State::kStopping);
            state_callback_(IClientConnection::State::kStopped);
        });
    // WHEN a client with an active search is destroyed.
    {
        SdClient client{factory_, {}};
        ASSERT_TRUE(client.StartSearch(1U, kService, 3U, 1U, 2U, [&handler_calls](const auto&) {
            ++handler_calls;
        }));
    }
    // THEN the shutdown notification finishes without invoking the removed search handler.
    notify_thread.join();
    EXPECT_THAT(handler_calls, Eq(0U));
}

TEST_F(SdClientTest, DestructorWaitsUntilAsynchronousStopCompletes)
{
    Trace("SomeipSdClient.CR_SdClient_ShutdownCleanup",
          "a connected SD client whose Stop transitions to kStopping without immediately emitting kStopped",
          "the SD client is destroyed on a background thread and kStopped is emitted asynchronously later",
          "destruction blocks while stop is pending and completes once kStopped is received");
    // GIVEN a connected client whose Stop emits only kStopping and returns.
    std::promise<void> stop_called{};
    auto stop_called_future = stop_called.get_future();
    std::optional<SdClient> client{};
    client.emplace(factory_, SdClient::SubscriptionStateHandler{});
    ASSERT_TRUE(client->OfferService(kService, 3U, 1U, 2U));
    EXPECT_CALL(connection_, Stop()).WillOnce([this, &stop_called]() {
        state_callback_(IClientConnection::State::kStopping);
        stop_called.set_value();
    });

    // WHEN the client is destroyed on a background thread before kStopped is emitted.
    auto destroy = std::async(std::launch::async, [&client]() {
        client.reset();
    });
    const bool stop_reached = stop_called_future.wait_for(kWaitTimeout) == std::future_status::ready;
    EXPECT_TRUE(stop_reached);
    if (stop_reached)
    {
        EXPECT_THAT(destroy.wait_for(std::chrono::milliseconds{50}), Eq(std::future_status::timeout));
    }

    // THEN emitting kStopped allows destruction to complete cleanly.
    state_callback_(IClientConnection::State::kStopped);
    const auto destroy_status = destroy.wait_for(kWaitTimeout);
    EXPECT_THAT(destroy_status, Eq(std::future_status::ready));
    if (destroy_status == std::future_status::ready)
    {
        destroy.get();
    }
}

TEST_F(SdClientTest, ConcurrentFirstOperationsShareOneRegistration)
{
    Trace(
        "SomeipSdClient.CR_SdClient_LazyConnect,"
        "SomeipSdClient.CR_SdClient_RegistrationGate",
        "an unconnected SD client whose initial registration reply is gated",
        "OfferService and Subscribe are invoked concurrently and registration is then released",
        "both operations share one connection and registration and send their commands only after registration "
        "completes");
    // GIVEN the first registration is held at a gate.
    Gate registration{};
    EXPECT_CALL(connection_, SendWaitReply(_, _))
        .WillOnce([&registration](score::cpp::span<const std::uint8_t>, score::cpp::span<std::uint8_t> reply) {
            registration.ArriveAndWait();
            Message message{};
            message.opcode = Opcode::kRegister;
            message.client_id = 7U;
            return EncodeReply(reply, message);
        });
    SdClient client{factory_, {}};
    // WHEN concurrent offer and subscribe operations connect for the first time.
    auto first = std::async(std::launch::async, [&client]() {
        return client.OfferService(kService, 3U, 1U, 2U);
    });
    ASSERT_TRUE(registration.WaitForArrival());
    auto second = std::async(std::launch::async, [&client]() {
        return client.Subscribe(kService, 3U, 4U, 1U);
    });
    EXPECT_THAT(second.wait_for(std::chrono::milliseconds{50}), Eq(std::future_status::timeout));
    // THEN opening registration lets both succeed using one connection and two sends.
    registration.Open();
    EXPECT_TRUE(first.get());
    EXPECT_TRUE(second.get());
    EXPECT_THAT(connection_attempts_.load(), Eq(1U));
    ASSERT_THAT(sent_messages_.size(), Eq(2U));
}

TEST_F(SdClientTest, StopDuringRegistrationFailsAndCanReconnect)
{
    Trace(
        "SomeipSdClient.CR_SdClient_ConnectionAndRegistrationFailure,"
        "SomeipSdClient.CR_SdClient_ReconnectAfterStop",
        "an OfferService operation whose registration reply is held at a gate",
        "the connection stops before registration returns and a subsequent OfferService is called",
        "the interrupted offer returns false and the subsequent offer creates and registers a new connection");
    // GIVEN an offer whose registration reply is gated.
    Gate registration{};
    EXPECT_CALL(factory_, Create(_, _)).Times(2);
    EXPECT_CALL(connection_, SendWaitReply(_, _))
        .WillOnce([&registration](score::cpp::span<const std::uint8_t>, score::cpp::span<std::uint8_t> reply) {
            registration.ArriveAndWait();
            Message message{};
            message.opcode = Opcode::kRegister;
            message.client_id = 7U;
            return EncodeReply(reply, message);
        })
        .WillRepeatedly(::testing::DoDefault());
    SdClient client{factory_, {}};
    auto operation = std::async(std::launch::async, [&client]() {
        return client.OfferService(kService, 3U, 1U, 2U);
    });
    ASSERT_TRUE(registration.WaitForArrival());
    // WHEN the connection stops before the registration reply is released.
    state_callback_(IClientConnection::State::kStopping);
    state_callback_(IClientConnection::State::kStopped);
    registration.Open();
    // THEN the interrupted offer fails, but a later offer registers a new connection.
    EXPECT_FALSE(operation.get());
    EXPECT_TRUE(client.OfferService(kService, 3U, 1U, 2U));
}

TEST_F(SdClientTest, FailedSendDoesNotRetainSearch)
{
    Trace("SomeipSdClient.CR_SdClient_SearchRequestDeduplication",
          "a connected SD client whose first kRequestService transport send fails",
          "StartSearch is called and then retried with the same search identifier",
          "the failed call returns false without retaining the search handle and the retry succeeds");
    // GIVEN the first request send fails and subsequent sends succeed.
    SdClient client{factory_, {}};
    EXPECT_CALL(connection_, Send(_))
        .WillOnce([](auto&&...) {
            return score::cpp::expected_blank<score::os::Error>{
                score::cpp::make_unexpected(score::os::Error::createFromErrno(EINVAL))};
        })
        .WillRepeatedly(::testing::DoDefault());
    // WHEN a search starts, THEN failure leaves no available instances or retained handle.
    EXPECT_FALSE(client.StartSearch(1U, kService, 3U, 1U, 2U, {}));
    EXPECT_TRUE(client.GetAvailableInstances(kService, 3U).empty());
    // WHEN the same handle is retried, THEN the search can start.
    EXPECT_TRUE(client.StartSearch(1U, kService, 3U, 1U, 2U, {}));
}

TEST_F(SdClientTest, StopSearchAfterLostConnectionRemovesSearchWithoutReconnecting)
{
    Trace("SomeipSdClient.CR_SdClient_SearchReleaseOnLastStop",
          "an active search whose message_passing connection has transitioned to kStopped",
          "StopSearch is called and a new search for the same target later starts",
          "StopSearch removes the search locally without reconnecting or sending kReleaseService and the next search "
          "reconnects");
    // GIVEN a search whose connection has stopped.
    SdClient client{factory_, {}};
    ASSERT_TRUE(client.StartSearch(1U, kService, 3U, 1U, 2U, {}));
    state_callback_(IClientConnection::State::kStopped);

    // WHEN the search stops, THEN it is removed without reconnecting or sending a release.
    EXPECT_TRUE(client.StopSearch(1U));
    EXPECT_THAT(connection_attempts_.load(), Eq(1U));
    ASSERT_THAT(sent_messages_.size(), Eq(1U));

    // WHEN a new search starts, THEN it reconnects and requests the target again.
    EXPECT_TRUE(client.StartSearch(2U, kService, 3U, 1U, 2U, {}));
    EXPECT_THAT(connection_attempts_.load(), Eq(2U));
    ASSERT_THAT(sent_messages_.size(), Eq(2U));
    EXPECT_THAT(sent_messages_[0].opcode, Eq(Opcode::kRequestService));
    EXPECT_THAT(sent_messages_[1].opcode, Eq(Opcode::kRequestService));
}

TEST_F(SdClientTest, NothingIsSentBeforeRegistrationCompletes)
{
    Trace("SomeipSdClient.CR_SdClient_RegistrationGate",
          "an existing search and a replacement connection held in registration",
          "StopSearch is called while OfferService is waiting for the registration reply",
          "no kReleaseService is sent on the unregistered connection and OfferService sends only after registration "
          "completes");
    // GIVEN an old search and a replacement connection held during registration.
    SdClient client{factory_, {}};
    ASSERT_TRUE(client.StartSearch(1U, kService, 3U, 1U, 2U, {}));
    state_callback_(IClientConnection::State::kStopped);
    Gate registration{};
    EXPECT_CALL(connection_, SendWaitReply(_, _))
        .WillOnce([&registration](score::cpp::span<const std::uint8_t>, score::cpp::span<std::uint8_t> reply) {
            registration.ArriveAndWait();
            Message message{};
            message.opcode = Opcode::kRegister;
            message.client_id = 7U;
            return EncodeReply(reply, message);
        });
    auto offer = std::async(std::launch::async, [&client]() {
        return client.OfferService(kService, 3U, 1U, 2U);
    });
    ASSERT_TRUE(registration.WaitForArrival());

    // WHEN the old search stops while the offer waits for registration.
    EXPECT_TRUE(client.StopSearch(1U));
    registration.Open();
    // THEN the offer succeeds after registration and no release was sent on the unregistered connection.
    EXPECT_TRUE(offer.get());
    ASSERT_THAT(sent_messages_.size(), Eq(2U));
    EXPECT_THAT(sent_messages_[0].opcode, Eq(Opcode::kRequestService));
    EXPECT_THAT(sent_messages_[1].opcode, Eq(Opcode::kOfferService));
}

TEST_F(SdClientTest, FactoryFailureDoesNotRetainSearchAndRetryConnects)
{
    Trace("SomeipSdClient.CR_SdClient_ConnectionAndRegistrationFailure",
          "a client factory that returns null on the first Create call and succeeds on the second",
          "StartSearch is called and retried with the same search identifier",
          "the first call returns false without retaining the search and the retry connects and sends kRequestService");
    // GIVEN the factory cannot create the first connection.
    SdClient client{factory_, {}};
    EXPECT_CALL(factory_, Create(_, _))
        .WillOnce([](auto&&...) {
            return score::cpp::pmr::unique_ptr<IClientConnection>{};
        })
        .WillOnce(::testing::DoDefault());
    EXPECT_CALL(connection_, Send(_)).Times(1);
    // WHEN a search is started and retried with the same handle.
    EXPECT_FALSE(client.StartSearch(1U, kService, 3U, 1U, 2U, {}));
    EXPECT_TRUE(client.StartSearch(1U, kService, 3U, 1U, 2U, {}));
    // THEN only the retry sends a request.
    ASSERT_THAT(sent_messages_.size(), Eq(1U));
    EXPECT_THAT(sent_messages_[0].opcode, Eq(Opcode::kRequestService));
}

TEST_F(SdClientTest, StartingConnectionTimesOutWithoutSendingRegistration)
{
    Trace("SomeipSdClient.CR_SdClient_ConnectionAndRegistrationFailure",
          "a connection that remains in kStarting until the startup readiness timeout expires",
          "OfferService attempts to connect",
          "OfferService returns false and closes the connection without sending registration or command messages");
    // GIVEN the connection never leaves its starting state.
    start_state_ = IClientConnection::State::kStarting;
    SdClient client{factory_, {}};
    EXPECT_CALL(connection_, SendWaitReply(_, _)).Times(0);
    EXPECT_CALL(connection_, Send(_)).Times(0);
    EXPECT_CALL(connection_, Stop()).Times(1);
    // WHEN an offer attempts to connect.
    EXPECT_FALSE(client.OfferService(kService, 3U, 1U, 2U));
    // THEN timeout closes the connection without sending any protocol messages.
    EXPECT_TRUE(sent_messages_.empty());
}

TEST_F(SdClientTest, RetryWhileStopIsPendingDoesNotReplaceConnection)
{
    Trace("SomeipSdClient.CR_SdClient_ReconnectAfterStop",
          "a connection whose startup fails into kStopping with delayed kStopped delivery",
          "a second operation arrives before kStopped is notified",
          "the second operation returns false and retains the stopping connection without creating a replacement");
    // GIVEN startup fails and stop completion is delayed.
    start_state_ = IClientConnection::State::kStopping;
    SdClient client{factory_, {}};
    EXPECT_CALL(connection_, Stop()).WillOnce([]() {});
    EXPECT_CALL(connection_, SendWaitReply(_, _)).Times(0);
    EXPECT_FALSE(client.OfferService(kService, 3U, 1U, 2U));
    // WHEN a second operation arrives before the stopped callback.
    EXPECT_FALSE(client.Subscribe(kService, 3U, 4U, 1U));
    // THEN the pending connection is retained until its stopped notification.
    EXPECT_THAT(connection_attempts_.load(), Eq(1U));
    state_callback_(IClientConnection::State::kStopped);
}

TEST_F(SdClientTest, RegistrationTransportFailureClosesConnectionAndAllowsRetry)
{
    Trace("SomeipSdClient.CR_SdClient_ConnectionAndRegistrationFailure",
          "a connection whose first SendWaitReply registration fails with a transport error",
          "OfferService is called and then retried",
          "the first call returns false and closes the connection while the retry creates a fresh session and sends "
          "kOfferService");
    // GIVEN registration fails at the transport layer.
    SdClient client{factory_, {}};
    EXPECT_CALL(connection_, SendWaitReply(_, _))
        .WillOnce([](auto&&...) -> ReplyResult {
            return score::cpp::make_unexpected(score::os::Error::createFromErrno(EIO));
        })
        .WillOnce(::testing::DoDefault());
    // WHEN an offer is retried after the failed registration.
    EXPECT_FALSE(client.OfferService(kService, 3U, 1U, 2U));
    EXPECT_TRUE(sent_messages_.empty());
    EXPECT_TRUE(client.OfferService(kService, 3U, 1U, 2U));
    // THEN the retry creates a fresh session and sends only its offer.
    EXPECT_THAT(connection_attempts_.load(), Eq(2U));
    ASSERT_THAT(sent_messages_.size(), Eq(1U));
    EXPECT_THAT(sent_messages_[0].opcode, Eq(Opcode::kOfferService));
}

TEST_F(SdClientTest, MalformedAndWrongOpcodeRegistrationRepliesAreRejected)
{
    Trace("SomeipSdClient.CR_SdClient_ConnectionAndRegistrationFailure",
          "successive registration replies carrying an invalid protocol version and a non-kRegister opcode",
          "Subscribe is retried across the rejected sessions and a valid third session",
          "the malformed and wrong-opcode sessions return false without sending kSubscribe and only the valid "
          "registration succeeds");
    // GIVEN successive registration replies have an invalid version and an unexpected opcode.
    SdClient client{factory_, {}};
    EXPECT_CALL(connection_, SendWaitReply(_, _))
        .WillOnce([](score::cpp::span<const std::uint8_t>, score::cpp::span<std::uint8_t> reply) -> ReplyResult {
            Message message{};
            const auto result = EncodeReply(reply, message);
            reply[0] = protocol::kProtocolVersion + 1U;
            return result;
        })
        .WillOnce([](score::cpp::span<const std::uint8_t>, score::cpp::span<std::uint8_t> reply) {
            Message message{};
            message.opcode = Opcode::kAvailability;
            return EncodeReply(reply, message);
        })
        .WillOnce(::testing::DoDefault());
    // WHEN the operation retries each rejected session.
    EXPECT_FALSE(client.Subscribe(kService, 3U, 4U, 1U));
    EXPECT_FALSE(client.Subscribe(kService, 3U, 4U, 1U));
    EXPECT_TRUE(sent_messages_.empty());
    EXPECT_TRUE(client.Subscribe(kService, 3U, 4U, 1U));
    // THEN only a valid registration permits the subscription.
    EXPECT_THAT(connection_attempts_.load(), Eq(3U));
    ASSERT_THAT(sent_messages_.size(), Eq(1U));
    EXPECT_THAT(sent_messages_[0].opcode, Eq(Opcode::kSubscribe));
}

TEST_F(SdClientTest, DuplicateSearchIdPreservesOriginalTargetAndHandler)
{
    Trace("SomeipSdClient.CR_SdClient_UniqueSearchId",
          "an active search registered under search identifier 1",
          "StartSearch is called again with identifier 1 for a different target and handler",
          "the duplicate call returns false and leaves the original target and handler unchanged");
    // GIVEN an active search with a handler.
    SdClient client{factory_, {}};
    std::size_t original_calls{0U};
    std::size_t replacement_calls{0U};
    ASSERT_TRUE(client.StartSearch(1U, kService, 3U, 1U, 2U, [&original_calls](const auto&) {
        ++original_calls;
    }));
    // WHEN the same id is reused for a different target.
    EXPECT_FALSE(client.StartSearch(1U, kService, 4U, 1U, 2U, [&replacement_calls](const auto&) {
        ++replacement_calls;
    }));
    NotifyAvailability(kService, 3U, true);
    NotifyAvailability(kService, 4U, true);
    // THEN only the original target and handler remain active.
    EXPECT_THAT(original_calls, Eq(1U));
    EXPECT_THAT(replacement_calls, Eq(0U));
    EXPECT_THAT(client.GetAvailableInstances(kService, kAnyInstance), ::testing::ElementsAre(3U));
    EXPECT_THAT(sent_messages_.size(), Eq(1U));
}

TEST_F(SdClientTest, FailedReleaseRemovesSearchAndUnsearchedAvailability)
{
    Trace("SomeipSdClient.CR_SdClient_StopSearchCleanup",
          "two active searches with cached availability and a failing kReleaseService transport send",
          "StopSearch is called on the first search and then called again on the removed and an unknown identifier",
          "StopSearch returns false on send failure while removing the search and unsearched cache, and returns true "
          "for unknown identifiers");
    // GIVEN two targets have cached availability.
    SdClient client{factory_, {}};
    ASSERT_TRUE(client.StartSearch(1U, kService, 3U, 1U, 2U, {}));
    ASSERT_TRUE(client.StartSearch(2U, kService, 4U, 1U, 2U, {}));
    NotifyAvailability(kService, 3U, true);
    NotifyAvailability(kService, 4U, true);
    EXPECT_CALL(connection_, Send(_)).WillOnce([](auto&&...) {
        return score::cpp::expected_blank<score::os::Error>{
            score::cpp::make_unexpected(score::os::Error::createFromErrno(EIO))};
    });
    // WHEN releasing the first target fails.
    EXPECT_FALSE(client.StopSearch(1U));
    // THEN its search and cache are removed, the other target remains, and repeated stop is harmless.
    EXPECT_THAT(client.GetAvailableInstances(kService, kAnyInstance), ::testing::ElementsAre(4U));
    EXPECT_TRUE(client.StopSearch(1U));
    EXPECT_TRUE(client.StopSearch(99U));
}

TEST_F(SdClientTest, HandlerStoppingAnotherMatchingSearchPreventsItsDispatch)
{
    Trace("SomeipSdClient.CR_SdClient_ReentrantSearchMutation",
          "two matching searches where the first handler stops the second search",
          "an availability notification matching both searches is dispatched",
          "the stopped second search handler is not invoked and the first search retains the cached instance");
    // GIVEN the first matching handler removes the second matching search.
    SdClient client{factory_, {}};
    std::size_t second_calls{0U};
    ASSERT_TRUE(client.StartSearch(1U, kService, kAnyInstance, 1U, 2U, [&client](const auto&) {
        EXPECT_TRUE(client.StopSearch(2U));
    }));
    ASSERT_TRUE(client.StartSearch(2U, kService, 3U, 1U, 2U, [&second_calls](const auto&) {
        ++second_calls;
    }));
    // WHEN a notification snapshots both search ids before dispatch.
    NotifyAvailability(kService, 3U, true);
    // THEN the removed search is not called and the wildcard retains the instance.
    EXPECT_THAT(second_calls, Eq(0U));
    EXPECT_THAT(client.GetAvailableInstances(kService, kAnyInstance), ::testing::ElementsAre(3U));
}

TEST_F(SdClientTest, HandlerCanReplaceItsSearchWithoutRestoringOldHandler)
{
    Trace(
        "SomeipSdClient.CR_SdClient_ReentrantSearchMutation",
        "an active search whose handler stops and re-registers the same search identifier with a new handler",
        "availability notifications are dispatched twice",
        "the replacement handler receives the subsequent notification instead of the original handler being restored");
    // GIVEN a handler replaces its own search id.
    SdClient client{factory_, {}};
    std::size_t old_calls{0U};
    std::size_t new_calls{0U};
    ASSERT_TRUE(client.StartSearch(1U, kService, 3U, 1U, 2U, [&client, &old_calls, &new_calls](const auto&) {
        ++old_calls;
        EXPECT_TRUE(client.StopSearch(1U));
        EXPECT_TRUE(client.StartSearch(1U, kService, 3U, 1U, 2U, [&new_calls](const auto&) {
            ++new_calls;
        }));
    }));
    // WHEN availability changes twice.
    NotifyAvailability(kService, 3U, true);
    NotifyAvailability(kService, 3U, true);
    // THEN the replacement receives the later notification instead of the old handler.
    EXPECT_THAT(old_calls, Eq(1U));
    EXPECT_THAT(new_calls, Eq(1U));
}

TEST_F(SdClientTest, AvailabilityIgnoresWildcardInstanceDuplicatesAndUnknownWithdrawals)
{
    Trace(
        "SomeipSdClient.CR_SdClient_AvailabilityNotification,"
        "SomeipSdClient.CR_SdClient_IgnoreInvalidNotifications",
        "an active wildcard search recording availability notifications",
        "wildcard announcements, unknown withdrawals, duplicate availability, and a genuine arrival followed by "
        "withdrawal arrive",
        "invalid and duplicate notifications are ignored while arrival and withdrawal invoke the handler with the "
        "updated instance lists and leave the cache empty");
    // GIVEN a search recording received instance lists.
    std::vector<std::vector<std::uint16_t>> notifications{};
    SdClient client{factory_, {}};
    ASSERT_TRUE(client.StartSearch(1U, kService, kAnyInstance, 1U, 2U, [&notifications](const auto& instances) {
        notifications.push_back(instances);
    }));
    // WHEN wildcard instances, unknown withdrawals, duplicate availability, and a withdrawal arrive.
    NotifyAvailability(kService, kAnyInstance, true);
    NotifyAvailability(kService, kAnyInstance, false);
    NotifyAvailability(kService, 3U, false);
    NotifyAvailability(kService, 3U, true);
    NotifyAvailability(kService, 3U, true);
    NotifyAvailability(kService, 3U, false);
    // THEN only the genuine arrival and withdrawal invoke the handler with updated lists.
    EXPECT_THAT(notifications, ::testing::ElementsAre(std::vector<std::uint16_t>{3U}, std::vector<std::uint16_t>{}));
    EXPECT_TRUE(client.GetAvailableInstances(kService, kAnyInstance).empty());
}

TEST_F(SdClientTest, MalformedAndClientDirectedNotificationsDoNotChangeAvailability)
{
    Trace("SomeipSdClient.CR_SdClient_IgnoreInvalidNotifications",
          "an active search receiving truncated, oversized, wrong-version, client-to-daemon command and unknown opcode "
          "frames",
          "each invalid notification frame is delivered followed by a valid availability frame",
          "all invalid frames are ignored without updating availability or invoking the handler while the valid frame "
          "succeeds");
    // GIVEN an active search and a valid availability frame.
    SdClient client{factory_, {}};
    std::size_t calls{0U};
    ASSERT_TRUE(client.StartSearch(1U, kService, 3U, 1U, 2U, [&calls](const auto&) {
        ++calls;
    }));
    Message message{};
    message.opcode = Opcode::kAvailability;
    message.service = kService;
    message.instance = 3U;
    message.flag = 1U;
    auto buffer = protocol::Encode(message).value();
    // WHEN truncated, oversized and wrong-version frames are received.
    notify_callback_(score::cpp::span<const std::uint8_t>{buffer.data(), buffer.size() - 1U});
    std::vector<std::uint8_t> oversized{buffer.cbegin(), buffer.cend()};
    oversized.push_back(0U);
    notify_callback_(score::cpp::span<const std::uint8_t>{oversized.data(), oversized.size()});
    buffer[0] = protocol::kProtocolVersion + 1U;
    notify_callback_(score::cpp::span<const std::uint8_t>{buffer.data(), buffer.size()});
    // WHEN client-directed and unknown opcodes and an invalid flag are received as notifications.
    for (const auto opcode : {Opcode::kRegister,
                              Opcode::kRequestService,
                              Opcode::kReleaseService,
                              Opcode::kSubscribe,
                              Opcode::kUnsubscribe,
                              Opcode::kOfferService,
                              Opcode::kStopOfferService})
    {
        message.opcode = opcode;
        buffer = protocol::Encode(message).value();
        notify_callback_(score::cpp::span<const std::uint8_t>{buffer.data(), buffer.size()});
    }
    message.opcode = Opcode::kAvailability;
    buffer = protocol::Encode(message).value();
    // Encode rejects unknown opcodes, so the frame is crafted by overwriting the opcode byte.
    buffer[1] = 0xFFU;
    notify_callback_(score::cpp::span<const std::uint8_t>{buffer.data(), buffer.size()});
    message.opcode = Opcode::kAvailability;
    buffer = protocol::Encode(message).value();
    buffer[7] = 2U;
    notify_callback_(score::cpp::span<const std::uint8_t>{buffer.data(), buffer.size()});
    // THEN no invalid frame reaches the handler or populates the cache; a valid frame still works.
    EXPECT_THAT(calls, Eq(0U));
    EXPECT_TRUE(client.GetAvailableInstances(kService, 3U).empty());
    NotifyAvailability(kService, 3U, true);
    EXPECT_THAT(calls, Eq(1U));
}

TEST_F(SdClientTest, SubscriptionStateReportsAcknowledgementAndLossWithWireFields)
{
    Trace(
        "SomeipSdClient.CR_SdClient_SubscriptionStateCallback",
        "a client with a registered subscription state handler",
        "kSubscriptionState notifications with flag 1 and flag 0 arrive from the daemon",
        "both state transitions are delivered to the handler with the decoded service, instance, eventgroup and flag");
    // GIVEN a subscription state handler checking the complete notification.
    std::vector<bool> states{};
    SdClient client{factory_, [&states](auto service, auto instance, auto eventgroup, bool acknowledged) {
                        EXPECT_THAT(service, Eq(kService));
                        EXPECT_THAT(instance, Eq(3U));
                        EXPECT_THAT(eventgroup, Eq(0xABCDU));
                        states.push_back(acknowledged);
                    }};
    ASSERT_TRUE(client.Subscribe(kService, 3U, 0xABCDU, 1U));
    Message message{};
    message.opcode = Opcode::kSubscriptionState;
    message.service = kService;
    message.instance = 3U;
    message.eventgroup = 0xABCDU;
    // WHEN the daemon acknowledges and then withdraws the subscription.
    message.flag = 1U;
    auto buffer = protocol::Encode(message).value();
    notify_callback_(score::cpp::span<const std::uint8_t>{buffer.data(), buffer.size()});
    message.flag = 0U;
    buffer = protocol::Encode(message).value();
    notify_callback_(score::cpp::span<const std::uint8_t>{buffer.data(), buffer.size()});
    // THEN both state transitions are delivered with their original fields.
    EXPECT_THAT(states, ::testing::ElementsAre(true, false));
}

TEST_F(SdClientTest, SubscriptionNotificationWithoutHandlerIsHarmless)
{
    Trace(
        "SomeipSdClient.CR_SdClient_SubscriptionStateCallback,"
        "SomeipSdClient.CR_SdClient_EventGroupSubscribeAndUnsubscribe",
        "a registered client constructed without a subscription state handler",
        "a kSubscriptionState notification arrives and Unsubscribe is subsequently called",
        "the notification is ignored harmlessly and Unsubscribe sends kUnsubscribe with the original fields");
    // GIVEN a registered client without a subscription state handler.
    SdClient client{factory_, {}};
    ASSERT_TRUE(client.Subscribe(kService, 3U, 4U, 1U));
    Message message{};
    message.opcode = Opcode::kSubscriptionState;
    const auto buffer = protocol::Encode(message).value();
    // WHEN a subscription notification arrives without a handler.
    notify_callback_(score::cpp::span<const std::uint8_t>{buffer.data(), buffer.size()});
    // THEN the session still accepts an unsubscribe with the original target.
    EXPECT_TRUE(client.Unsubscribe(kService, 3U, 4U));
    ASSERT_THAT(sent_messages_.size(), Eq(2U));
    EXPECT_THAT(sent_messages_[1].opcode, Eq(Opcode::kUnsubscribe));
    EXPECT_THAT(sent_messages_[1].service, Eq(kService));
    EXPECT_THAT(sent_messages_[1].instance, Eq(3U));
    EXPECT_THAT(sent_messages_[1].eventgroup, Eq(4U));
}

TEST_F(SdClientTest, StopOfferPreservesBoundaryFieldsAndPropagatesSendFailure)
{
    Trace("SomeipSdClient.CR_SdClient_OfferAndStopOffer",
          "a disconnected client with boundary service and instance identifiers and a failing first send",
          "StopOfferService is called and then retried",
          "the failed send returns false and the retry sends kStopOfferService with untruncated fields over the single "
          "session");
    // GIVEN a disconnected client, the largest concrete instance and a failed first send.
    SdClient client{factory_, {}};
    constexpr auto service = std::numeric_limits<std::uint16_t>::max();
    constexpr std::uint16_t instance{kAnyInstance - 1U};
    EXPECT_CALL(connection_, Send(_))
        .WillOnce([](auto&&...) {
            return score::cpp::expected_blank<score::os::Error>{
                score::cpp::make_unexpected(score::os::Error::createFromErrno(EIO))};
        })
        .WillOnce(::testing::DoDefault());
    // WHEN stopping an offer before any other operation and retrying the failed send.
    EXPECT_FALSE(client.StopOfferService(service, instance));
    EXPECT_TRUE(client.StopOfferService(service, instance));
    // THEN it registers only once and retries the stop with untruncated fields.
    EXPECT_THAT(connection_attempts_.load(), Eq(1U));
    ASSERT_THAT(sent_messages_.size(), Eq(1U));
    EXPECT_THAT(sent_messages_[0].opcode, Eq(Opcode::kStopOfferService));
    EXPECT_THAT(sent_messages_[0].service, Eq(service));
    EXPECT_THAT(sent_messages_[0].instance, Eq(instance));
}

TEST_F(SdClientTest, OfferServicePreservesWireFieldsAndPropagatesSendFailure)
{
    Trace("SomeipSdClient.CR_SdClient_OfferAndStopOffer",
          "a client with non-trivial service, instance, major and minor values and a failing first send",
          "OfferService is called and then retried",
          "the first call returns false on send failure and the retry sends kOfferService with all untruncated wire "
          "fields");
    SdClient client{factory_, {}};
    constexpr std::uint16_t service{0xBEEFU};
    constexpr std::uint16_t instance{0x1234U};
    constexpr std::uint8_t major{0xFEU};
    constexpr std::uint32_t minor{0x89ABCDEFU};
    EXPECT_CALL(connection_, Send(_))
        .WillOnce([](auto&&...) {
            return score::cpp::expected_blank<score::os::Error>{
                score::cpp::make_unexpected(score::os::Error::createFromErrno(EIO))};
        })
        .WillOnce(::testing::DoDefault());

    EXPECT_FALSE(client.OfferService(service, instance, major, minor));
    EXPECT_TRUE(client.OfferService(service, instance, major, minor));

    ASSERT_THAT(sent_messages_.size(), Eq(1U));
    EXPECT_THAT(sent_messages_[0].opcode, Eq(Opcode::kOfferService));
    EXPECT_THAT(sent_messages_[0].service, Eq(service));
    EXPECT_THAT(sent_messages_[0].instance, Eq(instance));
    EXPECT_THAT(sent_messages_[0].major, Eq(major));
    EXPECT_THAT(sent_messages_[0].minor, Eq(minor));
}

TEST_F(SdClientTest, SubscribeAndUnsubscribePreserveWireFieldsAndPropagateSendFailure)
{
    Trace("SomeipSdClient.CR_SdClient_EventGroupSubscribeAndUnsubscribe",
          "a client with non-trivial service, instance, eventgroup and major values where initial sends fail",
          "Subscribe and Unsubscribe are each called with a failing send and then retried",
          "transport send failures return false and retries send kSubscribe and kUnsubscribe with untruncated fields");
    SdClient client{factory_, {}};
    constexpr std::uint16_t service{0xCAFEU};
    constexpr std::uint16_t instance{0x0456U};
    constexpr std::uint16_t eventgroup{0x9ABCU};
    constexpr std::uint8_t major{0x7FU};
    EXPECT_CALL(connection_, Send(_))
        .WillOnce([](auto&&...) {
            return score::cpp::expected_blank<score::os::Error>{
                score::cpp::make_unexpected(score::os::Error::createFromErrno(EIO))};
        })
        .WillOnce(::testing::DoDefault())
        .WillOnce([](auto&&...) {
            return score::cpp::expected_blank<score::os::Error>{
                score::cpp::make_unexpected(score::os::Error::createFromErrno(EIO))};
        })
        .WillOnce(::testing::DoDefault());

    EXPECT_FALSE(client.Subscribe(service, instance, eventgroup, major));
    EXPECT_TRUE(client.Subscribe(service, instance, eventgroup, major));
    EXPECT_FALSE(client.Unsubscribe(service, instance, eventgroup));
    EXPECT_TRUE(client.Unsubscribe(service, instance, eventgroup));

    ASSERT_THAT(sent_messages_.size(), Eq(2U));
    EXPECT_THAT(sent_messages_[0].opcode, Eq(Opcode::kSubscribe));
    EXPECT_THAT(sent_messages_[0].service, Eq(service));
    EXPECT_THAT(sent_messages_[0].instance, Eq(instance));
    EXPECT_THAT(sent_messages_[0].eventgroup, Eq(eventgroup));
    EXPECT_THAT(sent_messages_[0].major, Eq(major));
    EXPECT_THAT(sent_messages_[1].opcode, Eq(Opcode::kUnsubscribe));
    EXPECT_THAT(sent_messages_[1].service, Eq(service));
    EXPECT_THAT(sent_messages_[1].instance, Eq(instance));
    EXPECT_THAT(sent_messages_[1].eventgroup, Eq(eventgroup));
}

TEST_F(SdClientTest, SearchWaitingForHandlerFailsWhenConnectionStops)
{
    Trace("SomeipSdClient.CR_SdClient_SearchRequestDeduplication",
          "a search handler holding search_mutex_ while a second StartSearch waits",
          "the connection stops before the handler returns and the second search is later retried",
          "the waiting StartSearch returns false without sending or retaining the handle and the retry reconnects and "
          "succeeds");
    // GIVEN a handler holding search dispatch while another search starts.
    SdClient client{factory_, {}};
    Gate handler{};
    ASSERT_TRUE(client.StartSearch(1U, kService, 3U, 1U, 2U, [&handler](const auto&) {
        handler.ArriveAndWait();
    }));
    auto notify = std::async(std::launch::async, [this]() {
        NotifyAvailability(kService, 3U, true);
    });
    const bool handler_entered = handler.WaitForArrival();
    EXPECT_TRUE(handler_entered);
    if (!handler_entered)
    {
        handler.Open();
        notify.get();
        return;
    }
    auto search = std::async(std::launch::async, [&client]() {
        return client.StartSearch(2U, kService, 4U, 1U, 2U, {});
    });
    EXPECT_THAT(search.wait_for(std::chrono::milliseconds{50}), Eq(std::future_status::timeout));
    // WHEN the connection stops before the handler releases dispatch.
    state_callback_(IClientConnection::State::kStopped);
    handler.Open();
    notify.get();
    // THEN the pending request fails without a send and its handle can be retried after reconnection.
    EXPECT_FALSE(search.get());
    EXPECT_THAT(sent_messages_.size(), Eq(1U));
    EXPECT_TRUE(client.StartSearch(2U, kService, 4U, 1U, 2U, {}));
    EXPECT_THAT(connection_attempts_.load(), Eq(2U));
    ASSERT_THAT(sent_messages_.size(), Eq(2U));
    EXPECT_THAT(sent_messages_[1].opcode, Eq(Opcode::kRequestService));
    EXPECT_THAT(sent_messages_[1].instance, Eq(4U));
}

}  // namespace
}  // namespace score::someip_sd
