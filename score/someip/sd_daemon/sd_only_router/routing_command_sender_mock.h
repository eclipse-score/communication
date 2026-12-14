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
#ifndef SCORE_SOMEIP_SD_DAEMON_SD_ONLY_ROUTER_ROUTING_COMMAND_SENDER_MOCK_H
#define SCORE_SOMEIP_SD_DAEMON_SD_ONLY_ROUTER_ROUTING_COMMAND_SENDER_MOCK_H

#include "score/someip/sd_daemon/sd_only_router/i_routing_command_sender.h"

#include <gmock/gmock.h>

namespace score::someip::sd_daemon
{

class RoutingCommandSenderMock : public IRoutingCommandSender
{
  public:
    MOCK_METHOD(bool, Send, (const routing_control_protocol::Message&), (noexcept, override));
};

}  // namespace score::someip::sd_daemon

#endif  // SCORE_SOMEIP_SD_DAEMON_SD_ONLY_ROUTER_ROUTING_COMMAND_SENDER_MOCK_H
