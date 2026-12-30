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

#include "score/mw/com/impl/bindings/lola/messaging/message_passing_client_cache.h"

#include "score/message_passing/unix_domain/unix_domain_client_factory.h"
#include "score/message_passing/unix_domain/unix_domain_engine.h"
#include "score/message_passing/unix_domain/unix_domain_server_factory.h"

#include <gtest/gtest.h>

#include <unistd.h>

#include <chrono>
#include <future>
#include <memory>
#include <thread>

namespace score::mw::com::impl::lola
{
namespace
{

using namespace score::message_passing;

constexpr std::chrono::seconds kTimeout{5};  // only guards against a hang

TEST(MessagePassingClientCacheSyncConnectTest, LookupOnCallbackThreadBeforeServerStartsIsConnectedLater)
{
    RecordProperty("Description",
                   "Checks on the real Unix domain engine that a connection, which is looked up on the callback thread "
                   "while the server is missing, becomes ready after the server has started, without another lookup.");
    RecordProperty("TestType", "Unit Test");

    // Given a cache and a node without a server
    UnixDomainServerFactory server_factory{};
    UnixDomainClientFactory client_factory{};
    const auto engine = client_factory.GetEngine();
    const auto node_id = static_cast<pid_t>(0x40000000 + (::getpid() & 0xFFFF));
    auto server = server_factory.Create(
        ServiceProtocolConfig{
            MessagePassingClientCache::CreateMessagePassingName(ClientQualityType::kASIL_QM, node_id), 32U, 32U, 0U},
        IServerFactory::ServerConfig{1U, 0U, 0U});
    MessagePassingClientCache cache{ClientQualityType::kASIL_QM, client_factory};

    // When a client for that node is looked up on the callback thread
    struct Context
    {
        MessagePassingClientCache& cache;
        pid_t node_id;
        std::promise<std::shared_ptr<IClientConnection>> client{};
    };
    Context context{cache, node_id};
    auto looked_up = context.client.get_future();
    ISharedResourceEngine::CommandQueueEntry command{};
    engine->EnqueueCommand(
        command,
        ISharedResourceEngine::TimePoint{},
        [ctx = &context](auto) noexcept {
            ctx->client.set_value(ctx->cache.GetMessagePassingClient(ctx->node_id));
        },
        &command);
    ASSERT_EQ(looked_up.wait_for(kTimeout), std::future_status::ready);
    const auto client = looked_up.get();
    EXPECT_EQ(client->GetState(), IClientConnection::State::kStarting);

    // and the server starts afterwards
    ASSERT_TRUE(server
                    ->StartListening(
                        [](IServerConnection&) -> score::cpp::expected<UserData, score::os::Error> {
                            return UserData{static_cast<void*>(nullptr)};
                        },
                        [](IServerConnection&) noexcept {})
                    .has_value());

    // Then the client connects
    const auto deadline = std::chrono::steady_clock::now() + kTimeout;
    while ((client->GetState() != IClientConnection::State::kReady) && (std::chrono::steady_clock::now() < deadline))
    {
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    EXPECT_EQ(client->GetState(), IClientConnection::State::kReady);
}

}  // namespace
}  // namespace score::mw::com::impl::lola
