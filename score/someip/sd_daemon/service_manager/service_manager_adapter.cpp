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

#include "score/mw/log/logging.h"

#include <exception>
#include <string_view>

namespace score::someip::sd_daemon
{
namespace
{

constexpr auto kLogContext{"SDSM"};

/// Runs operation and converts any exception into a logged failure.
template <typename Operation>
bool Contain(const std::string_view what, Operation&& operation) noexcept
{
    try
    {
        operation();
        return true;
    }
    catch (const std::exception& exception)
    {
        score::mw::log::LogError(kLogContext) << what << "failed:" << std::string_view{exception.what()};
    }
    catch (...)
    {
        score::mw::log::LogError(kLogContext) << what << "failed with an unknown exception";
    }
    return false;
}

}  // namespace

ServiceManagerAdapter::ServiceManagerAdapter(lgsomeip::ServiceManager& service_manager) noexcept
    : service_manager_{service_manager}
{
}

bool ServiceManagerAdapter::Init() noexcept
{
    return Contain("Initializing the SD state machine", [this]() {
        service_manager_.init();
    });
}

bool ServiceManagerAdapter::Start() noexcept
{
    return Contain("Starting the SD state machine", [this]() {
        service_manager_.start();
    });
}

void ServiceManagerAdapter::Stop() noexcept
{
    static_cast<void>(Contain("Stopping the SD state machine", [this]() {
        service_manager_.stop();
    }));
}

bool ServiceManagerAdapter::OnInternalMessage(const std::shared_ptr<lgsomeip::MessageSD>& message) noexcept
{
    if (message == nullptr)
    {
        return false;
    }
    return Contain("Processing a client SD message", [this, &message]() {
        service_manager_.on_internal_message(message);
    });
}

bool ServiceManagerAdapter::OnDisconnectedApplication(const std::uint16_t client_id) noexcept
{
    return Contain("Removing the SD state of a disconnected client", [this, client_id]() {
        service_manager_.on_disconnected_application(client_id);
    });
}

}  // namespace score::someip::sd_daemon
