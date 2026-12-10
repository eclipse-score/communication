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
#include "score/someip/sd_daemon/sd_facade/sd_facade.h"
#include "score/someip/sd_daemon/sd_only_router/routing_control_client.h"
#include "score/someip/sd_daemon/sd_only_router/sd_only_router.h"
#include "score/someip/sd_daemon/service_manager/service_manager_adapter.h"

#include "score/message_passing/client_factory.h"
#include "score/message_passing/server_factory.h"
#include "score/mw/log/logging.h"

#include <pthread.h>

#include <score/span.hpp>

#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdlib>
#include <memory>

namespace
{

constexpr auto kLogContext{"SDMN"};
constexpr std::chrono::milliseconds kRoutingModuleConnectTimeout{2000};

}  // namespace

int main(int argc, char** argv)
{
    if (argc != 2)
    {
        score::mw::log::LogError(kLogContext) << "Usage: someip_sd_daemon <lg-someip configuration json>";
        return EXIT_FAILURE;
    }

    // Block the termination signals before any thread is started; they are consumed by sigwait below.
    sigset_t signals{};
    static_cast<void>(sigemptyset(&signals));
    static_cast<void>(sigaddset(&signals, SIGINT));
    static_cast<void>(sigaddset(&signals, SIGTERM));
    static_cast<void>(pthread_sigmask(SIG_BLOCK, &signals, nullptr));

    // Keeps connecting in the background, so the routing module may also be started later. Routing commands are
    // dropped until it is connected.
    score::message_passing::ClientFactory client_factory{};
    score::someip::sd_daemon::RoutingControlClient routing_control{client_factory};
    if (!routing_control.Connect(kRoutingModuleConnectTimeout))
    {
        score::mw::log::LogWarn(kLogContext)
            << "Routing module not reachable yet, routing commands are dropped until it is";
    }

    const score::cpp::span<char*> arguments{argv, static_cast<std::size_t>(argc)};
    auto router = std::make_shared<score::someip::sd_daemon::SdOnlyRouter>(routing_control);
    // Reads the configuration file; lg-someip reports an unreadable configuration with an exception, which
    // terminates the daemon.
    const auto service_manager =
        std::make_unique<lgsomeip::ServiceManager>("someip_sd_daemon", arguments[1], router);
    router->SetServiceManager(service_manager.get());
    score::someip::sd_daemon::ServiceManagerAdapter service_discovery{*service_manager};

    score::message_passing::ServerFactory server_factory{};
    score::someip::sd_daemon::SdFacade facade{server_factory, service_discovery, *router};

    service_discovery.Init();
    if (!router->IsInitialized())
    {
        score::mw::log::LogError(kLogContext) << "Initializing service discovery failed";
        return EXIT_FAILURE;
    }
    service_discovery.Start();
    if (!facade.Start().has_value())
    {
        service_discovery.Stop();
        return EXIT_FAILURE;
    }
    score::mw::log::LogInfo(kLogContext) << "someip_sd_daemon running";

    int signal_number{0};
    static_cast<void>(sigwait(&signals, &signal_number));
    score::mw::log::LogInfo(kLogContext) << "Terminating on signal" << signal_number;

    facade.Stop();
    service_discovery.Stop();
    router->AnnounceShutdown();
    return EXIT_SUCCESS;
}
