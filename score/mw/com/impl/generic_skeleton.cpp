/********************************************************************************
 * Copyright (c) 2025 Contributors to the Eclipse Foundation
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
#include "score/mw/com/impl/generic_skeleton.h"

#include "score/mw/com/impl/com_error.h"
#include "score/mw/com/impl/configuration/lola_service_type_deployment.h"
#include "score/mw/com/impl/data_type_meta_info.h"
#include "score/mw/com/impl/generic_skeleton_method.h"
#include "score/mw/com/impl/method_type.h"
#include "score/mw/com/impl/plumbing/skeleton_binding_factory.h"
#include "score/mw/com/impl/plumbing/skeleton_event_binding_factory.h"
#include "score/mw/com/impl/plumbing/skeleton_method_binding_factory.h"
#include "score/mw/com/impl/runtime.h"
#include "score/mw/com/impl/service_element_map_view_factory.h"
#include "score/mw/com/impl/skeleton_binding.h"

#include <score/overload.hpp>

#include <cassert>
#include <tuple>
#include <utility>

namespace score::mw::com::impl
{

namespace
{
// Helper to fetch the stable event name from the Configuration
std::string_view GetEventName(const InstanceIdentifier& identifier, std::string_view search_name)
{
    const auto& service_type_deployment = InstanceIdentifierView{identifier}.GetServiceTypeDeployment();

    auto visitor = score::cpp::overload(
        [&](const LolaServiceTypeDeployment& deployment) -> std::string_view {
            const auto it = deployment.events_.find(std::string{search_name});
            if (it != deployment.events_.end())
            {
                return it->first;  // Return the stable address of the Key from the Config Map
            }
            return {};
        },
#if defined(SCORE_MW_COM_SOMEIP_BINDING_ENABLED)
        [&](const SomeIpServiceTypeDeployment& deployment) -> std::string_view {
            const auto it = deployment.events_.find(std::string{search_name});
            if (it != deployment.events_.end())
            {
                return it->first;  // Return the stable address of the Key from the Config Map
            }
            return {};
        },
#endif
        [](const score::cpp::blank&) noexcept -> std::string_view {
            return {};
        });

    return std::visit(visitor, service_type_deployment.binding_info_);
}
// TODO: avoid duplication
std::string_view GetMethodName(const InstanceIdentifier& identifier, std::string_view search_name)
{
    const auto& service_type_deployment = InstanceIdentifierView{identifier}.GetServiceTypeDeployment();

    auto visitor = score::cpp::overload(
        [&](const LolaServiceTypeDeployment& deployment) -> std::string_view {
            const auto it = deployment.methods_.find(std::string{search_name});
            if (it != deployment.methods_.end())
            {
                return it->first;  // Return the stable address of the Key from the Config Map
            }
            return {};
        },
#if defined(SCORE_MW_COM_SOMEIP_BINDING_ENABLED)
        [&](const SomeIpServiceTypeDeployment& deployment) -> std::string_view {
            const auto it = deployment.methods_.find(std::string{search_name});
            if (it != deployment.methods_.end())
            {
                return it->first;  // Return the stable address of the Key from the Config Map
            }
            return {};
        },
#endif
        [](const score::cpp::blank&) noexcept -> std::string_view {
            return {};
        });

    return std::visit(visitor, service_type_deployment.binding_info_);
}
}  // namespace

Result<GenericSkeleton> GenericSkeleton::Create(const InstanceSpecifier& specifier,
                                                const GenericSkeletonServiceElementInfo& in)
{
    const auto instance_identifier_result = GetInstanceIdentifier(specifier);

    if (!instance_identifier_result.has_value())
    {
        score::mw::log::LogError("GenericSkeleton") << "Failed to resolve instance identifier from instance specifier";
        return MakeUnexpected(ComErrc::kInstanceIDCouldNotBeResolved);
    }

    return Create(instance_identifier_result.value(), in);
}

Result<GenericSkeleton> GenericSkeleton::Create(const InstanceIdentifier& identifier,
                                                const GenericSkeletonServiceElementInfo& in)
{
    auto binding = SkeletonBindingFactory::Create(identifier);
    if (!binding)
    {

        score::mw::log::LogError("GenericSkeleton") << "Failed to create SkeletonBinding for the given identifier.";
        return MakeUnexpected(ComErrc::kBindingFailure);
    }

    // 1. Create the Skeleton (Private Constructor)
    GenericSkeleton skeleton(identifier, std::move(binding));

    // 2. Create events directly in the map
    for (const auto& info : in.events)
    {
        // Check for duplicates
        if (skeleton.events_->find(info.name) != skeleton.events_->cend())
        {
            score::mw::log::LogError("GenericSkeleton") << "Duplicate event name provided: " << info.name;
            return MakeUnexpected(ComErrc::kServiceElementAlreadyExists);
        }

        // 1. Fetch the STABLE Name from Configuration
        std::string_view stable_name = GetEventName(identifier, info.name);

        if (stable_name.empty())
        {
            score::mw::log::LogError("GenericSkeleton") << "Event name not found in configuration: " << info.name;
            return MakeUnexpected(ComErrc::kBindingFailure);
        }

        // Validate & convert the public DataTypeMetaInfo into the internal DataTypeSizeInfo. Invalid meta-info (e.g.
        // alignment not a power of two, or size not a multiple of alignment) results in an error instead of a later
        // contract violation. Unfortunately our public interface DataTypeMetaInfo does not enforce these invariants,
        // so we have to check them here. @ToDo: At some point we should already enforce this on DataTypeMetaInfo,
        // but this would require a break in the public API!
        auto data_type_size_info_result = MakeDataTypeSizeInfo(info.data_type_meta_info);
        if (!data_type_size_info_result.has_value())
        {
            score::mw::log::LogError("GenericSkeleton")
                << "Invalid data type meta-info provided for event: " << info.name;
            return MakeUnexpected(ComErrc::kInvalidConfiguration);
        }

        auto event_binding_ptr = SkeletonEventBindingFactory::Create(
            identifier, SkeletonBaseView{skeleton}.GetBinding(), info.name, data_type_size_info_result.value());

        if (!event_binding_ptr)
        {
            return MakeUnexpected(ComErrc::kBindingFailure);
        }

        const auto emplace_result =
            skeleton.events_->emplace(std::piecewise_construct,
                                      std::forward_as_tuple(stable_name),
                                      std::forward_as_tuple(skeleton, stable_name, std::move(event_binding_ptr)));

        // COV_JUSTIFIED_START generic-skeleton-event-emplace-failure-unreachable
        if (!emplace_result.second)
        {
            score::mw::log::LogError("GenericSkeleton") << "Failed to emplace event in map: " << info.name;
            return MakeUnexpected(ComErrc::kBindingFailure);
        }
        // COV_JUSTIFIED_STOP
    }

    // TODO: can we avoid duplication here?
    // 3. Create methods directly in the map
    for (const auto& info : in.methods)
    {
        // First reject if it's not a proper type
        if (info.type != MethodType::kMethod)
        {
            score::mw::log::LogError("GenericSkeleton") << "Not a kMethod type: " << static_cast<int>(info.type);
            return MakeUnexpected(ComErrc::kBindingFailure);
        }

        // Check for duplicates
        if (skeleton.methods_->find(info.name) != skeleton.methods_->cend())
        {
            score::mw::log::LogError("GenericSkeleton") << "Duplicate method name provided: " << info.name;
            return MakeUnexpected(ComErrc::kServiceElementAlreadyExists);
        }

        // 1. Fetch the STABLE Name from Configuration
        std::string_view stable_name = GetMethodName(identifier, info.name);

        if (stable_name.empty())
        {
            score::mw::log::LogError("GenericSkeleton") << "Method name not found in configuration: " << info.name;
            return MakeUnexpected(ComErrc::kBindingFailure);
        }

        auto method_binding_ptr = SkeletonMethodBindingFactory::Create(
            identifier, SkeletonBaseView{skeleton}.GetBinding(), info.name, info.type, info.in_arg_type_info, info.return_type_info);

        if (!method_binding_ptr)
        {
            return MakeUnexpected(ComErrc::kBindingFailure);
        }

        const auto emplace_result =
            skeleton.methods_->emplace(std::piecewise_construct,
                                      std::forward_as_tuple(stable_name),
                                      std::forward_as_tuple(skeleton, stable_name, std::move(method_binding_ptr), info.type));

        // COV_JUSTIFIED_START generic-skeleton-method-emplace-failure-unreachable
        if (!emplace_result.second)
        {
            score::mw::log::LogError("GenericSkeleton") << "Failed to emplace method in map: " << info.name;
            return MakeUnexpected(ComErrc::kBindingFailure);
        }
        // COV_JUSTIFIED_STOP
    }

    return skeleton;
}

ServiceElementMapView<GenericSkeletonEvent> GenericSkeleton::GetEvents() const noexcept
{
    return ServiceElementMapViewFactory<GenericSkeletonEvent>::Create(*events_);
}

ServiceElementMapView<GenericSkeletonMethod> GenericSkeleton::GetMethods() const noexcept
{
    return ServiceElementMapViewFactory<GenericSkeletonMethod>::Create(*methods_);
}

GenericSkeleton::GenericSkeleton(const InstanceIdentifier& identifier, std::unique_ptr<SkeletonBinding> binding)
    : SkeletonBase(std::move(binding), identifier),
      events_(std::make_unique<std::map<std::string_view, GenericSkeletonEvent>>()),
      methods_(std::make_unique<std::map<std::string_view, GenericSkeletonMethod>>())
{
}

}  // namespace score::mw::com::impl
