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

// The client cache is used on the message passing engine's callback thread (e.g. NotifyEventRemote, when an event
// update is sent from inside a receive handler). If it evicts a connection there that is still stopping, it must not
// destroy it on that thread: ~ClientConnection waits for kStopped, and the stop completes on the same engine thread.

#include "score/mw/com/impl/bindings/lola/messaging/message_passing_client_cache.h"

#include "score/message_passing/i_server_connection.h"
#include "score/message_passing/i_shared_resource_engine.h"
#include "score/message_passing/unix_domain/unix_domain_client_factory.h"
#include "score/message_passing/unix_domain/unix_domain_engine.h"
#include "score/message_passing/unix_domain/unix_domain_server_factory.h"

#include <score/utility.hpp>

#include <gtest/gtest.h>

#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <future>
#include <memory>
#include <thread>

namespace score::mw::com::impl::lola
{
namespace
{

using namespace score::message_passing;

constexpr std::chrono::seconds kTimeout{3};

class MessagePassingClientCacheCallbackEvictionTest : public ::testing::Test
{
  protected:
    // Makes the cached connection to the consumer stop (but not yet stopped) while the engine thread is inside a
    // callback, then looks it up in that callback. Fails if the lookup never returns.
    void LookUpStoppingClientOnCallbackThread()
    {
        // Given a consumer server and a cache whose connection to it is ready, all on one engine (one process)
        consumer_ = server_factory_.Create(ServiceProtocolConfig{MessagePassingClientCache::CreateMessagePassingName(
                                                                     ClientQualityType::kASIL_QM, consumer_node_id_),
                                                                 32U,
                                                                 32U,
                                                                 0U},
                                           IServerFactory::ServerConfig{1U, 0U, 0U});
        EXPECT_TRUE(consumer_
                        ->StartListening(
                            [](IServerConnection&) -> score::cpp::expected<UserData, score::os::Error> {
                                return UserData{static_cast<void*>(nullptr)};
                            },
                            [](IServerConnection&) noexcept {})
                        .has_value());
        EXPECT_EQ(cache_.GetMessagePassingClient(consumer_node_id_)->GetState(), IClientConnection::State::kReady);

        // and the engine thread is inside a callback
        struct Context
        {
            MessagePassingClientCache& cache;
            pid_t node_id;
            std::promise<void> entered{};
            std::promise<void> proceed{};
            std::promise<void> done{};
        };
        Context context{cache_, consumer_node_id_};
        auto entered = context.entered.get_future();
        auto done = context.done.get_future();
        ISharedResourceEngine::CommandQueueEntry command{};
        engine_->EnqueueCommand(
            command,
            ISharedResourceEngine::TimePoint{},
            [ctx = &context](auto) noexcept {
                ctx->entered.set_value();
                ctx->proceed.get_future().wait();
                // When the stopping connection is looked up on the callback thread, as NotifyEventRemote does when an
                // update is sent from a receive handler
                score::cpp::ignore = ctx->cache.GetMessagePassingClient(ctx->node_id);
                ctx->done.set_value();
            },
            &command);
        EXPECT_EQ(entered.wait_for(kTimeout), std::future_status::ready);

        // and the connection is stopping: Stop() from this (non-callback) thread queues the stop to the busy engine
        cache_.GetCachedMessagePassingClient(consumer_node_id_)->Stop();
        EXPECT_EQ(cache_.GetCachedMessagePassingClient(consumer_node_id_)->GetState(),
                  IClientConnection::State::kStopping);
        context.proceed.set_value();

        // Then the callback returns instead of waiting for a stop that only this thread can complete
        if (done.wait_for(kTimeout) != std::future_status::ready)
        {
            ADD_FAILURE() << "the engine callback thread is blocked destroying a stopping connection";
            // The engine thread can never finish; leave without running destructors that would wait for it.
            std::_Exit(EXIT_FAILURE);
        }
    }

    UnixDomainServerFactory server_factory_{};
    UnixDomainClientFactory client_factory_{server_factory_.GetEngine()};
    std::shared_ptr<UnixDomainEngine> engine_{client_factory_.GetEngine()};
    pid_t consumer_node_id_{static_cast<pid_t>(0x40000000 + (::getpid() & 0xFFFF))};
    score::cpp::pmr::unique_ptr<IServer> consumer_{};
    // Declared last: its connections are destroyed before the consumer server and the engine.
    MessagePassingClientCache cache_{ClientQualityType::kASIL_QM, client_factory_};
};

TEST_F(MessagePassingClientCacheCallbackEvictionTest, GetMessagePassingClientOnCallbackThreadDoesNotBlockOnEviction)
{
    RecordProperty("Description",
                   "Checks on the real Unix domain engine that GetMessagePassingClient() on the message passing "
                   "callback thread returns for a cached connection that is stopping, instead of destroying it and "
                   "waiting for a stop that only that thread can complete.");
    RecordProperty("TestType", "Unit Test");

    LookUpStoppingClientOnCallbackThread();
}

}  // namespace
}  // namespace score::mw::com::impl::lola
