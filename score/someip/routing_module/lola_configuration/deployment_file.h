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
#ifndef SCORE_SOMEIP_ROUTING_MODULE_LOLA_CONFIGURATION_DEPLOYMENT_FILE_H
#define SCORE_SOMEIP_ROUTING_MODULE_LOLA_CONFIGURATION_DEPLOYMENT_FILE_H

#include "score/someip/routing_module/lola_configuration/lola_add_on.h"

#include <score/expected.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/// SOME/IP deployment of an ECU as generated from the ECU model: the service instances routed by the routing module
/// and, per application ID, the service instances the application uses. Stand-in for the SD daemon configuration.
///
/// {"services": [{"service": 4660, "instance": 1, "major": 3, "minor": 0,
///                "events": [{"event": 32769, "sampleSlots": 4, "maxSubscribers": 1}]}],
///  "applications": [{"id": 1, "uid": 0, "services": [{"service": 4660, "instance": 1}]}]}
namespace score::someip::routing_module
{

struct ApplicationDeployment
{
    std::uint16_t id{0U};
    /// User ID the application runs with; requests from other users are logged.
    std::optional<std::uint32_t> uid{};
    std::vector<LolaServiceDeployment> services{};
};

struct SomeipDeployment
{
    std::vector<LolaServiceDeployment> services{};
    std::vector<ApplicationDeployment> applications{};
};

/// Fails with a description on invalid JSON, out-of-range values, more than kMaxDeploymentEvents events, a service
/// instance or application ID twice, or an application service that is not one of the services.
[[nodiscard]] score::cpp::expected<SomeipDeployment, std::string> ParseSomeipDeployment(std::string_view json_text);

[[nodiscard]] const ApplicationDeployment* FindApplication(const SomeipDeployment& deployment, std::uint16_t app_id);

}  // namespace score::someip::routing_module

#endif  // SCORE_SOMEIP_ROUTING_MODULE_LOLA_CONFIGURATION_DEPLOYMENT_FILE_H
