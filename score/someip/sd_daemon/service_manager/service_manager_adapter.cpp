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
#include "score/someip/sd_daemon/service_manager/service_manager_adapter.h"

namespace score::someip::sd_daemon
{

ServiceManagerAdapter::ServiceManagerAdapter(lgsomeip::ServiceManager& service_manager) noexcept
    : service_manager_{service_manager}
{
}

void ServiceManagerAdapter::Init() noexcept
{
    service_manager_.init();
}

void ServiceManagerAdapter::Start() noexcept
{
    service_manager_.start();
}

void ServiceManagerAdapter::Stop() noexcept
{
    service_manager_.stop();
}

bool ServiceManagerAdapter::OnInternalMessage(const std::shared_ptr<lgsomeip::MessageSD>& message) noexcept
{
    if (message == nullptr)
    {
        return false;
    }
    service_manager_.on_internal_message(message);
    return true;
}

void ServiceManagerAdapter::OnDisconnectedApplication(const std::uint16_t client_id) noexcept
{
    service_manager_.on_disconnected_application(client_id);
}

}  // namespace score::someip::sd_daemon
