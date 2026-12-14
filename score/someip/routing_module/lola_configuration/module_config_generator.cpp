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

/// Build-time generator: SOME/IP deployment (from the ECU model) -> mw_com_config.json of the routing module.

#include "score/someip/routing_module/lola_configuration/deployment_file.h"
#include "score/someip/routing_module/lola_configuration/lola_add_on.h"

#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>

int main(const int argc, char* argv[])
{
    if (argc != 3)
    {
        std::cerr << "usage: module_config_generator <someip_deployment.json> <mw_com_config.json>\n";
        return 2;
    }
    // NOLINTBEGIN(cppcoreguidelines-pro-bounds-pointer-arithmetic): argv is the C entry-point argument array.
    std::ifstream input{argv[1]};
    const std::string output_path{argv[2]};
    // NOLINTEND(cppcoreguidelines-pro-bounds-pointer-arithmetic)
    const std::string text{std::istreambuf_iterator<char>{input}, std::istreambuf_iterator<char>{}};
    const auto deployment = score::someip::routing_module::ParseSomeipDeployment(text);
    if (!deployment.has_value())
    {
        std::cerr << "invalid SOME/IP deployment: " << deployment.error() << '\n';
        return 1;
    }
    const auto& services = deployment.value().services;
    const auto configuration = score::someip::routing_module::LolaModuleConfiguration(
        score::cpp::span<const score::someip::routing_module::LolaServiceDeployment>{services.data(), services.size()});
    if (!configuration.has_value())
    {
        std::cerr << "instances of one service interface version have different events\n";
        return 1;
    }
    std::ofstream{output_path} << configuration.value();
    return 0;
}
