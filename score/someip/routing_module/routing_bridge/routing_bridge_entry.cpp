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
#include "score/someip/routing_module/routing_bridge/module_config_directory.h"
#include "score/someip/routing_module/routing_bridge/routing_bridge.h"
#include "score/someip/routing_module/udp_transport/udp_transport.h"

#include "score/filesystem/path.h"
#include "score/message_passing/server_factory.h"
#include "score/mw/com/runtime.h"
#include "score/mw/com/runtime_configuration.h"
#include "score/mw/log/logging.h"

#if defined(__QNXNTO__)
#include <dlfcn.h>
#endif
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

namespace
{

using score::someip::routing_module::RoutingBridge;

constexpr auto kLogContext{"SRTM"};
#if defined(__QNXNTO__)
int kModulePathAnchor{0};
constexpr std::string_view kModulePath{"/opt/someip_routing/bin/mods-someip-routing.so"};
#else
constexpr std::string_view kModulePath{"/opt/someip_routing/bin/linux_routing_module"};
#endif

std::optional<RoutingBridge>& Bridge() noexcept
{
    static std::optional<RoutingBridge> bridge{};
    return bridge;
}

/// Installed path of the platform-specific routing module binary.
std::string_view ModulePath() noexcept
{
#if defined(__QNXNTO__)
    Dl_info module_info{};
    if ((::dladdr(&kModulePathAnchor, &module_info) != 0) && (module_info.dli_fname != nullptr))
    {
        return module_info.dli_fname;
    }
#endif
    return kModulePath;
}

}  // namespace

namespace score::someip::routing_module::detail
{

int StartRoutingModuleFromConfig(const std::string& lola_config) noexcept
{
    if (::access(lola_config.c_str(), R_OK) != 0)
    {
        score::mw::log::LogError(kLogContext) << "LoLa configuration" << lola_config << "not readable";
        return ENOENT;
    }
    score::mw::com::runtime::InitializeRuntime(
        score::mw::com::runtime::RuntimeConfiguration{score::filesystem::Path{lola_config}});

    static score::message_passing::ServerFactory server_factory{};
    auto& bridge = Bridge();
    bridge.emplace(server_factory);
    const auto started = bridge->Start();
    if (!started.has_value())
    {
        bridge.reset();
        const int error = started.error().GetOsDependentErrorCode();
        // COV_JUSTIFIED_START routing-bridge-entry-eio-fallback
        return (error != 0) ? error : EIO;
        // COV_JUSTIFIED_STOP
    }
    score::mw::log::LogInfo(kLogContext) << "Routing module started with LoLa configuration" << lola_config;
    return 0;
}

}  // namespace score::someip::routing_module::detail

extern "C" void someip_routing_prepare_logging(void)
{
    const std::string config_directory = score::someip::routing_module::ModuleConfigDirectory(ModulePath());
    // mw::log reads its configuration on the first log, by default relative to the hosting executable.
    // TODO: check the way on how the config paths are detected once this is deployed on an actual target.
    static_cast<void>(::setenv("MW_LOG_CONFIG_FILE", (config_directory + "/logging.json").c_str(), 0));
    score::mw::log::LogInfo(kLogContext) << "Initializing routing module logging";
}

extern "C" int someip_routing_start(void)
{
    const std::string config_directory = score::someip::routing_module::ModuleConfigDirectory(ModulePath());
    const std::string lola_config = config_directory + "/mw_com_config.json";
    // mw::com terminates the host process if its configuration cannot be read.
    return score::someip::routing_module::detail::StartRoutingModuleFromConfig(lola_config);
}

extern "C" void someip_routing_stop(void)
{
    Bridge().reset();
}

extern "C" void someip_routing_poll(void)
{
    Bridge()->Poll();
}

extern "C" void someip_routing_datagram(const unsigned short local_port,
                                        const unsigned char sender_ip[4],
                                        const unsigned short sender_port,
                                        const void* const packet,
                                        const unsigned int size)
{
    score::someip::routing_module::Endpoint sender{{}, sender_port};
    std::copy_n(sender_ip, sender.address.size(), sender.address.begin());
    Bridge()->OnUdpDatagram(local_port, sender, packet, size);
}

extern "C" void someip_routing_release_payload(void* const context)
{
    const auto* const release_context = static_cast<const someip_payload_release_context*>(context);
    release_context->release(release_context->owner);
}
