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
#include "score/someip/sd_protocol/sd_protocol.h"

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
#include <cstdio>
#include <cstdlib>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

namespace score::someip_sd
{
namespace
{

using score::message_passing::ClientConnectionMock;
using score::message_passing::ClientConnectionMockFacade;
using score::message_passing::ClientFactoryMock;
using score::message_passing::IClientConnection;
using score::someip_sd::protocol::Message;
using score::someip_sd::protocol::Opcode;
using ::testing::_;
using ::testing::Eq;
using ::testing::NiceMock;

using ReplyResult = score::cpp::expected<score::cpp::span<const std::uint8_t>, score::os::Error>;

constexpr std::chrono::seconds kWaitTimeout{2};
constexpr std::chrono::seconds kGateTimeout{8};
constexpr std::chrono::seconds kWatchdogTimeout{20};

class Watchdog final
{
  public:
    Watchdog()
        : worker_{[this]() {
              if (finished_future_.wait_for(kWatchdogTimeout) != std::future_status::ready)
              {
                  std::fputs("SD client test watchdog expired; terminating.\n", stderr);
                  std::fflush(stderr);
                  std::_Exit(EXIT_FAILURE);
              }
          }}
    {
    }

    ~Watchdog()
    {
        finished_.set_value();
        worker_.join();
    }

    Watchdog(const Watchdog&) = delete;
    Watchdog& operator=(const Watchdog&) = delete;
    Watchdog(Watchdog&&) = delete;
    Watchdog& operator=(Watchdog&&) = delete;

  private:
    std::promise<void> finished_{};
    std::future<void> finished_future_{finished_.get_future()};
    std::thread worker_;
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

ReplyResult EncodeReply(score::cpp::span<std::uint8_t> reply, const Message& message)
{
    const auto buffer = protocol::Encode(message);
    std::copy(buffer.cbegin(), buffer.cend(), reply.begin());
    return score::cpp::span<const std::uint8_t>{reply.data(), buffer.size()};
}

ReplyResult RegistrationError()
{
    return score::cpp::make_unexpected(score::os::Error::createFromErrno(EPIPE));
}

template <typename T>
T WaitAndGet(std::future<T>& result)
{
    if (result.wait_for(kWaitTimeout) != std::future_status::ready)
    {
        std::fputs("SD client test worker did not finish; terminating.\n", stderr);
        std::fflush(stderr);
        std::_Exit(EXIT_FAILURE);
    }
    return result.get();
}

class TrackingConnection final : public ClientConnectionMockFacade
{
  public:
    TrackingConnection(ClientConnectionMock& mock, std::atomic<std::uint32_t>& destruction_count, Gate* before_send)
        : ClientConnectionMockFacade{mock},
          mock_{mock},
          destruction_count_{destruction_count},
          before_send_{before_send}
    {
    }

    TrackingConnection(const TrackingConnection&) = delete;
    TrackingConnection& operator=(const TrackingConnection&) = delete;
    TrackingConnection(TrackingConnection&&) = delete;
    TrackingConnection& operator=(TrackingConnection&&) = delete;

    ~TrackingConnection() override
    {
        ++destruction_count_;
    }

    ReplyResult SendWaitReply(score::cpp::span<const std::uint8_t> request,
                              score::cpp::span<std::uint8_t> reply) noexcept override
    {
        // Keep only test-owned references across the gate, even if a broken implementation destroys this facade.
        auto& mock = mock_;
        auto* const before_send = before_send_;
        if (before_send != nullptr)
        {
            before_send->ArriveAndWait();
        }
        return mock.SendWaitReply(request, reply);
    }

