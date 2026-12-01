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
#ifndef SCORE_SOMEIP_SD_DAEMON_SD_ONLY_ROUTER_I_ROUTING_COMMAND_SENDER_H
#define SCORE_SOMEIP_SD_DAEMON_SD_ONLY_ROUTER_I_ROUTING_COMMAND_SENDER_H

#include "score/someip/routing_control_protocol/routing_control_protocol.h"

namespace score::someip::sd_daemon
{

/// Sends routing commands to the routing module. Must be callable from any thread.
class IRoutingCommandSender
{
  public:
    IRoutingCommandSender() noexcept = default;
    virtual ~IRoutingCommandSender() noexcept = default;
    IRoutingCommandSender(const IRoutingCommandSender&) = delete;
    IRoutingCommandSender(IRoutingCommandSender&&) = delete;
    IRoutingCommandSender& operator=(const IRoutingCommandSender&) = delete;
    IRoutingCommandSender& operator=(IRoutingCommandSender&&) = delete;

    /// Returns false if the command was not handed over to the routing module.
    virtual bool Send(const routing_control_protocol::Message& command) noexcept = 0;
};

}  // namespace score::someip::sd_daemon

#endif  // SCORE_SOMEIP_SD_DAEMON_SD_ONLY_ROUTER_I_ROUTING_COMMAND_SENDER_H
