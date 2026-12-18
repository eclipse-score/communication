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

/// \brief Gateway executable, configurable via --mode sender|receiver.

#include "score/mw/com/gateway/gateway_application/gateway_application.h"

#include "score/mw/com/gateway/gateway_application/configuration/gateway_config_parser.h"
#include "score/mw/com/runtime.h"
#include "score/mw/com/test/common_test_resources/stop_token_sig_term_handler.h"
#include "score/string_manipulation/arguments/arguments.h"

#include <array>
#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <thread>

using namespace std::chrono_literals;

namespace
{

enum class GatewayMode
{
    kSender,
    kReceiver,
};

template <typename Args>
GatewayMode ParseMode(const Args& arguments)
{
    for (std::size_t i = 1U; i < arguments.size(); ++i)
    {
        if ((std::string_view{arguments.at(i)} == "--mode") && (i + 1U < arguments.size()))
        {
            const std::string_view mode{arguments.at(i + 1U)};
            if (mode == "sender")
            {
                return GatewayMode::kSender;
            }
            if (mode == "receiver")
            {
                return GatewayMode::kReceiver;
            }
            std::cerr << "[Gateway] Unknown --mode value '" << mode << "', expected sender|receiver\n";
            std::exit(EXIT_FAILURE);
        }
    }
    std::cerr << "[Gateway] Missing required argument: --mode sender|receiver\n";
    std::exit(EXIT_FAILURE);
}

template <typename Args>
std::string ParseRequiredArg(const Args& arguments, std::string_view name)
{
    for (std::size_t i = 1U; i < arguments.size(); ++i)
    {
        if ((std::string_view{arguments.at(i)} == name) && (i + 1U < arguments.size()))
        {
            return std::string{arguments.at(i + 1U).c_str()};
        }
    }
    std::cerr << "[Gateway] Missing required argument: " << name << "\n";
    std::exit(EXIT_FAILURE);
}

}  // namespace

int main(int argc, const char** argv)
{
    const auto arguments = score::string_manipulation::GetArguments(argc, argv);

    const auto mode = ParseMode(arguments);
    const auto* const mode_str = (mode == GatewayMode::kSender) ? "sender" : "receiver";

    const auto mw_com_config = ParseRequiredArg(arguments, "--service-instance-manifest");
    const auto gateway_config = ParseRequiredArg(arguments, "--gateway-config");

    // We need to explicitly initialize mw::com runtime, because we have a non-default config-name
    std::array<const char*, 3> init_argv{"gateway", "--service_instance_manifest", mw_com_config.c_str()};
    score::mw::com::runtime::InitializeRuntime(
        score::string_manipulation::GetArguments(static_cast<int>(init_argv.size()), init_argv.data()));

    score::cpp::stop_source stop_source;
    score::mw::com::SetupStopTokenSigTermHandler(stop_source);
    const auto stop_token = stop_source.get_token();

    auto config = score::mw::com::gateway::ParseGatewayConfig(gateway_config);
    score::mw::com::gateway::GatewayApplication gateway_app(std::move(config));

    auto setup_result = gateway_app.Setup();
    if (!setup_result.has_value())
    {
        std::cerr << "[Gateway] Failed to setup transport\n";
        return EXIT_FAILURE;
    }
    std::cout << "[Gateway] Transport connected\n";

    auto start_result = gateway_app.Start();
    if (!start_result.has_value())
    {
        std::cerr << "[Gateway] Failed to start Gateway application\n";
        return EXIT_FAILURE;
    }
    std::cout << "[Gateway] Running in " << mode_str << " mode\n";

    while (!stop_token.stop_requested())
    {
        std::this_thread::sleep_for(100ms);
    }

    std::cout << "[Gateway] Stopped\n";
    return EXIT_SUCCESS;
}
