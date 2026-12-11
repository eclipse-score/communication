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
#ifndef SCORE_SOMEIP_SD_DAEMON_SD_ONLY_ROUTER_I_MESSAGE_LOOP_H
#define SCORE_SOMEIP_SD_DAEMON_SD_ONLY_ROUTER_I_MESSAGE_LOOP_H

#include <cstdint>
#include <functional>
#include <vector>

namespace score::someip::sd_daemon
{

/// The SD daemon's multiplexer thread, on which all calls into the ServiceManager are serialized.
class IMessageLoop
{
  public:
    using Task = std::function<void()>;
    /// Receives a serialized SOME/IP-SD message that the ServiceManager sends to the local client client_id.
    using InternalMessageHandler = std::function<void(std::uint16_t client_id, std::vector<std::uint8_t> message)>;

    IMessageLoop() noexcept = default;
    virtual ~IMessageLoop() noexcept = default;
    IMessageLoop(const IMessageLoop&) = delete;
    IMessageLoop(IMessageLoop&&) = delete;
    IMessageLoop& operator=(const IMessageLoop&) = delete;
    IMessageLoop& operator=(IMessageLoop&&) = delete;

    /// Runs task on the multiplexer thread. May be called from any thread.
    virtual void Post(Task task) noexcept = 0;

    /// Sets the handler for SOME/IP-SD messages of the ServiceManager to local clients. The handler may be called on
    /// any thread. An empty handler drops these messages.
    virtual void SetInternalMessageHandler(InternalMessageHandler handler) noexcept = 0;
};

}  // namespace score::someip::sd_daemon

#endif  // SCORE_SOMEIP_SD_DAEMON_SD_ONLY_ROUTER_I_MESSAGE_LOOP_H
