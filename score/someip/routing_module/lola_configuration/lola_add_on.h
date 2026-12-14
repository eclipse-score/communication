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
#ifndef SCORE_SOMEIP_ROUTING_MODULE_LOLA_CONFIGURATION_LOLA_ADD_ON_H
#define SCORE_SOMEIP_ROUTING_MODULE_LOLA_CONFIGURATION_LOLA_ADD_ON_H

#include <score/inplace_vector.hpp>
#include <score/span.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

/// LoLa (mw::com) configuration of SOME/IP service instances, derived from their SOME/IP deployment with fixed rules:
/// one LoLa event per SOME/IP event, names from lola_mapping, binding SHM, ASIL QM, EventSample as sample type.
namespace score::someip::routing_module
{

constexpr std::size_t kMaxDeploymentEvents{64U};

struct LolaEventDeployment
{
    std::uint16_t event;
    std::uint16_t sample_slots;
    std::uint8_t max_subscribers;
};

struct LolaServiceDeployment
{
    std::uint16_t service{0U};
    std::uint16_t instance{0U};
    std::uint8_t major{0U};
    std::uint32_t minor{0U};
    score::cpp::inplace_vector<LolaEventDeployment, kMaxDeploymentEvents> events{};
};

/// LoLa service type name "/someip/<service>", the ID as four-digit lowercase hex.
[[nodiscard]] std::string LolaServiceTypeName(std::uint16_t service);

/// mw::com add-on with only the LoLa service type of the deployment; event IDs stay unchanged.
[[nodiscard]] std::string LolaServiceTypeAddOn(const LolaServiceDeployment& deployment);

/// mw::com add-on with only the LoLa service instance of the deployment.
[[nodiscard]] std::string LolaServiceInstanceAddOn(const LolaServiceDeployment& deployment);

/// Complete mw::com configuration with the service types and instances of all deployments, as the routing module loads
/// it at startup. Empty if two instances of one service interface version have different events or an instance
/// appears twice.
[[nodiscard]] std::optional<std::string> LolaModuleConfiguration(score::cpp::span<const LolaServiceDeployment> deployments);

}  // namespace score::someip::routing_module

#endif  // SCORE_SOMEIP_ROUTING_MODULE_LOLA_CONFIGURATION_LOLA_ADD_ON_H