  private:
    ClientConnectionMock& mock_;
    std::atomic<std::uint32_t>& destruction_count_;
    Gate* before_send_;
};

class SdClientTest : public ::testing::Test
{
  protected:
    SdClientTest()
    {
        ON_CALL(factory_, Create(_, _)).WillByDefault([this](auto&&...) {
            return score::cpp::pmr::make_unique<TrackingConnection>(
                score::cpp::pmr::new_delete_resource(), connection_, destruction_count_, before_send_);
        });
        ON_CALL(connection_, Start(_, _))
            .WillByDefault([this](IClientConnection::StateCallback state_callback,
                                  IClientConnection::NotifyCallback notify_callback) {
                state_callback_ = std::move(state_callback);
                notify_callback_ = std::move(notify_callback);
                state_callback_(start_state_);
            });
        ON_CALL(connection_, Send(_)).WillByDefault([](auto&&) {
            return score::cpp::expected_blank<score::os::Error>{};
        });
        ON_CALL(connection_, SendWaitReply(_, _))
            .WillByDefault([](score::cpp::span<const std::uint8_t> request, score::cpp::span<std::uint8_t> reply) {
                const auto decoded = protocol::Decode(request.data(), request.size());
                EXPECT_TRUE(decoded.has_value());
                if (decoded.has_value())
                {
                    EXPECT_THAT(decoded->opcode, Eq(Opcode::kRegister));
                }
                Message message{};
                message.opcode = Opcode::kRegister;
                message.client_id = 0x1234U;
                return EncodeReply(reply, message);
            });
        ON_CALL(connection_, Stop()).WillByDefault([this]() {
            if (complete_stop_)
            {
                state_callback_(IClientConnection::State::kStopping);
                state_callback_(IClientConnection::State::kStopped);
            }
            else
            {
                state_callback_(IClientConnection::State::kStopping);
            }
        });
    }

    void CompleteStopped()
    {
        ASSERT_FALSE(state_callback_.empty());
        state_callback_(IClientConnection::State::kStopped);
    }

