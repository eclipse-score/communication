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

namespace score::someip::routing_module
{

std::string ModuleConfigDirectory(const std::string_view module_path)
{
    const auto separator = module_path.rfind('/');
    const std::string_view module_directory =
        (separator == std::string_view::npos) ? std::string_view{"."} : module_path.substr(0U, separator);
    return std::string{module_directory} + "/../etc";
}

}  // namespace score::someip::routing_module
