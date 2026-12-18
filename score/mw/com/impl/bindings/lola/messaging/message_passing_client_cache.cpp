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
#include "score/mw/com/impl/bindings/lola/messaging/message_passing_client_cache.h"

#include "score/message_passing/i_client_connection.h"
#include "score/message_passing/i_client_factory.h"
#include "score/message_passing/service_protocol_config.h"

#include "score/mw/log/logging.h"

#include <score/assert.hpp>

#include <algorithm>
#include <chrono>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace score::mw::com::impl::lola
{

namespace
{
// TODO: avoid duplication with message_passing_service_instance.cpp
constexpr auto mq_name_prefix_mpcc("LoLa_2_");
constexpr auto mq_name_qm_postfix_mpcc("_QM");
constexpr auto mq_name_asil_b_postfix_mpcc("_ASIL_B");

constexpr std::uint32_t kStateTryAttempts{10U};
constexpr std::chrono::milliseconds kStateRetryDelay{50};

constexpr std::chrono::microseconds kConnectRetryDelayMin{50};
constexpr std::chrono::microseconds kConnectRetryDelayMax{
    std::chrono::duration_cast<std::chrono::microseconds>(kStateRetryDelay)};
constexpr std::chrono::milliseconds kConnectTimeout{kStateTryAttempts * kStateRetryDelay};

}  // namespace

MessagePassingClientCache::MessagePassingClientCache(const ClientQualityType asil_level,
                                                     score::message_passing::IClientFactory& client_factory) noexcept
    : asil_level_{asil_level}, client_factory_{client_factory}, clients_{}, mutex_{}
{
}

std::shared_ptr<score::message_passing::IClientConnection>
MessagePassingClientCache::UnlockedGetCachedMessagePassingClient(const pid_t target_node_id) noexcept
{
    auto search = clients_.find(target_node_id);
    if (search != clients_.end())
    {
        return search->second;
    }

    return nullptr;
}

std::shared_ptr<score::message_passing::IClientConnection> MessagePassingClientCache::GetCachedMessagePassingClient(
    const pid_t target_node_id) noexcept
{
    std::lock_guard<std::mutex> lck(mutex_);
    return UnlockedGetCachedMessagePassingClient(target_node_id);
}

std::shared_ptr<score::message_passing::IClientConnection> MessagePassingClientCache::GetMessagePassingClient(
    const pid_t target_node_id) noexcept
{
    // Declared before the lock, so that an evicted client is destroyed after mutex_ is released: no destructor runs
    // under mutex_, as a destructor may wait for the message passing callback thread, which may be waiting for mutex_.
    std::shared_ptr<score::message_passing::IClientConnection> cached_client{};
    std::lock_guard<std::mutex> lck(mutex_);

    cached_client = UnlockedGetCachedMessagePassingClient(target_node_id);
    if (cached_client != nullptr)
    {
        auto state = cached_client->GetState();
        // A client stays in the map until it has stopped, as in RemoveMessagePassingClient(): destroying it waits for
        // kStopped, which the message passing client thread completes. That thread may be this thread, or wait for
        // another process whose server thread waits for this one. A kStarting client, not ready when it was cached, is
        // stopped here. If the stop completes at once, it is replaced below; otherwise this lookup returns it, sends on
        // it fail, and a later lookup replaces it.
        if (state == score::message_passing::IClientConnection::State::kStarting)
        {
            score::mw::log::LogWarn("lola")
                << "MessagePassingClientCache: Stopping non-ready client for node " << target_node_id;
            cached_client->Stop();
            state = cached_client->GetState();
        }
        if (state != score::message_passing::IClientConnection::State::kStopped)
        {
            return cached_client;
        }
        // Evict a stopped client: the connection was lost (e.g. peer was SIGKILL'd) or a non-ready client was stopped.
        // Note: We are not trying to Reconnect() a ClientConnection, which is in kStopped as the target_node_id is
        // ethereal. I.e. it might be re-used by a different client, so this is actually not the same connection
        // anymore.
        score::mw::log::LogWarn("lola") << "MessagePassingClientCache: Evicting non-ready client for node "
                                        << target_node_id
                                        << " (state=" << static_cast<std::uint32_t>(score::cpp::to_underlying(state))
                                        << ", reason="
                                        << static_cast<std::uint32_t>(
                                               score::cpp::to_underlying(cached_client->GetStopReason()))
                                        << ")";
        score::cpp::ignore = clients_.erase(target_node_id);
        // Fall through to create a new client below
    }

    // create the OS specific sender
    auto new_sender = CreateNewClient(target_node_id);

    auto elem = clients_.emplace(target_node_id, new_sender);
    SCORE_LANGUAGE_FUTURECPP_ASSERT_PRD_MESSAGE(
        elem.second, "MessagePassingClientCache::GetMessagePassingClient(): Failed to emplace Client!");

    return elem.first->second;
}

std::shared_ptr<score::message_passing::IClientConnection> MessagePassingClientCache::CreateNewClient(
    const pid_t target_node_id) noexcept
{
    const std::string service_identifier = CreateMessagePassingName(asil_level_, target_node_id);

    const bool fully_async = asil_level_ == ClientQualityType::kASIL_QMfromB;
    const score::message_passing::ServiceProtocolConfig protocol_config{
        service_identifier, kMaxSendSize, kMaxReplySize, 0U};
    // If possible, connect on this thread: the callback thread may be this thread, or it may be waiting for mutex_.
    // No Stop() can race this connect: the client is stopped only under mutex_, which is held here until it is cached.
    const bool sync_connect = client_factory_.SupportsSyncConnectInCallback();
    const score::message_passing::IClientFactory::ClientConfig client_config{0U, 20U, false, fully_async, sync_connect};

    auto new_sender_unique_p = client_factory_.Create(protocol_config, client_config);

    auto deleter = new_sender_unique_p.get_deleter();
    // TODO: PMR
    // Suppress "AUTOSAR C++14 A18-5-8" rule finding. This rule states: "Objects that do not outlive a function shall
    // have automatic storage duration".
    // The object will be emplaced into the senders map, so we need to allocate it in the heap.
    // coverity[autosar_cpp14_a18_5_8_violation]
    std::shared_ptr<score::message_passing::IClientConnection> new_sender{new_sender_unique_p.release(), deleter};

    new_sender->Start(score::message_passing::IClientConnection::StateCallback{},
                      score::message_passing::IClientConnection::NotifyCallback{});
    auto retry_delay = kConnectRetryDelayMin;
    // After a connect on this thread there is nothing to wait for: it has either succeeded, or it is tried again later
    // on the callback thread. So this thread never waits for both the connect and kConnectTimeout.
    const auto deadline =
        std::chrono::steady_clock::now() + (sync_connect ? std::chrono::milliseconds{0} : kConnectTimeout);
    for (;;)
    {
        const auto state = new_sender->GetState();
        if (state == score::message_passing::IClientConnection::State::kReady)
        {
            return new_sender;
        }
        if (state != score::message_passing::IClientConnection::State::kStarting)
        {
            score::mw::log::LogError("lola")
                << "MessagePassingClientCache: Connection for " << service_identifier
                << " has failed to create, the reason is "
                << static_cast<std::uint32_t>(score::cpp::to_underlying(new_sender->GetStopReason()));
            return new_sender;
        }
        if (std::chrono::steady_clock::now() >= deadline)
        {
            break;
        }
        std::this_thread::sleep_for(retry_delay);
        retry_delay = std::min(retry_delay * 2, kConnectRetryDelayMax);
    }

    score::mw::log::LogError("lola") << "MessagePassingClientCache: Connection for " << service_identifier
                                     << " is not ready yet, might be not working";
    return new_sender;
}

void MessagePassingClientCache::RemoveMessagePassingClient(const pid_t target_node_id) noexcept
{
    // Declared before the lock, so that removed clients are destroyed after mutex_ is released, as in
    // GetMessagePassingClient().
    std::vector<std::shared_ptr<score::message_passing::IClientConnection>> removed_clients{};
    std::lock_guard<std::mutex> lck(mutex_);

    // A client left in kStopping by an earlier call stops later, on the message passing client thread. Nothing else
    // looks up its node id again, so remove every other client that has stopped since.
    for (auto it = clients_.begin(); it != clients_.end();)
    {
        if ((it->first != target_node_id) &&
            (it->second->GetState() == score::message_passing::IClientConnection::State::kStopped))
        {
            removed_clients.push_back(std::move(it->second));
            it = clients_.erase(it);
        }
        else
        {
            ++it;
        }
    }

    auto search = clients_.find(target_node_id);
    if (search == clients_.end())
    {
        return;
    }

    if (search->second->GetState() != score::message_passing::IClientConnection::State::kStopped)
    {
        search->second->Stop();
        // The connection might need some time to reach kStopped. If it is not there yet, we leave it in the map.
        // A later RemoveMessagePassingClient() call, or the next GetMessagePassingClient() call for this node id,
        // removes it once it has stopped.
        if (search->second->GetState() != score::message_passing::IClientConnection::State::kStopped)
        {
            return;
        }
    }
    removed_clients.push_back(std::move(search->second));
    score::cpp::ignore = clients_.erase(search);
}

std::string MessagePassingClientCache::CreateMessagePassingName(const ClientQualityType asil_level,
                                                                const pid_t node_id) noexcept
{
    std::stringstream identifier;
    identifier << mq_name_prefix_mpcc << node_id;
    if (asil_level != ClientQualityType::kASIL_B)
    {
        identifier << mq_name_qm_postfix_mpcc;
    }
    else
    {
        identifier << mq_name_asil_b_postfix_mpcc;
    }
    return identifier.str();
}

}  // namespace score::mw::com::impl::lola