    Watchdog watchdog_{};
    NiceMock<ClientConnectionMock> connection_{};
    NiceMock<ClientFactoryMock> factory_{};
    IClientConnection::StateCallback state_callback_{};
    IClientConnection::NotifyCallback notify_callback_{};
    IClientConnection::State start_state_{IClientConnection::State::kReady};
    std::atomic<std::uint32_t> destruction_count_{0U};
    Gate* before_send_{nullptr};
    bool complete_stop_{false};
};

// Verifies: REQ-SOMEIP-SD-TBD, ASIL QM.
TEST_F(SdClientTest, RegistrationReplyMayArriveAfterReadinessTimeout)
{
    constexpr std::chrono::milliseconds readiness_timeout{20};
    std::promise<void> registration_started{};
    auto registration_started_future = registration_started.get_future();
    std::promise<void> release_reply{};
    auto release_reply_future = release_reply.get_future();
    complete_stop_ = true;
    EXPECT_CALL(connection_, SendWaitReply(_, _))
        .WillOnce([&](score::cpp::span<const std::uint8_t>, score::cpp::span<std::uint8_t> reply) {
            registration_started.set_value();
            EXPECT_THAT(release_reply_future.wait_for(kGateTimeout), Eq(std::future_status::ready));
            Message message{};
            message.opcode = Opcode::kRegister;
            message.client_id = 0x1234U;
            return EncodeReply(reply, message);
        });

    SdClient client{factory_, {}, {}};
    auto result = std::async(std::launch::async, [&client, readiness_timeout]() {
        return client.Connect(readiness_timeout);
    });
    const auto started = registration_started_future.wait_for(kWaitTimeout);
    EXPECT_THAT(started, Eq(std::future_status::ready));
    if (started == std::future_status::ready)
    {
        EXPECT_THAT(result.wait_for(readiness_timeout * 2), Eq(std::future_status::timeout));
    }
    release_reply.set_value();
    const auto client_id = WaitAndGet(result);
    ASSERT_TRUE(client_id.has_value());
    EXPECT_THAT(client_id.value(), Eq(0x1234U));
}

// Verifies: REQ-SOMEIP-SD-TBD, ASIL QM.
TEST_F(SdClientTest, AlreadyReadyConnectionAcceptsZeroReadinessTimeout)
{
    complete_stop_ = true;
    EXPECT_CALL(connection_, SendWaitReply(_, _)).Times(1);
    SdClient client{factory_, {}, {}};
    const auto client_id = client.Connect(std::chrono::milliseconds::zero());
    ASSERT_TRUE(client_id.has_value());
    EXPECT_THAT(client_id.value(), Eq(0x1234U));
}

// Verifies: REQ-SOMEIP-SD-TBD, ASIL QM.
TEST_F(SdClientTest, ReadinessTimeoutRetainsConnectionUntilStoppedAndAllowsReconnect)
{
    EXPECT_CALL(factory_, Create(_, _)).Times(2);
    EXPECT_CALL(connection_, Stop()).Times(2);
    {
        SdClient client{factory_, {}, {}};
        start_state_ = IClientConnection::State::kStarting;

        EXPECT_FALSE(client.Connect(std::chrono::milliseconds::zero()).has_value());
        EXPECT_FALSE(client.RequestService(1U, 2U, 3U, 4U));
        EXPECT_FALSE(client.Connect(std::chrono::milliseconds{10}).has_value());
        EXPECT_THAT(destruction_count_.load(), Eq(0U));

        CompleteStopped();
        EXPECT_THAT(destruction_count_.load(), Eq(1U));
        start_state_ = IClientConnection::State::kReady;
        complete_stop_ = true;

        const auto client_id = client.Connect(std::chrono::milliseconds{100});
        ASSERT_TRUE(client_id.has_value());
        EXPECT_THAT(client_id.value(), Eq(0x1234U));
    }
    EXPECT_THAT(destruction_count_.load(), Eq(2U));
}

// Verifies: REQ-SOMEIP-SD-TBD, ASIL QM.
TEST_F(SdClientTest, FailedRegistrationRetainsConnectionUntilStoppedAndAllowsReconnect)
{
    EXPECT_CALL(factory_, Create(_, _)).Times(2);
    EXPECT_CALL(connection_, Stop()).Times(2);
    EXPECT_CALL(connection_, SendWaitReply(_, _))
        .WillOnce([](auto&&...) {
            return RegistrationError();
        })
        .WillRepeatedly(::testing::DoDefault());
    {
        SdClient client{factory_, {}, {}};
        EXPECT_FALSE(client.Connect(std::chrono::milliseconds{100}).has_value());
        EXPECT_FALSE(client.RequestService(1U, 2U, 3U, 4U));
        EXPECT_FALSE(client.Connect(std::chrono::milliseconds{100}).has_value());
        EXPECT_THAT(destruction_count_.load(), Eq(0U));

        CompleteStopped();
        EXPECT_THAT(destruction_count_.load(), Eq(1U));
        complete_stop_ = true;
        const auto client_id = client.Connect(std::chrono::milliseconds{100});
        ASSERT_TRUE(client_id.has_value());
        EXPECT_THAT(client_id.value(), Eq(0x1234U));
    }
    EXPECT_THAT(destruction_count_.load(), Eq(2U));
}

// Verifies: REQ-SOMEIP-SD-TBD, ASIL QM.
TEST_F(SdClientTest, DestructorWaitsForAsynchronousStoppedCallback)
{
    complete_stop_ = true;
    auto client =
        std::make_unique<SdClient>(factory_, SdClient::AvailabilityHandler{}, SdClient::SubscriptionStateHandler{});
    ASSERT_TRUE(client->Connect(std::chrono::milliseconds{100}).has_value());

    std::promise<void> stop_called{};
    auto stop_called_future = stop_called.get_future();
    EXPECT_CALL(connection_, Stop()).WillOnce([this, &stop_called]() {
        state_callback_(IClientConnection::State::kStopping);
        stop_called.set_value();
    });
    auto destruction = std::async(std::launch::async, [&client]() {
        client.reset();
    });
    const auto stopped = stop_called_future.wait_for(kWaitTimeout);
    EXPECT_THAT(stopped, Eq(std::future_status::ready));
    if (stopped == std::future_status::ready)
    {
        EXPECT_THAT(destruction.wait_for(std::chrono::milliseconds{50}), Eq(std::future_status::timeout));
        EXPECT_THAT(destruction_count_.load(), Eq(0U));
        CompleteStopped();
    }
    WaitAndGet(destruction);
    EXPECT_THAT(destruction_count_.load(), Eq(1U));
}

// Verifies: REQ-SOMEIP-SD-TBD, ASIL QM.
TEST_F(SdClientTest, InvalidRegistrationRepliesAreRejectedAndClosed)
{
    complete_stop_ = true;
    EXPECT_CALL(connection_, SendWaitReply(_, _))
        .WillOnce([](score::cpp::span<const std::uint8_t>, score::cpp::span<std::uint8_t> reply) {
            Message message{};
            const auto result = EncodeReply(reply, message);
            reply[0] = 0xFFU;
            return result;
        })
        .WillOnce([](score::cpp::span<const std::uint8_t>, score::cpp::span<std::uint8_t> reply) {
            Message message{};
            const auto result = EncodeReply(reply, message);
            return ReplyResult{score::cpp::span<const std::uint8_t>{result->data(), result->size() - 1U}};
        })
        .WillOnce([](score::cpp::span<const std::uint8_t>, score::cpp::span<std::uint8_t> reply) {
            Message message{};
            message.opcode = Opcode::kAvailability;
            return EncodeReply(reply, message);
        })
        .WillRepeatedly(::testing::DoDefault());
    EXPECT_CALL(connection_, Stop()).Times(4);
    {
        SdClient client{factory_, {}, {}};
        for (std::uint32_t attempt{0U}; attempt < 3U; ++attempt)
        {
            EXPECT_FALSE(client.Connect(std::chrono::milliseconds{100}).has_value());
            EXPECT_THAT(destruction_count_.load(), Eq(attempt + 1U));
        }
        EXPECT_TRUE(client.Connect(std::chrono::milliseconds{100}).has_value());
    }
    EXPECT_THAT(destruction_count_.load(), Eq(4U));
}

// Verifies: REQ-SOMEIP-SD-TBD, ASIL QM.
TEST_F(SdClientTest, StoppedBeforeUnderlyingSendDoesNotDestroyPinnedConnection)
{
    // The facade has been entered, but the underlying send has not yet been admitted.
    Gate before_send{};
    before_send_ = &before_send;
    complete_stop_ = true;
    EXPECT_CALL(connection_, SendWaitReply(_, _)).WillOnce([](auto&&...) {
        return RegistrationError();
    });

    SdClient client{factory_, {}, {}};
    auto result = std::async(std::launch::async, [&client]() {
        return client.Connect(std::chrono::milliseconds{100});
    });
    const bool entered = before_send.WaitForArrival();
    EXPECT_TRUE(entered);
    std::future<void> stopped{};
    if (entered)
    {
        stopped = std::async(std::launch::async, [this]() {
            state_callback_(IClientConnection::State::kStopping);
            state_callback_(IClientConnection::State::kStopped);
        });
        EXPECT_THAT(stopped.wait_for(kWaitTimeout), Eq(std::future_status::ready));
        EXPECT_THAT(destruction_count_.load(), Eq(0U));
    }
    before_send.Open();
    if (stopped.valid())
    {
        WaitAndGet(stopped);
    }
    EXPECT_FALSE(WaitAndGet(result).has_value());
    EXPECT_FALSE(before_send.TimedOut());
    EXPECT_THAT(destruction_count_.load(), Eq(1U));
}

// Verifies: REQ-SOMEIP-SD-TBD, ASIL QM.
TEST_F(SdClientTest, StoppedDuringRegistrationDoesNotWaitOrDestroyConnectionEarly)
{
    Gate registration{};
    complete_stop_ = true;
    EXPECT_CALL(connection_, SendWaitReply(_, _)).WillOnce([&registration](auto&&...) {
        registration.ArriveAndWait();
        return RegistrationError();
    });

    SdClient client{factory_, {}, {}};
    auto result = std::async(std::launch::async, [&client]() {
        return client.Connect(std::chrono::milliseconds{100});
    });
    const bool entered = registration.WaitForArrival();
    EXPECT_TRUE(entered);
    std::future<void> stopped{};
    if (entered)
    {
        stopped = std::async(std::launch::async, [this]() {
            state_callback_(IClientConnection::State::kStopping);
            state_callback_(IClientConnection::State::kStopped);
        });
        EXPECT_THAT(stopped.wait_for(kWaitTimeout), Eq(std::future_status::ready));
        EXPECT_THAT(destruction_count_.load(), Eq(0U));
    }
    registration.Open();
    if (stopped.valid())
    {
        WaitAndGet(stopped);
    }
    EXPECT_FALSE(WaitAndGet(result).has_value());
    EXPECT_FALSE(registration.TimedOut());
    EXPECT_THAT(destruction_count_.load(), Eq(1U));
}

// Verifies: REQ-SOMEIP-SD-TBD, ASIL QM.
TEST_F(SdClientTest, RegistrationCanFinishBeforeStoppedWithoutEarlyDestruction)
{
    Gate registration{};
    EXPECT_CALL(connection_, SendWaitReply(_, _))
        .WillOnce([&registration](score::cpp::span<const std::uint8_t>, score::cpp::span<std::uint8_t> reply) {
            registration.ArriveAndWait();
            Message message{};
            message.opcode = Opcode::kRegister;
            message.client_id = 0x1234U;
            return EncodeReply(reply, message);
        });

    SdClient client{factory_, {}, {}};
    auto result = std::async(std::launch::async, [&client]() {
        return client.Connect(std::chrono::milliseconds{100});
    });
    const bool entered = registration.WaitForArrival();
    EXPECT_TRUE(entered);
    std::future<void> stopping{};
    if (entered)
    {
        stopping = std::async(std::launch::async, [this]() {
            state_callback_(IClientConnection::State::kStopping);
        });
        EXPECT_THAT(stopping.wait_for(kWaitTimeout), Eq(std::future_status::ready));
    }
    registration.Open();
    if (stopping.valid())
    {
        WaitAndGet(stopping);
    }
    if (!entered)
    {
        EXPECT_FALSE(WaitAndGet(result).has_value());
        if (!state_callback_.empty())
        {
            CompleteStopped();
        }
        return;
    }
    const auto completed_before_stopped = result.wait_for(kWaitTimeout);
    EXPECT_THAT(completed_before_stopped, Eq(std::future_status::ready));
    EXPECT_THAT(destruction_count_.load(), Eq(0U));
    if (!state_callback_.empty())
    {
        auto stopped = std::async(std::launch::async, [this]() {
            state_callback_(IClientConnection::State::kStopped);
        });
        WaitAndGet(stopped);
    }
    EXPECT_FALSE(WaitAndGet(result).has_value());
    EXPECT_FALSE(registration.TimedOut());
    EXPECT_THAT(destruction_count_.load(), Eq(1U));
}

// Verifies: REQ-SOMEIP-SD-TBD, ASIL QM.
TEST_F(SdClientTest, SynchronousStopFromNotifyDoesNotWaitForRegistration)
{
    Gate registration{};
    std::atomic<bool> stop_returned{false};
    complete_stop_ = true;
    EXPECT_CALL(connection_, Stop()).Times(1);
    EXPECT_CALL(connection_, SendWaitReply(_, _)).WillOnce([&registration](auto&&...) {
        registration.ArriveAndWait();
        return RegistrationError();
    });

    SdClient client{factory_,
                    [this, &stop_returned](std::uint16_t, std::uint16_t, bool) {
                        connection_.Stop();
                        stop_returned.store(true);
                    },
                    {}};
    auto result = std::async(std::launch::async, [&client]() {
        return client.Connect(std::chrono::milliseconds{100});
    });
    const bool entered = registration.WaitForArrival();
    EXPECT_TRUE(entered);
    std::future<void> notified{};
    Message notification{};
    notification.opcode = Opcode::kAvailability;
    const auto buffer = protocol::Encode(notification);
    if (entered)
    {
        notified = std::async(std::launch::async, [this, &buffer]() {
            notify_callback_(score::cpp::span<const std::uint8_t>{buffer.data(), buffer.size()});
        });
        EXPECT_THAT(notified.wait_for(kWaitTimeout), Eq(std::future_status::ready));
        EXPECT_TRUE(stop_returned.load());
        EXPECT_THAT(destruction_count_.load(), Eq(0U));
    }
    registration.Open();
    if (notified.valid())
    {
        WaitAndGet(notified);
    }
    EXPECT_FALSE(WaitAndGet(result).has_value());
    EXPECT_FALSE(registration.TimedOut());
    EXPECT_THAT(destruction_count_.load(), Eq(1U));
}

// Verifies: REQ-SOMEIP-SD-TBD, ASIL QM.
TEST_F(SdClientTest, ConcurrentConnectWaitsForRegistrationToFinish)
{
    Gate registration{};
    std::promise<void> second_started{};
    auto second_started_future = second_started.get_future();
    complete_stop_ = true;
    EXPECT_CALL(factory_, Create(_, _)).Times(1);
    EXPECT_CALL(connection_, SendWaitReply(_, _))
        .WillOnce([&registration](score::cpp::span<const std::uint8_t>, score::cpp::span<std::uint8_t> reply) {
            registration.ArriveAndWait();
            Message message{};
            message.opcode = Opcode::kRegister;
            message.client_id = 0x1234U;
            return EncodeReply(reply, message);
        });

    SdClient client{factory_, {}, {}};
    auto first = std::async(std::launch::async, [&client]() {
        return client.Connect(std::chrono::milliseconds{100});
    });
    const bool registered = registration.WaitForArrival();
    EXPECT_TRUE(registered);
    std::future<std::optional<std::uint16_t>> second{};
    if (registered)
    {
        second = std::async(std::launch::async, [&client, &second_started]() {
            second_started.set_value();
            return client.Connect(std::chrono::milliseconds{100});
        });
        EXPECT_THAT(second_started_future.wait_for(kWaitTimeout), Eq(std::future_status::ready));
        EXPECT_THAT(second.wait_for(std::chrono::milliseconds{50}), Eq(std::future_status::timeout));
    }

    registration.Open();
    const auto client_id = WaitAndGet(first);
    ASSERT_TRUE(client_id.has_value());
    EXPECT_THAT(client_id.value(), Eq(0x1234U));
    if (second.valid())
    {
        EXPECT_FALSE(WaitAndGet(second).has_value());
    }
    EXPECT_FALSE(registration.TimedOut());
}

// Verifies: REQ-SOMEIP-SD-TBD, ASIL QM.
TEST_F(SdClientTest, UnexpectedDisconnectFailsOperationsUntilExplicitReconnect)
{
    complete_stop_ = true;
    EXPECT_CALL(factory_, Create(_, _)).Times(2);
    EXPECT_CALL(connection_, Stop()).Times(1);
    SdClient client{factory_, {}, {}};

    const auto client_id = client.Connect(std::chrono::milliseconds{100});
    ASSERT_TRUE(client_id.has_value());
    state_callback_(IClientConnection::State::kStopping);
    EXPECT_FALSE(client.RequestService(1U, 2U, 3U, 4U));
    EXPECT_FALSE(client.Connect(std::chrono::milliseconds{100}).has_value());

    CompleteStopped();
    const auto reconnected_client_id = client.Connect(std::chrono::milliseconds{100});
    ASSERT_TRUE(reconnected_client_id.has_value());
    EXPECT_THAT(reconnected_client_id.value(), Eq(0x1234U));
}

}  // namespace
}  // namespace score::someip_sd
