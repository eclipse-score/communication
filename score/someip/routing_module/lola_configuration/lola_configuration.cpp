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
#include "score/someip/routing_module/lola_configuration/lola_configuration.h"

#include "score/mw/com/runtime.h"
#include "score/mw/com/types.h"
#include "score/mw/log/logging.h"

#include <optional>
#include <utility>

namespace score::someip::routing_module
{
namespace
{

using score::json::Any;
using score::json::List;
using score::json::Object;

constexpr auto kLogContext{"SRTM"};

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
std::optional<T> Number(const Any* const value) noexcept
{
    if (value == nullptr)
    {
        return std::nullopt;
    }
    const auto result = value->As<T>();
    return result.has_value() ? std::optional<T>{result.value()} : std::nullopt;
}

bool IsString(const Any* const value, const std::string_view expected) noexcept
{
    const auto* const text = As<std::string>(value);
    return (text != nullptr) && (*text == expected);
}

/// The only element of a list if it is an object, otherwise nullptr.
const Any* OnlyObject(const List* const list) noexcept
{
    if ((list == nullptr) || (list->size() != 1U) || (As<Object>(&list->front()) == nullptr))
    {
        return nullptr;
    }
    return &list->front();
}

/// Service type name and version, which identify a service type in mw::com.
std::optional<std::string> TypeKey(const Object& entry)
{
    const auto* const name = As<std::string>(Member(entry, "serviceTypeName"));
    const auto* const version = As<Object>(Member(entry, "version"));
    if ((name == nullptr) || (version == nullptr))
    {
        return std::nullopt;
    }
    const auto major = Number<std::uint32_t>(Member(*version, "major"));
    const auto minor = Number<std::uint32_t>(Member(*version, "minor"));
    if ((!major.has_value()) || (!minor.has_value()))
    {
        return std::nullopt;
    }
    return *name + "@" + std::to_string(*major) + "." + std::to_string(*minor);
}

bool IsShmWithEventsOnly(const Object& binding) noexcept
{
    return IsString(Member(binding, "binding"), "SHM") && (Member(binding, "fields") == nullptr) &&
           (Member(binding, "methods") == nullptr);
}

bool Reject(const std::string_view reason) noexcept
{
    score::mw::log::LogWarn(kLogContext) << "LoLa add-on rejected:" << reason;
    return false;
}

}  // namespace

bool MergeIntoRuntime(score::json::Any add_on) noexcept
{
    return score::mw::com::runtime::AddConfiguration(std::move(add_on)).has_value();
}

LolaConfigurationGuard::LolaConfigurationGuard(MergeFunction merge) noexcept : merge_{std::move(merge)} {}

bool LolaConfigurationGuard::Add(const std::string_view add_on) noexcept
{
    const score::json::JsonParser parser{};
    auto parsed = parser.FromBuffer(add_on);
    if (!parsed.has_value())
    {
        return Reject("invalid JSON");
    }
    Any document = std::move(parsed).value();
    const auto* const top = As<Object>(&document);
    if ((top == nullptr) || (Member(*top, "global") != nullptr) || (Member(*top, "tracing") != nullptr))
    {
        return Reject("not an add-on with service types and instances only");
    }
    const auto* const types = As<List>(Member(*top, "serviceTypes"));
    const auto* const instances = As<List>(Member(*top, "serviceInstances"));
    if ((types == nullptr) || (instances == nullptr) || ((types->size() + instances->size()) != 1U))
    {
        return Reject("not exactly one service type or service instance");
    }
    if (!types->empty())
    {
        const Any* const type = OnlyObject(types);
        return (type != nullptr) ? AddType(document, *type) : Reject("service type is no object");
    }
    const Any* const instance = OnlyObject(instances);
    return (instance != nullptr) ? AddInstance(document, *instance) : Reject("service instance is no object");
}

bool LolaConfigurationGuard::AddType(Any& document, const Any& entry) noexcept
{
    const Object& type = *As<Object>(&entry);
    const auto key = TypeKey(type);
    if (!key.has_value())
    {
        return Reject("service type without name or version");
    }
    const auto merged = types_.find(*key);
    if (merged != types_.cend())
    {
        return (merged->second.entry == entry) || Reject("service type merged before with other content");
    }
    const auto* const binding = As<Object>(OnlyObject(As<List>(Member(type, "bindings"))));
    if ((binding == nullptr) || (!IsShmWithEventsOnly(*binding)) ||
        (!Number<std::uint16_t>(Member(*binding, "serviceId")).has_value()))
    {
        return Reject("service type needs one SHM binding with a service ID and events only");
    }
    std::set<std::string> event_names{};
    const auto* const events = As<List>(Member(*binding, "events"));
    if (events != nullptr)
    {
        for (const Any& element : *events)
        {
            const auto* const event = As<Object>(&element);
            const auto* const name = (event != nullptr) ? As<std::string>(Member(*event, "eventName")) : nullptr;
            if ((name == nullptr) || (!Number<std::uint16_t>(Member(*event, "eventId")).has_value()) ||
                (!event_names.insert(*name).second))
            {
                return Reject("service type event needs a unique name and an ID");
            }
        }
    }
    MergedType merged_type{entry.CloneByValue(), std::move(event_names)};
    if (!merge_(std::move(document)))
    {
        return Reject("mw::com did not merge the service type");
    }
    static_cast<void>(types_.emplace(*key, std::move(merged_type)));
    return true;
}

bool LolaConfigurationGuard::AddInstance(Any& document, const Any& entry) noexcept
{
    const Object& instance = *As<Object>(&entry);
    const auto* const specifier = As<std::string>(Member(instance, "instanceSpecifier"));
    if ((specifier == nullptr) || (!score::mw::com::InstanceSpecifier::Create(std::string{*specifier}).has_value()))
    {
        return Reject("service instance without a valid instance specifier");
    }
    const auto merged = instances_.find(*specifier);
    if (merged != instances_.cend())
    {
        return (merged->second == entry) || Reject("service instance merged before with other content");
    }
    const auto key = TypeKey(instance);
    const auto type = key.has_value() ? types_.find(*key) : types_.end();
    if (type == types_.end())
    {
        return Reject("service instance of a service type not merged before");
    }
    const auto* const deployment = As<Object>(OnlyObject(As<List>(Member(instance, "instances"))));
    if ((deployment == nullptr) || (!IsShmWithEventsOnly(*deployment)) ||
        (!IsString(Member(*deployment, "asil-level"), "QM")) ||
        (!Number<std::uint16_t>(Member(*deployment, "instanceId")).has_value()))
    {
        return Reject("service instance needs one QM SHM deployment with an instance ID and events only");
    }
    const auto* const events = As<List>(Member(*deployment, "events"));
    if (events != nullptr)
    {
        for (const Any& element : *events)
        {
            const auto* const event = As<Object>(&element);
            const auto* const name = (event != nullptr) ? As<std::string>(Member(*event, "eventName")) : nullptr;
            const auto* const slots = (event != nullptr) ? Member(*event, "numberOfSampleSlots") : nullptr;
            const auto* const subscribers = (event != nullptr) ? Member(*event, "maxSubscribers") : nullptr;
            if ((name == nullptr) || (type->second.events.count(*name) == 0U) ||
                ((slots != nullptr) && (!Number<std::uint16_t>(slots).has_value())) ||
                ((subscribers != nullptr) && (!Number<std::uint8_t>(subscribers).has_value())))
            {
                return Reject("service instance event is not in its service type or has invalid sizes");
            }
        }
    }
    Any merged_instance = entry.CloneByValue();
    const std::string instance_specifier{*specifier};
    if (!merge_(std::move(document)))
    {
        return Reject("mw::com did not merge the service instance");
    }
    static_cast<void>(instances_.emplace(instance_specifier, std::move(merged_instance)));
    return true;
}

bool AddServiceDeployment(LolaConfigurationGuard& guard, const LolaServiceDeployment& deployment) noexcept
{
    return guard.Add(LolaServiceTypeAddOn(deployment)) && guard.Add(LolaServiceInstanceAddOn(deployment));
}

}  // namespace score::someip::routing_module
