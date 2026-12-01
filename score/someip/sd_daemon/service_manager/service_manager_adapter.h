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
#ifndef SCORE_SOMEIP_SD_DAEMON_SERVICE_MANAGER_SERVICE_MANAGER_ADAPTER_H
#define SCORE_SOMEIP_SD_DAEMON_SERVICE_MANAGER_SERVICE_MANAGER_ADAPTER_H

#include "score/someip/sd_daemon/service_manager/i_service_manager.h"
#include "score/someip/sd_daemon/service_manager/lg_someip_system_headers.h"

#include "runtime/ServiceManager.h"

#include <cstdint>
#include <memory>

namespace score::someip::sd_daemon
{

/// Wraps lg-someip's ServiceManager, the SOME/IP-SD state machine, so that no exception thrown by it leaves the
/// adapter. Every exception is logged and reported as failure.
class ServiceManagerAdapter final : public IServiceManager
{
  public:
    explicit ServiceManagerAdapter(lgsomeip::ServiceManager& service_manager) noexcept;
    ~ServiceManagerAdapter() noexcept override = default;
    ServiceManagerAdapter(const ServiceManagerAdapter&) = delete;
    ServiceManagerAdapter(ServiceManagerAdapter&&) = delete;
    ServiceManagerAdapter& operator=(const ServiceManagerAdapter&) = delete;
    ServiceManagerAdapter& operator=(ServiceManagerAdapter&&) = delete;

    /// Initializes the state machine and its ServiceRouter (sockets, multiplexer). Returns false on failure.
    bool Init() noexcept;
    /// Starts the multiplexer thread and the SD timer. Returns false on failure.
    bool Start() noexcept;
    void Stop() noexcept;

    bool OnInternalMessage(const std::shared_ptr<lgsomeip::MessageSD>& message) noexcept override;
    bool OnDisconnectedApplication(std::uint16_t client_id) noexcept override;

  private:
    lgsomeip::ServiceManager& service_manager_;
};

}  // namespace score::someip::sd_daemon

#endif  // SCORE_SOMEIP_SD_DAEMON_SERVICE_MANAGER_SERVICE_MANAGER_ADAPTER_H
