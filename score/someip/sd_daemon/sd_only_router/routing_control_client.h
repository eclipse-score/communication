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
#ifndef SCORE_SOMEIP_SD_DAEMON_SD_ONLY_ROUTER_ROUTING_CONTROL_CLIENT_H
#define SCORE_SOMEIP_SD_DAEMON_SD_ONLY_ROUTER_ROUTING_CONTROL_CLIENT_H

#include "score/someip/sd_daemon/sd_only_router/i_routing_command_sender.h"

#include "score/message_passing/i_client_connection.h"
#include "score/message_passing/i_client_factory.h"

#include <score/memory.hpp>

#include <chrono>
#include <condition_variable>
#include <mutex>

namespace score::someip::sd_daemon
{

/// Client side of the routing control protocol: sends routing commands to the routing module over
/// score::message_passing. There is no resynchronization: if the routing module restarts, the SD daemon has to be
/// restarted as well.
class RoutingControlClient final : public IRoutingCommandSender
{
  public:
    explicit RoutingControlClient(score::message_passing::IClientFactory& client_factory) noexcept;
    ~RoutingControlClient() noexcept override;
    RoutingControlClient(const RoutingControlClient&) = delete;
    RoutingControlClient(RoutingControlClient&&) = delete;
    RoutingControlClient& operator=(const RoutingControlClient&) = delete;
    RoutingControlClient& operator=(RoutingControlClient&&) = delete;

    /// Starts connecting to the routing module and waits at most timeout for the connection. Returns false if the
    /// connection is not ready within timeout; connecting then continues in the background.
    bool Connect(std::chrono::milliseconds timeout) noexcept;

    /// Thread-safe. Drops and logs the command if the routing module is not connected or the command is invalid.
    bool Send(const routing_control_protocol::Message& command) noexcept override;

  private:
    void OnStateChange(score::message_passing::IClientConnection::State state) noexcept;

    score::message_passing::IClientFactory& client_factory_;
    score::cpp::pmr::unique_ptr<score::message_passing::IClientConnection> connection_;

    std::mutex state_mutex_;
    std::condition_variable state_changed_;
    score::message_passing::IClientConnection::State state_{score::message_passing::IClientConnection::State::kStopped};
};

}  // namespace score::someip::sd_daemon

#endif  // SCORE_SOMEIP_SD_DAEMON_SD_ONLY_ROUTER_ROUTING_CONTROL_CLIENT_H
