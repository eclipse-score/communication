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
#include "score/someip/routing_module/lola_configuration/deployment_file.h"

#include "score/json/json_parser.h"

#include <algorithm>
#include <set>
#include <utility>

namespace score::someip::routing_module
{
namespace
{

using score::json::Any;
using score::json::List;
using score::json::Object;

const Any* Member(const Object& object, const std::string_view key) noexcept
{
    const auto found = object.find(key);
    return (found == object.cend()) ? nullptr : &found->second;
}

template <typename T>
const T* As(const Any* const value) noexcept
{
    if (value == nullptr)
    {
        return nullptr;
    }
    const auto result = value->As<T>();
    return result.has_value() ? &result.value().get() : nullptr;
}

template <typename T>
std::optional<T> Number(const Object& object, const std::string_view key) noexcept
{
    const Any* const value = Member(object, key);
    if (value == nullptr)
    {
        return std::nullopt;
    }
    const auto result = value->As<T>();
    return result.has_value() ? std::optional<T>{result.value()} : std::nullopt;
}

score::cpp::expected<LolaServiceDeployment, std::string> ParseService(const Any& element)
{
    const auto* const service = As<Object>(&element);
    if (service == nullptr)
    {
        return score::cpp::make_unexpected(std::string{"service is no object"});
    }
    const auto id = Number<std::uint16_t>(*service, "service");
    const auto instance = Number<std::uint16_t>(*service, "instance");
    const auto major = Number<std::uint8_t>(*service, "major");
    const auto minor = Number<std::uint32_t>(*service, "minor");
    const auto* const events = As<List>(Member(*service, "events"));
    if ((!id.has_value()) || (!instance.has_value()) || (!major.has_value()) || (!minor.has_value()) ||
        (events == nullptr) || events->empty() || (events->size() > kMaxDeploymentEvents))
    {
        return score::cpp::make_unexpected(
            std::string{"service needs service, instance, major, minor and 1 to 64 events"});
    }
    LolaServiceDeployment deployment{*id, *instance, *major, *minor, {}};
    std::set<std::uint16_t> event_ids{};
    for (const Any& event_element : *events)
    {
        const auto* const event = As<Object>(&event_element);
        const auto event_id = (event != nullptr) ? Number<std::uint16_t>(*event, "event") : std::nullopt;
        const auto slots = (event != nullptr) ? Number<std::uint16_t>(*event, "sampleSlots") : std::nullopt;
        const auto subscribers = (event != nullptr) ? Number<std::uint8_t>(*event, "maxSubscribers") : std::nullopt;
        if ((!event_id.has_value()) || (!slots.has_value()) || (*slots == 0U) || (!subscribers.has_value()) ||
            (*subscribers == 0U) || (!event_ids.insert(*event_id).second))
        {
            return score::cpp::make_unexpected(
                std::string{"event needs a unique event ID, sampleSlots and maxSubscribers above 0"});
        }
        deployment.events.push_back(LolaEventDeployment{*event_id, *slots, *subscribers});
    }
    return deployment;
}

score::cpp::expected<ApplicationDeployment, std::string> ParseApplication(
    const Any& element,
    const std::vector<LolaServiceDeployment>& services)
{
    const auto* const application = As<Object>(&element);
    const auto id = (application != nullptr) ? Number<std::uint16_t>(*application, "id") : std::nullopt;
    const auto* const used = (application != nullptr) ? As<List>(Member(*application, "services")) : nullptr;
    if ((!id.has_value()) || (used == nullptr))
    {
        return score::cpp::make_unexpected(std::string{"application needs an id and services"});
    }
    ApplicationDeployment result{*id, Number<std::uint32_t>(*application, "uid"), {}};
    for (const Any& used_element : *used)
    {
        const auto* const reference = As<Object>(&used_element);
        const auto service = (reference != nullptr) ? Number<std::uint16_t>(*reference, "service") : std::nullopt;
        const auto instance = (reference != nullptr) ? Number<std::uint16_t>(*reference, "instance") : std::nullopt;
        const auto found = std::find_if(services.cbegin(), services.cend(), [&](const LolaServiceDeployment& known) {
            return service.has_value() && instance.has_value() && (known.service == *service) &&
                   (known.instance == *instance);
        });
        if (found == services.cend())
        {
            return score::cpp::make_unexpected(std::string{"application uses an unknown service instance"});
        }
        result.services.push_back(*found);
    }
    return result;
}

}  // namespace

score::cpp::expected<SomeipDeployment, std::string> ParseSomeipDeployment(const std::string_view json_text)
{
    const score::json::JsonParser parser{};
    const auto parsed = parser.FromBuffer(json_text);
    const auto* const top = parsed.has_value() ? As<Object>(&parsed.value()) : nullptr;
    const auto* const services = (top != nullptr) ? As<List>(Member(*top, "services")) : nullptr;
    const auto* const applications = (top != nullptr) ? As<List>(Member(*top, "applications")) : nullptr;
    if ((services == nullptr) || (applications == nullptr))
    {
        return score::cpp::make_unexpected(std::string{"needs a JSON object with services and applications"});
    }
    SomeipDeployment deployment{};
    std::set<std::pair<std::uint16_t, std::uint16_t>> instances{};
    for (const Any& element : *services)
    {
        auto service = ParseService(element);
        if (!service.has_value())
        {
            return score::cpp::make_unexpected(service.error());
        }
        if (!instances.emplace(service.value().service, service.value().instance).second)
        {
            return score::cpp::make_unexpected(std::string{"service instance listed twice"});
        }
        deployment.services.push_back(std::move(service).value());
    }
    std::set<std::uint16_t> app_ids{};
    for (const Any& element : *applications)
    {
        auto application = ParseApplication(element, deployment.services);
        if (!application.has_value())
        {
            return score::cpp::make_unexpected(application.error());
        }
        if (!app_ids.insert(application.value().id).second)
        {
            return score::cpp::make_unexpected(std::string{"application ID listed twice"});
        }
        deployment.applications.push_back(std::move(application).value());
    }
    return deployment;
}

const ApplicationDeployment* FindApplication(const SomeipDeployment& deployment, const std::uint16_t app_id)
{
    const auto found =
        std::find_if(deployment.applications.cbegin(),
                     deployment.applications.cend(),
                     [app_id](const ApplicationDeployment& application) {
                         return application.id == app_id;
                     });
    return (found == deployment.applications.cend()) ? nullptr : &*found;
}

}  // namespace score::someip::routing_module
