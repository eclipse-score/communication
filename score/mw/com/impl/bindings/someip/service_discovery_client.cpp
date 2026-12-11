/********************************************************************************
 * Copyright (c) 2026 Contributors to the Eclipse Foundation
 *
 * This program and the accompanying materials are made available under the
 * terms of the Apache License Version 2.0 which is available at
 * https://www.apache.org/licenses/LICENSE-2.0
 *
 * SPDX-License-Identifier: Apache-2.0
 ********************************************************************************/
#include "score/mw/com/impl/bindings/someip/service_discovery_client.h"

#include "score/mw/com/impl/com_error.h"
#include "score/mw/com/impl/configuration/service_identifier_type.h"
#include "score/mw/com/impl/configuration/service_instance_id.h"
#include "score/mw/com/impl/configuration/service_version_type.h"
#include "score/mw/com/impl/configuration/someip_service_instance_deployment.h"
#include "score/mw/com/impl/configuration/someip_service_instance_id.h"
#include "score/mw/com/impl/configuration/someip_service_type_deployment.h"

#include <score/utility.hpp>

#include <cstdint>
#include <limits>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

namespace score::mw::com::impl::someip
{

namespace
{

/// SOME/IP any-instance wildcard
constexpr std::uint16_t kAnyInstance{0xFFFFU};

Result<std::uint16_t> GetServiceId(const InstanceIdentifier& instance_identifier)
{
    const auto* const type_deployment = std::get_if<SomeIpServiceTypeDeployment>(
        &InstanceIdentifierView{instance_identifier}.GetServiceTypeDeployment().binding_info_);
    if (type_deployment == nullptr)
    {
        return MakeUnexpected(ComErrc::kInvalidBindingInformation, "Service type deployment is not SOME/IP");
    }
    return type_deployment->service_id_;
}

Result<std::uint16_t> GetOfferedInstanceId(const InstanceIdentifier& instance_identifier)
{
    const auto* const instance_deployment = std::get_if<SomeIpServiceInstanceDeployment>(
        &InstanceIdentifierView{instance_identifier}.GetServiceInstanceDeployment().bindingInfo_);
    if (instance_deployment == nullptr)
    {
        return MakeUnexpected(ComErrc::kInvalidBindingInformation, "Service instance deployment is not SOME/IP");
    }
    if (!instance_deployment->instance_id_.has_value())
    {
        return MakeUnexpected(ComErrc::kInvalidConfiguration, "Offered SOME/IP instance has no instance id");
    }
    const std::uint16_t instance = instance_deployment->instance_id_->GetId();
    if (instance == kAnyInstance)
    {
        return MakeUnexpected(ComErrc::kInvalidConfiguration, "Offered SOME/IP instance id must not be the wildcard");
    }
    return instance;
}

/// \brief Returns the searched instance id, or kAnyInstance if no instance id is given (find-any search).
Result<std::uint16_t> ValidateSearchedInstanceId(const EnrichedInstanceIdentifier& enriched_instance_identifier)
{
    const auto& instance_id = enriched_instance_identifier.GetInstanceId();
    if (!instance_id.has_value())
    {
        return kAnyInstance;
    }
    const auto* const someip_instance_id = std::get_if<SomeIpServiceInstanceId>(&instance_id->binding_info_);
    if (someip_instance_id == nullptr)
    {
        return MakeUnexpected(ComErrc::kInvalidBindingInformation, "Searched instance id is not SOME/IP");
    }
    if (someip_instance_id->GetId() == kAnyInstance)
    {
        return MakeUnexpected(ComErrc::kInvalidConfiguration, "Searched SOME/IP instance id must not be the wildcard");
    }
    return someip_instance_id->GetId();
}

ServiceVersionType GetVersion(const InstanceIdentifier& instance_identifier)
{
    return ServiceIdentifierTypeView{
        InstanceIdentifierView{instance_identifier}.GetServiceInstanceDeployment().service_}
        .GetVersion();
}

Result<std::uint8_t> GetMajorVersion(const InstanceIdentifier& instance_identifier)
{
    const std::uint32_t major = ServiceVersionTypeView{GetVersion(instance_identifier)}.getMajor();
    if (major > std::numeric_limits<std::uint8_t>::max())
    {
        return MakeUnexpected(ComErrc::kInvalidConfiguration, "Major version exceeds the SOME/IP range of 8 bit");
    }
    return static_cast<std::uint8_t>(major);
}

std::uint32_t GetMinorVersion(const InstanceIdentifier& instance_identifier)
{
    return ServiceVersionTypeView{GetVersion(instance_identifier)}.getMinor();
}

ServiceHandleContainer<HandleType> ConvertInstances(const EnrichedInstanceIdentifier& identifier,
                                                    const std::vector<std::uint16_t>& instances)
{
    ServiceHandleContainer<HandleType> handles{};
    handles.reserve(instances.size());
    for (const auto instance : instances)
    {
        handles.push_back(
            make_HandleType(identifier.GetInstanceIdentifier(), ServiceInstanceId{SomeIpServiceInstanceId{instance}}));
    }
    return handles;
}

}  // namespace

ServiceDiscoveryClient::ServiceDiscoveryClient(score::message_passing::IClientFactory& client_factory)
    : IServiceDiscoveryClient{},
      sd_client_{client_factory,
                 // Subscription states belong to the SOME/IP proxy events, which are not implemented yet.
                 [](const std::uint16_t, const std::uint16_t, const std::uint16_t, const bool) noexcept {}}
{
}

Result<void> ServiceDiscoveryClient::OfferService(const InstanceIdentifier instance_identifier)
{
    const auto service = GetServiceId(instance_identifier);
    if (!service.has_value())
    {
        return MakeUnexpected<void>(service.error());
    }
    const auto instance = GetOfferedInstanceId(instance_identifier);
    if (!instance.has_value())
    {
        return MakeUnexpected<void>(instance.error());
    }
    const auto major = GetMajorVersion(instance_identifier);
    if (!major.has_value())
    {
        return MakeUnexpected<void>(major.error());
    }
    if (!sd_client_.OfferService(
            service.value(), instance.value(), major.value(), GetMinorVersion(instance_identifier)))
    {
        return MakeUnexpected(ComErrc::kBindingFailure, "Failed to send OfferService to the SOME/IP SD daemon");
    }
    return {};
}

Result<void> ServiceDiscoveryClient::StopOfferService(
    const InstanceIdentifier instance_identifier,
    const IServiceDiscovery::QualityTypeSelector quality_type_selector)
{
    // SOME/IP knows only one quality per service instance, so there is nothing to select.
    score::cpp::ignore = quality_type_selector;

    const auto service = GetServiceId(instance_identifier);
    if (!service.has_value())
    {
        return MakeUnexpected<void>(service.error());
    }
    const auto instance = GetOfferedInstanceId(instance_identifier);
    if (!instance.has_value())
    {
        return MakeUnexpected<void>(instance.error());
    }
    if (!sd_client_.StopOfferService(service.value(), instance.value()))
    {
        return MakeUnexpected(ComErrc::kBindingFailure, "Failed to send StopOfferService to the SOME/IP SD daemon");
    }
    return {};
}

Result<void> ServiceDiscoveryClient::StartFindService(const FindServiceHandle find_service_handle,
                                                      FindServiceHandler<HandleType> handler,
                                                      const EnrichedInstanceIdentifier enriched_instance_identifier)
{
    const auto& instance_identifier = enriched_instance_identifier.GetInstanceIdentifier();
    const auto service = GetServiceId(instance_identifier);
    if (!service.has_value())
    {
        return MakeUnexpected<void>(service.error());
    }
    const auto major = GetMajorVersion(instance_identifier);
    if (!major.has_value())
    {
        return MakeUnexpected<void>(major.error());
    }
    const auto instance = ValidateSearchedInstanceId(enriched_instance_identifier);
    if (!instance.has_value())
    {
        return MakeUnexpected<void>(instance.error());
    }

    auto wrapped_handler = [handler = std::move(handler), enriched_instance_identifier, find_service_handle](
                               const std::vector<std::uint16_t>& instances) mutable {
        if (!handler.empty())
        {
            handler(ConvertInstances(enriched_instance_identifier, instances), find_service_handle);
        }
    };
    if (!sd_client_.StartSearch(FindServiceHandleView{find_service_handle}.getUid(),
                                service.value(),
                                instance.value(),
                                major.value(),
                                GetMinorVersion(instance_identifier),
                                std::move(wrapped_handler)))
    {
        return MakeUnexpected(ComErrc::kBindingFailure,
                              "FindServiceHandle is already in use or the RequestService operation failed");
    }
    return {};
}

Result<void> ServiceDiscoveryClient::StopFindService(const FindServiceHandle find_service_handle)
{
    if (!sd_client_.StopSearch(FindServiceHandleView{find_service_handle}.getUid()))
    {
        return MakeUnexpected(ComErrc::kBindingFailure, "Failed to stop SOME/IP service search");
    }
    return {};
}

Result<ServiceHandleContainer<HandleType>> ServiceDiscoveryClient::FindService(
    const EnrichedInstanceIdentifier enriched_instance_identifier)
{
    const auto service = GetServiceId(enriched_instance_identifier.GetInstanceIdentifier());
    if (!service.has_value())
    {
        return MakeUnexpected<ServiceHandleContainer<HandleType>>(service.error());
    }
    const auto instance = ValidateSearchedInstanceId(enriched_instance_identifier);
    if (!instance.has_value())
    {
        return MakeUnexpected<ServiceHandleContainer<HandleType>>(instance.error());
    }
    return ConvertInstances(enriched_instance_identifier,
                            sd_client_.GetAvailableInstances(service.value(), instance.value()));
}

}  // namespace score::mw::com::impl::someip
