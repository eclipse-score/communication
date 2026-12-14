/********************************************************************************
 * Copyright (c) 2025 Contributors to the Eclipse Foundation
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
#include <gtest/gtest.h>

#include "score/message_passing/i_server_connection.h"
#include "score/message_passing/i_shared_resource_engine.h"
#include "score/message_passing/unix_domain/unix_domain_client_factory.h"
#include "score/message_passing/unix_domain/unix_domain_engine.h"
#include "score/message_passing/unix_domain/unix_domain_server.h"
#include "score/message_passing/unix_domain/unix_domain_server_factory.h"
#include "score/message_passing/unix_domain/unix_domain_socket_address.h"

#include <array>
#include <chrono>
#include <future>
#include <memory>
#include <string>
#include <type_traits>

namespace score::message_passing
{
namespace
{

using namespace ::testing;

using GetOsResourcesPointer = decltype(&UnixDomainEngine::GetOsResources);
using GetLoggerInterfacePointer = decltype(&ISharedResourceEngine::GetLogger);
using GetLoggerPointer = const LoggingCallback& (UnixDomainEngine::*)() & noexcept;
using GetClientIdentityInterfacePointer = decltype(&IServerConnection::GetClientIdentity);
using GetClientIdentityPointer =
    const ClientIdentity& (detail::UnixDomainServer::ServerConnection::*)() const& noexcept;
using SocketAddressDataPointer = const sockaddr* (detail::UnixDomainSocketAddress::*)() const& noexcept;

static_assert(std::is_invocable_v<GetOsResourcesPointer, UnixDomainEngine&>);
static_assert(!std::is_invocable_v<GetOsResourcesPointer, UnixDomainEngine&&>);
static_assert(std::is_invocable_v<GetLoggerInterfacePointer, ISharedResourceEngine&>);
static_assert(!std::is_invocable_v<GetLoggerInterfacePointer, ISharedResourceEngine&&>);
static_assert(std::is_invocable_v<GetLoggerPointer, UnixDomainEngine&>);
static_assert(!std::is_invocable_v<GetLoggerPointer, UnixDomainEngine&&>);
static_assert(std::is_invocable_v<GetClientIdentityInterfacePointer, const IServerConnection&>);
static_assert(!std::is_invocable_v<GetClientIdentityInterfacePointer, const IServerConnection&&>);
static_assert(std::is_invocable_v<GetClientIdentityPointer, const detail::UnixDomainServer::ServerConnection&>);
static_assert(!std::is_invocable_v<GetClientIdentityPointer, const detail::UnixDomainServer::ServerConnection&&>);
static_assert(std::is_invocable_v<SocketAddressDataPointer, const detail::UnixDomainSocketAddress&>);
static_assert(!std::is_invocable_v<SocketAddressDataPointer, const detail::UnixDomainSocketAddress&&>);

TEST(UnixDomainServerTest, NonRunningServers)
{
    UnixDomainServerFactory factory{};
    {
        IServerFactory::ServerConfig server_config{};
        ServiceProtocolConfig protocol_config{};
        auto server = factory.Create(protocol_config, server_config);
        EXPECT_TRUE(server);
    }
    {
        IServerFactory::ServerConfig server_config{};
        ServiceProtocolConfig protocol_config{};
        auto server = factory.Create(protocol_config, server_config);
        EXPECT_TRUE(server);
        server->StopListening();
    }
}

TEST(UnixDomainServerTest, RunningServerWithEngineConfig)
{
    EngineConfig config{};
    config.max_message_size = 6000U;
    auto engine = score::cpp::pmr::make_shared<UnixDomainEngine>(config.memory_resource, std::move(config));
    UnixDomainServerFactory factory{engine};
    std::string identifier{"engine_config_" + std::to_string(::getpid())};
    ServiceProtocolConfig protocol_config{identifier, 6000U, 0U, 0U};
    auto server = factory.Create(protocol_config, {});
    ASSERT_TRUE(server);
    const auto connect_callback = [](IServerConnection&) {
        return score::cpp::make_unexpected(score::os::Error::createUnspecifiedError());
    };
    EXPECT_TRUE(server->StartListening(connect_callback).has_value());
    server->StopListening();
}

TEST(UnixDomainServerTest, RunningServersWithNoConnections)
{
    UnixDomainServerFactory factory{};
    IServerFactory::ServerConfig server_config{};
    std::string test_prefix{"test_prefix_"};
    test_prefix += std::to_string(::getpid()) + "_";
    std::string id1{test_prefix + "1"};
    std::string id2{test_prefix + "2"};

    ServiceProtocolConfig protocol_config1{id1, 0, 0, 0};
    ServiceProtocolConfig protocol_config2{id2, 0, 0, 0};
    auto server1 = factory.Create(protocol_config1, server_config);
    auto server2 = factory.Create(protocol_config2, server_config);
    EXPECT_TRUE(server1);
    EXPECT_TRUE(server2);
    auto connect_callback = [](IServerConnection&) {
        return score::cpp::make_unexpected(score::os::Error::createUnspecifiedError());
    };
    EXPECT_TRUE(server1->StartListening(connect_callback).has_value());
    EXPECT_TRUE(server2->StartListening(connect_callback).has_value());
    server2->StopListening();
}

/// A server listening with its connect callback only: the other callbacks are the defaults of
/// IServer::StartListening (empty), and the accepted connection has plain UserData, so the server's own callbacks
/// would serve it. A client is connected to it.
class UnixDomainServerDefaultCallbacksTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        server_ = server_factory_.Create(protocol_config_, IServerFactory::ServerConfig{});
        ASSERT_TRUE(
            server_
                ->StartListening([this](IServerConnection&) -> score::cpp::expected<UserData, score::os::Error> {
                    connected_.set_value();
                    return UserData{std::uintptr_t{0U}};
                })
                .has_value());
        // one async reply slot for SendWithCallback
        client_ = client_factory_.Create(protocol_config_, IClientFactory::ClientConfig{1U, 1U, false, false, false});
        client_->Start(
            [this](IClientConnection::State state) noexcept {
                if (state == IClientConnection::State::kReady)
                {
                    ready_.set_value();
                }
                else if (state == IClientConnection::State::kStopped)
                {
                    stopped_.set_value();
                }
            },
            IClientConnection::NotifyCallback{});
        ASSERT_EQ(connected_.get_future().wait_for(kTimeout), std::future_status::ready);
        ASSERT_EQ(ready_.get_future().wait_for(kTimeout), std::future_status::ready);
    }

    void TearDown() override
    {
        if (client_ != nullptr)
        {
            client_->Stop();
            client_.reset();
        }
        server_->StopListening();
    }

    static constexpr std::chrono::seconds kTimeout{5};
    const std::string identifier_{"test_default_callbacks_" + std::to_string(::getpid())};
    const ServiceProtocolConfig protocol_config_{identifier_, 8U, 8U, 8U};
    UnixDomainServerFactory server_factory_{};
    UnixDomainClientFactory client_factory_{server_factory_.GetEngine()};
    score::cpp::pmr::unique_ptr<IServer> server_{};
    score::cpp::pmr::unique_ptr<IClientConnection> client_{};
    // members, not SetUp locals: the server and the client keep these callbacks after SetUp returns
    std::promise<void> connected_{};
    std::promise<void> ready_{};
    std::promise<void> stopped_{};
    const std::array<std::uint8_t, 3U> message_{1U, 2U, 3U};
};

TEST_F(UnixDomainServerDefaultCallbacksTest, DisconnectWithoutDisconnectCallback)
{
    ::testing::Test::RecordProperty("given",
                                    "a server listening with only a ConnectCallback (the other callbacks are the "
                                    "defaults of StartListening), one connected client with plain UserData");
    ::testing::Test::RecordProperty("when", "the client stops");
    ::testing::Test::RecordProperty("then", "the server releases the connection without calling the empty callback");
    client_->Stop();
    ASSERT_EQ(stopped_.get_future().wait_for(kTimeout), std::future_status::ready);
    client_.reset();
}

TEST_F(UnixDomainServerDefaultCallbacksTest, SendWithoutSentCallback)
{
    ::testing::Test::RecordProperty("given",
                                    "a server listening with only a ConnectCallback, one connected client with plain "
                                    "UserData");
    ::testing::Test::RecordProperty("when", "the client sends a one-way message");
    ::testing::Test::RecordProperty("then",
                                    "the server refuses the message as a failed callback, without calling the empty "
                                    "callback, and closes the connection");
    ASSERT_TRUE(client_->Send(message_).has_value());
    EXPECT_EQ(stopped_.get_future().wait_for(kTimeout), std::future_status::ready);
}

TEST_F(UnixDomainServerDefaultCallbacksTest, RequestWithoutSentWithReplyCallback)
{
    ::testing::Test::RecordProperty("given",
                                    "a server listening with only a ConnectCallback, one connected client with plain "
                                    "UserData");
    ::testing::Test::RecordProperty("when", "the client sends a request");
    ::testing::Test::RecordProperty("then",
                                    "the server refuses the request as a failed callback, without calling the empty "
                                    "callback, and closes the connection: the client gets an error instead of a reply");
    // shared, so that a reply after a failed assertion (at TearDown) does not use a destroyed promise
    const auto replied = std::make_shared<std::promise<bool>>();
    auto reply_future = replied->get_future();
    ASSERT_TRUE(
        client_
            ->SendWithCallback(
                message_,
                [replied](score::cpp::expected<score::cpp::span<const std::uint8_t>, score::os::Error> reply) noexcept {
                    replied->set_value(reply.has_value());
                })
            .has_value());
    ASSERT_EQ(reply_future.wait_for(kTimeout), std::future_status::ready);
    EXPECT_FALSE(reply_future.get());
    EXPECT_EQ(stopped_.get_future().wait_for(kTimeout), std::future_status::ready);
}

#ifndef __QNX__  // for some reason, QNX allows both instances to listen
TEST(UnixDomainServerTest, RunningServersWithSameId)
{
    UnixDomainServerFactory factory{};
    IServerFactory::ServerConfig server_config{};
    std::string test_prefix{"test_prefix_"};
    test_prefix += std::to_string(::getpid()) + "_";
    std::string id1{test_prefix + "1"};

    ServiceProtocolConfig protocol_config1{id1, 0, 0, 0};
    ServiceProtocolConfig protocol_config2{id1, 0, 0, 0};
    auto server1 = factory.Create(protocol_config1, server_config);
    auto server2 = factory.Create(protocol_config2, server_config);
    EXPECT_TRUE(server1);
    EXPECT_TRUE(server2);
    auto connect_callback = [](IServerConnection&) {
        return score::cpp::make_unexpected(score::os::Error::createUnspecifiedError());
    };
    EXPECT_TRUE(server1->StartListening(connect_callback).has_value());
    EXPECT_FALSE(server2->StartListening(connect_callback).has_value());
}
#endif

}  // namespace
}  // namespace score::message_passing
