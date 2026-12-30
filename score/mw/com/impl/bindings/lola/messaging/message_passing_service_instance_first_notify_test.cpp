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
// AI Disclosure: This file was largely AI-generated. The AI-generated
// portions are made available under CC0-1.0 and not subject to the
// project's license. The human contributor has reviewed and verified
// that the content is correct.
// SPDX-License-Identifier: Apache-2.0 AND CC0-1.0
// Assisted-by: Anthropic Claude Opus 5.5 (claude-opus-5-5)

// The first event-update notification to a newly registered remote consumer, sent on the message passing engine's
// callback thread (the case of a provider that sends from inside a receive handler, e.g. a gateway forwarding
// samples). It must not be lost: the connect to the consumer shall not depend on the thread that sends the update.
//
// The provider is a real MessagePassingServiceInstance on the Unix domain engine. The consumer is a forked child
// process (its own pid, so its own message passing name) that registers for the event like a proxy does and reports
// each notification it receives through a pipe.

#include "score/mw/com/impl/bindings/lola/messaging/message_passing_service_instance.h"

#include "score/concurrency/executor_mock.h"
#include "score/message_passing/i_server_connection.h"
#include "score/message_passing/i_shared_resource_engine.h"
#include "score/message_passing/unix_domain/unix_domain_client_factory.h"
#include "score/message_passing/unix_domain/unix_domain_engine.h"
#include "score/message_passing/unix_domain/unix_domain_server_factory.h"

#include <gtest/gtest.h>

#include <poll.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <future>
#include <memory>
#include <thread>

