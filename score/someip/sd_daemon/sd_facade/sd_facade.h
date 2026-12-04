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
#ifndef SCORE_SOMEIP_SD_DAEMON_SD_FACADE_SD_FACADE_H
#define SCORE_SOMEIP_SD_DAEMON_SD_FACADE_SD_FACADE_H

#include "score/someip/sd_control_protocol/sd_control_protocol.h"
#include "score/someip/sd_daemon/sd_only_router/i_message_loop.h"
#include "score/someip/sd_daemon/service_manager/i_service_manager.h"
#include "score/someip/sd_daemon/service_manager/lg_someip_system_headers.h"

#include "message/SDEntry.h"

#include "score/message_passing/i_server.h"
#include "score/message_passing/i_server_connection.h"
#include "score/message_passing/i_server_factory.h"
#include "score/os/errno.h"

#include <score/expected.hpp>
#include <score/memory.hpp>
#include <score/span.hpp>

#include <atomic>
#include <cstdint>
#include <map>
#include <mutex>
#include <set>
#include <utility>
#include <vector>

namespace score::someip::sd_daemon
{

/// Bridges the SD control protocol of local clients (score::message_passing) to the SOME/IP-SD state machine.
///
/// Every client connection gets its own client id, which is used as lg-someip application id in the SOME/IP-SD
/// messages exchanged with the state machine. Client requests and state machine messages are processed on the
/// message loop (multiplexer) thread only, which also owns the client state.
class SdFacade final
{
  public:
    SdFacade(score::message_passing::IServerFactory& server_factory,
             IServiceManager& service_manager,
             IMessageLoop& message_loop) noexcept;
    ~SdFacade() noexcept;
    SdFacade(const SdFacade&) = delete;
    SdFacade& operator=(const SdFacade&) = delete;
    SdFacade(SdFacade&&) = delete;
    SdFacade& operator=(SdFacade&&) = delete;

    /// Starts accepting client connections on the SD control protocol service identifier.
    score::cpp::expected_blank<score::os::Error> Start() noexcept;
    void Stop() noexcept;

  private:
    using ServiceKey = std::pair<std::uint16_t, std::uint16_t>;

    struct Subscription
    {
        std::uint16_t service;
        std::uint16_t instance;
        std::uint16_t eventgroup;
        std::uint8_t major;
        bool sent;
    };

    struct OfferedVersion
    {
        std::uint8_t major;
        std::uint32_t minor;
    };

    struct ClientState
    {
        std::set<ServiceKey> available;
        std::vector<Subscription> subscriptions;
        /// Offered service instances with their version, needed again for the stop offer.
        std::map<ServiceKey, OfferedVersion> offered;
    };

    // message_passing threads
    score::cpp::expected<score::message_passing::UserData, score::os::Error> OnConnect(
        score::message_passing::IServerConnection& connection) noexcept;
    void OnDisconnect(score::message_passing::IServerConnection& connection) noexcept;
    score::cpp::expected_blank<score::os::Error> OnMessage(score::message_passing::IServerConnection& connection,
                                                           score::cpp::span<const std::uint8_t> data) noexcept;
    score::cpp::expected_blank<score::os::Error> OnRequest(score::message_passing::IServerConnection& connection,
                                                           score::cpp::span<const std::uint8_t> data) noexcept;

    // message loop thread
    void HandleClientMessage(std::uint16_t client_id, const sd_control_protocol::Message& message) noexcept;
    void HandleServiceManagerMessage(std::uint16_t client_id, std::vector<std::uint8_t> bytes) noexcept;
    void HandleOffer(std::uint16_t client_id, ClientState& client, lgsomeip::SDEntry& entry) noexcept;
    void HandleClientDisconnect(std::uint16_t client_id) noexcept;
    void SendFindService(std::uint16_t client_id,
                         const sd_control_protocol::Message& message,
                         std::uint32_t ttl) noexcept;
    void SendSubscribe(std::uint16_t client_id, const Subscription& subscription, std::uint32_t ttl) noexcept;
    void SendOfferService(std::uint16_t client_id,
                          const ServiceKey& key,
                          const OfferedVersion& version,
                          std::uint32_t ttl) noexcept;
    void SendSubscribeAck(std::uint16_t client_id,
                          const ServiceKey& key,
                          std::uint16_t eventgroup,
                          std::uint8_t major,
                          std::uint32_t ttl) noexcept;

    // any thread
    void Notify(std::uint16_t client_id, const sd_control_protocol::Message& message) noexcept;

    score::message_passing::IServerFactory& server_factory_;
    IServiceManager& service_manager_;
    IMessageLoop& message_loop_;
    score::cpp::pmr::unique_ptr<score::message_passing::IServer> server_;

    std::atomic<std::uint16_t> next_client_id_;
    std::mutex connections_mutex_;
    std::map<std::uint16_t, score::message_passing::IServerConnection*> connections_;

    // message loop thread
    std::map<std::uint16_t, ClientState> clients_;
};

}  // namespace score::someip::sd_daemon

#endif  // SCORE_SOMEIP_SD_DAEMON_SD_FACADE_SD_FACADE_H
