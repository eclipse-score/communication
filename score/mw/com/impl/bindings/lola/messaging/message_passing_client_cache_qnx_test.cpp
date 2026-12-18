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

// The client cache used on the QNX server thread, with the real engine. The server thread runs received messages,
// receive handlers and disconnect callbacks; the client thread runs the connect. So, unlike on Linux, a lookup on the
// server thread can wait for a connect, and it must do so: a connect on the server thread could deadlock.

#include "score/mw/com/impl/bindings/lola/messaging/message_passing_client_cache.h"

#include "score/message_passing/qnx_dispatch/qnx_dispatch_client_factory.h"
#include "score/message_passing/qnx_dispatch/qnx_dispatch_server_factory.h"

#include <gtest/gtest.h>

#include <unistd.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <future>
#include <string>
#include <thread>
#include <utility>

namespace score::mw::com::impl::lola
{
namespace
{

using namespace score::message_passing;

constexpr std::chrono::seconds kTimeout{5};
constexpr pid_t kPeerPid{999999};  // only part of a name, no such process is needed
constexpr IServerFactory::ServerConfig kServerConfig{1U, 0U, 0U};

class MessagePassingClientCacheQnxServerThreadTest : public ::testing::TestWithParam<ClientQualityType>
{
  protected:
    void SetUp() override
    {
        // A server on the engine of the cache. Its message callback runs on_server_thread_.
        trigger_server_ = server_factory_.Create(trigger_config_, kServerConfig);
        ASSERT_TRUE(trigger_server_
                        ->StartListening(
                            [](IServerConnection&) -> score::cpp::expected<UserData, score::os::Error> {
                                return UserData{static_cast<void*>(nullptr)};
                            },
                            [](IServerConnection&) noexcept {},
                            [this](IServerConnection&, score::cpp::span<const std::uint8_t>)
                                -> score::cpp::expected_blank<score::os::Error> {
                                on_server_thread_();
                                return {};
                            })
                        .has_value());
        trigger_ = trigger_factory_.Create(trigger_config_, IClientFactory::ClientConfig{0U, 0U, false, false, true});
        trigger_->Start(IClientConnection::StateCallback{}, IClientConnection::NotifyCallback{});
        const auto deadline = std::chrono::steady_clock::now() + kTimeout;
        while ((trigger_->GetState() != IClientConnection::State::kReady) &&
               (std::chrono::steady_clock::now() < deadline))
        {
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        ASSERT_EQ(trigger_->GetState(), IClientConnection::State::kReady);
    }

    // Starts the peer, on its own engine. Its message callback runs on_peer_message_.
    void StartPeer(std::function<void()> on_message)
    {
        on_peer_message_ = std::move(on_message);
        peer_server_ = peer_factory_.Create(ServiceProtocolConfig{peer_name_, 32U, 32U, 0U}, kServerConfig);
        ASSERT_TRUE(peer_server_
                        ->StartListening(
                            [](IServerConnection&) -> score::cpp::expected<UserData, score::os::Error> {
                                return UserData{static_cast<void*>(nullptr)};
                            },
                            [](IServerConnection&) noexcept {},
                            [this](IServerConnection&, score::cpp::span<const std::uint8_t>)
                                -> score::cpp::expected_blank<score::os::Error> {
                                on_peer_message_();
                                return {};
                            })
                        .has_value());
    }

    // Runs `call` on the server thread of the engine of the cache. The send returns after the message callback has run.
    void RunOnServerThread(std::function<void()> call)
    {
        on_server_thread_ = std::move(call);
        const std::array<std::uint8_t, 1U> message{1U};
        ASSERT_TRUE(trigger_->Send(message).has_value());
    }

    const std::string peer_name_{MessagePassingClientCache::CreateMessagePassingName(GetParam(), kPeerPid)};
    const std::string trigger_name_{"client_cache_qnx_test_" + std::to_string(::getpid())};
    const ServiceProtocolConfig trigger_config_{trigger_name_, 8U, 8U, 0U};
    std::function<void()> on_server_thread_{};
    std::function<void()> on_peer_message_{};

    QnxDispatchServerFactory peer_factory_{};
    score::cpp::pmr::unique_ptr<IServer> peer_server_{};
    QnxDispatchClientFactory client_factory_{};
    QnxDispatchServerFactory server_factory_{client_factory_.GetEngine()};
    score::cpp::pmr::unique_ptr<IServer> trigger_server_{};
    QnxDispatchClientFactory trigger_factory_{};
    score::cpp::pmr::unique_ptr<IClientConnection> trigger_{};
    MessagePassingClientCache cache_{GetParam(), client_factory_};
};

INSTANTIATE_TEST_SUITE_P(ClientQualityType,
                         MessagePassingClientCacheQnxServerThreadTest,
                         ::testing::Values(ClientQualityType::kASIL_QM,
                                           ClientQualityType::kASIL_B,
                                           ClientQualityType::kASIL_QMfromB));

TEST_P(MessagePassingClientCacheQnxServerThreadTest, MessageSentOnServerThreadToNewPeerIsDelivered)
{
    RecordProperty("Description",
                   "Checks that a message sent on the QNX server thread to a peer without a connection is delivered.");
    RecordProperty("TestType", "Unit Test");

    // Given a peer that the cache has no connection to
    std::promise<void> delivered{};
    StartPeer([&delivered]() {
        delivered.set_value();
    });

    // When a message is sent to it on the server thread, as for a subscription made inside a receive handler
    bool sent{false};
    RunOnServerThread([this, &sent]() {
        const std::array<std::uint8_t, 1U> message{1U};
        sent = cache_.GetMessagePassingClient(kPeerPid)->Send(message).has_value();
    });

    // Then it is delivered
    EXPECT_TRUE(sent);
    EXPECT_EQ(delivered.get_future().wait_for(kTimeout), std::future_status::ready);
}

}  // namespace
}  // namespace score::mw::com::impl::lola