namespace score::mw::com::impl::lola
{
namespace
{

using namespace score::message_passing;

constexpr std::chrono::seconds kTimeout{3};         // only guards against a hang
constexpr std::uint8_t kRegisterEventNotifier{1U};  // MessagePassingServiceInstance::MessageType
constexpr std::uint8_t kNotifyEvent{3U};
constexpr char kChildReady{'R'};
constexpr char kChildNotified{'N'};
constexpr char kChildQuit{'Q'};

bool ReadByte(const int fd, char& out, const std::chrono::milliseconds timeout)
{
    pollfd poll_fd{fd, POLLIN, 0};
    if (::poll(&poll_fd, 1, static_cast<int>(timeout.count())) != 1)
    {
        return false;
    }
    return ::read(fd, &out, 1) == 1;
}

void WriteByte(const int fd, const char value)
{
    // A failed write makes the other side time out, which the test reports.
    if (::write(fd, &value, 1) != 1)
    {
        return;
    }
}

// The consumer process: a message passing server under its LoLa name, then a registration message to the provider,
// as a proxy event sends it. Exits with _exit, never returns into the test framework.
[[noreturn]] void RunConsumerChild(const ClientQualityType quality,
                                   const pid_t provider_pid,
                                   const ElementFqId event_id,
                                   const int to_parent,
                                   const int from_parent)
{
    UnixDomainServerFactory server_factory{};
    UnixDomainClientFactory client_factory{server_factory.GetEngine()};

    auto server = server_factory.Create(
        ServiceProtocolConfig{MessagePassingClientCache::CreateMessagePassingName(quality, ::getpid()), 32U, 32U, 0U},
        IServerFactory::ServerConfig{1U, 0U, 0U});
    const auto listening = server->StartListening(
        [](IServerConnection&) -> score::cpp::expected<UserData, score::os::Error> {
            return UserData{static_cast<void*>(nullptr)};
        },
        [](IServerConnection&) noexcept {},
        [to_parent](IServerConnection&,
                    score::cpp::span<const std::uint8_t> message) -> score::cpp::expected_blank<score::os::Error> {
            if ((!message.empty()) && (message[0] == kNotifyEvent))
            {
                WriteByte(to_parent, kChildNotified);
            }
            return {};
        });
    if (!listening.has_value())
    {
        ::_exit(2);
    }

    auto client = client_factory.Create(
        ServiceProtocolConfig{MessagePassingClientCache::CreateMessagePassingName(quality, provider_pid), 32U, 32U, 0U},
        IClientFactory::ClientConfig{0U, 0U, false, false, true});
    client->Start(IClientConnection::StateCallback{}, IClientConnection::NotifyCallback{});
    const auto deadline = std::chrono::steady_clock::now() + kTimeout;
    while ((client->GetState() != IClientConnection::State::kReady) && (std::chrono::steady_clock::now() < deadline))
    {
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    std::array<std::uint8_t, sizeof(ElementFqId) + 1U> registration{};
    registration[0] = kRegisterEventNotifier;
    std::memcpy(&registration[1], &event_id, sizeof(ElementFqId));
    if (!client->Send(registration).has_value())
    {
        ::_exit(3);
    }
    WriteByte(to_parent, kChildReady);

    char command{};
    static_cast<void>(ReadByte(from_parent, command, std::chrono::milliseconds{10 * 1000}));
    client->Stop();
    server->StopListening();
    ::_exit(0);
}

class MessagePassingServiceInstanceFirstNotifyTest : public ::testing::TestWithParam<ClientQualityType>
{
  protected:
    void SetUp() override
    {
        ASSERT_EQ(::pipe(to_parent_.data()), 0);
        ASSERT_EQ(::pipe(from_parent_.data()), 0);
    }

    void TearDown() override
    {
        if (child_pid_ > 0)
        {
            WriteByte(from_parent_[1], kChildQuit);
            int status{};
            static_cast<void>(::waitpid(child_pid_, &status, 0));
        }
        for (const int fd : {to_parent_[0], to_parent_[1], from_parent_[0], from_parent_[1]})
        {
            static_cast<void>(::close(fd));
        }
    }

    std::array<int, 2> to_parent_{-1, -1};
    std::array<int, 2> from_parent_{-1, -1};
    pid_t child_pid_{-1};
    const ElementFqId event_id_{0x1234U, 0x5U, 0x6U, ServiceElementType::EVENT};
};

INSTANTIATE_TEST_SUITE_P(ClientQualityType,
                         MessagePassingServiceInstanceFirstNotifyTest,
                         ::testing::Values(ClientQualityType::kASIL_QM,
                                           ClientQualityType::kASIL_B,
                                           ClientQualityType::kASIL_QMfromB));

TEST_P(MessagePassingServiceInstanceFirstNotifyTest, FirstNotificationFromCallbackThreadIsDelivered)
{
    RecordProperty("Description",
                   "Checks that the first event update to a newly registered consumer is delivered if it is sent on "
                   "the message passing callback thread.");
    RecordProperty("TestType", "Unit Test");

    // Given a consumer process (forked before this process starts any thread)
    const pid_t provider_pid = ::getpid();
    child_pid_ = ::fork();
    ASSERT_GE(child_pid_, 0);
    if (child_pid_ == 0)
    {
        RunConsumerChild(GetParam(), provider_pid, event_id_, to_parent_[1], from_parent_[0]);
    }

    // and a provider: one engine for the whole process, as in MessagePassingService
    UnixDomainClientFactory client_factory{};
    UnixDomainServerFactory server_factory{client_factory.GetEngine()};
    ::testing::NiceMock<concurrency::testing::ExecutorMock> executor{};
    MessagePassingServiceInstance provider{GetParam(), AsilSpecificCfg{}, server_factory, client_factory, executor};

    std::promise<void> registered{};
    std::atomic<bool> registered_once{false};
    provider.RegisterEventNotificationExistenceChangedCallback(
        event_id_, [&registered, &registered_once](const bool has_handlers) noexcept {
            if (has_handlers && !registered_once.exchange(true))
            {
                registered.set_value();
            }
        });

    // When the consumer has registered for the event
    char from_child{};
    ASSERT_TRUE(ReadByte(to_parent_[0], from_child, kTimeout) && (from_child == kChildReady));
    ASSERT_EQ(registered.get_future().wait_for(kTimeout), std::future_status::ready);

    // and the provider sends the first event update on the engine's callback thread
    struct NotifyContext
    {
        std::shared_ptr<ISharedResourceEngine> engine;
        MessagePassingServiceInstance& provider;
        ElementFqId event_id;
        std::promise<void> notified{};
        std::atomic<bool> on_callback_thread{false};
    };
    NotifyContext context{client_factory.GetEngine(), provider, event_id_};
    ISharedResourceEngine::CommandQueueEntry notify_command{};
    auto notified = context.notified.get_future();
    context.engine->EnqueueCommand(
        notify_command,
        ISharedResourceEngine::TimePoint{},
        [ctx = &context](auto) noexcept {
            ctx->on_callback_thread = ctx->engine->IsOnCallbackThread();
            ctx->provider.NotifyEvent(ctx->event_id);
            ctx->notified.set_value();
        },
        &notify_command);
    ASSERT_EQ(notified.wait_for(kTimeout), std::future_status::ready);
    EXPECT_TRUE(context.on_callback_thread);

    // Then the consumer receives the notification
    EXPECT_TRUE(ReadByte(to_parent_[0], from_child, kTimeout) && (from_child == kChildNotified))
        << "the first notification did not reach the consumer";

    provider.UnregisterEventNotificationExistenceChangedCallback(event_id_);
    WriteByte(from_parent_[1], kChildQuit);
    int status{};
    ASSERT_EQ(::waitpid(child_pid_, &status, 0), child_pid_);
    child_pid_ = -1;
    EXPECT_TRUE(WIFEXITED(status) && (WEXITSTATUS(status) == 0)) << "wait status " << std::hex << status;
}

}  // namespace
}  // namespace score::mw::com::impl::lola
