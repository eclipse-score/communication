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
#include "score/someip/routing_module/lola_configuration/lola_add_on.h"

#include "score/someip/routing_module/lola_mapping/lola_mapping.h"

#include <algorithm>
#include <iterator>
#include <map>
#include <set>
#include <string_view>
#include <tuple>
#include <vector>

namespace score::someip::routing_module
{
namespace
{

std::string Hex4(const std::uint16_t value)
{
    constexpr std::string_view kDigits{"0123456789abcdef"};
    std::string text(4U, '0');
    for (std::size_t index = 0U; index < text.size(); ++index)
    {
        const std::uint32_t nibble = (static_cast<std::uint32_t>(value) >> (4U * index)) & 0xFU;
        text[text.size() - 1U - index] = kDigits[static_cast<std::string_view::size_type>(nibble)];
    }
    return text;
}

std::string Version(const LolaServiceDeployment& deployment)
{
    return R"("version": {"major": )" + std::to_string(static_cast<std::uint32_t>(deployment.major)) +
           R"(, "minor": )" + std::to_string(deployment.minor) + "}";
}

std::string TypeEntry(const LolaServiceDeployment& deployment)
{
    std::string event_list{};
    for (const LolaEventDeployment& event : deployment.events)
    {
        event_list += (event_list.empty() ? "" : ", ");
        event_list +=
            R"({"eventName": ")" + LolaEventName(event.event) + R"(", "eventId": )" + std::to_string(event.event) + "}";
    }
    return R"({"serviceTypeName": ")" + LolaServiceTypeName(deployment.service) + R"(", )" + Version(deployment) +
           R"(, "bindings": [{"binding": "SHM", "serviceId": )" + std::to_string(deployment.service) +
           R"(, "events": [)" + event_list + "]}]}";
}

std::string InstanceEntry(const LolaServiceDeployment& deployment)
{
    std::string event_list{};
    for (const LolaEventDeployment& event : deployment.events)
    {
        event_list += (event_list.empty() ? "" : ", ");
        event_list += R"({"eventName": ")" + LolaEventName(event.event) + R"(", "numberOfSampleSlots": )" +
                      std::to_string(event.sample_slots) + R"(, "maxSubscribers": )" +
                      std::to_string(static_cast<std::uint32_t>(event.max_subscribers)) + "}";
    }
    return R"({"instanceSpecifier": ")" + LolaInstanceSpecifier(deployment.service, deployment.instance) +
           R"(", "serviceTypeName": ")" + LolaServiceTypeName(deployment.service) + R"(", )" + Version(deployment) +
           R"(, "instances": [{"instanceId": )" + std::to_string(deployment.instance) +
           R"(, "asil-level": "QM", "binding": "SHM", "events": [)" + event_list + "]}]}";
}

std::vector<std::uint16_t> EventIds(const LolaServiceDeployment& deployment)
{
    std::vector<std::uint16_t> ids{};
    std::transform(deployment.events.cbegin(),
                   deployment.events.cend(),
                   std::back_inserter(ids),
                   [](const LolaEventDeployment& event) {
                       return event.event;
                   });
    return ids;
}

}  // namespace

std::string LolaServiceTypeName(const std::uint16_t service)
{
    return "/someip/" + Hex4(service);
}

std::string LolaServiceTypeAddOn(const LolaServiceDeployment& deployment)
{
    return R"({"serviceTypes": [)" + TypeEntry(deployment) + R"(], "serviceInstances": []})";
}

std::string LolaServiceInstanceAddOn(const LolaServiceDeployment& deployment)
{
    return R"({"serviceTypes": [], "serviceInstances": [)" + InstanceEntry(deployment) + "]}";
}

std::optional<std::string> LolaModuleConfiguration(const score::cpp::span<const LolaServiceDeployment> deployments)
{
    std::map<std::tuple<std::uint16_t, std::uint8_t, std::uint32_t>, std::vector<std::uint16_t>> types{};
    std::set<std::pair<std::uint16_t, std::uint16_t>> instances{};
    std::string type_list{};
    std::string instance_list{};
    for (const LolaServiceDeployment& deployment : deployments)
    {
        if (!instances.emplace(deployment.service, deployment.instance).second)
        {
            return std::nullopt;
        }
        const auto [type, added] =
            types.emplace(std::make_tuple(deployment.service, deployment.major, deployment.minor), EventIds(deployment));
        if (!added && (type->second != EventIds(deployment)))
        {
            return std::nullopt;
        }
        if (added)
        {
            type_list += (type_list.empty() ? "" : ",\n    ") + TypeEntry(deployment);
        }
        instance_list += (instance_list.empty() ? "" : ",\n    ") + InstanceEntry(deployment);
    }
    return "{\n  \"serviceTypes\": [\n    " + type_list + "\n  ],\n  \"serviceInstances\": [\n    " + instance_list +
           "\n  ]\n}\n";
}

}  // namespace score::someip::routing_module
