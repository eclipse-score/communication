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
#ifndef SCORE_SOMEIP_SD_DAEMON_SERVICE_MANAGER_I_SERVICE_MANAGER_H
#define SCORE_SOMEIP_SD_DAEMON_SERVICE_MANAGER_I_SERVICE_MANAGER_H

#include "score/someip/sd_daemon/service_manager/lg_someip_system_headers.h"

#include "message/MessageSD.h"

#include <cstdint>
#include <memory>

namespace score::someip::sd_daemon
{

/// Entry points of the SOME/IP-SD state machine for local clients (OnMessage interface of the ServiceManager).
/// Must only be called on the SD daemon's multiplexer thread.
class IServiceManager
{
  public:
    IServiceManager() noexcept = default;
    virtual ~IServiceManager() noexcept = default;
    IServiceManager(const IServiceManager&) = delete;
    IServiceManager(IServiceManager&&) = delete;
    IServiceManager& operator=(const IServiceManager&) = delete;
    IServiceManager& operator=(IServiceManager&&) = delete;

    /// Processes a SOME/IP-SD message of a local client. The client id is the client part of the request id.
    /// Returns false if the state machine rejected the message.
    virtual bool OnInternalMessage(const std::shared_ptr<lgsomeip::MessageSD>& message) noexcept = 0;

    /// Removes the SOME/IP-SD state of a disconnected local client. Returns false if the cleanup failed.
    virtual bool OnDisconnectedApplication(std::uint16_t client_id) noexcept = 0;
};

}  // namespace score::someip::sd_daemon

#endif  // SCORE_SOMEIP_SD_DAEMON_SERVICE_MANAGER_I_SERVICE_MANAGER_H
