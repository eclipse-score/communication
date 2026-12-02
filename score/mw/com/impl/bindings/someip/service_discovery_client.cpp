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
#include "score/mw/com/impl/bindings/someip/service_discovery_client.h"

#include "score/mw/com/impl/com_error.h"
#include "score/mw/com/impl/configuration/service_identifier_type.h"
#include "score/mw/com/impl/configuration/service_instance_id.h"
#include "score/mw/com/impl/configuration/service_version_type.h"
#include "score/mw/com/impl/configuration/someip_service_instance_deployment.h"
#include "score/mw/com/impl/configuration/someip_service_instance_id.h"
#include "score/mw/com/impl/configuration/someip_service_type_deployment.h"

#include <score/utility.hpp>

#include <algorithm>
#include <chrono>
#include <iterator>
#include <limits>
#include <optional>
#include <variant>
#include <vector>

namespace score::mw::com::impl::someip
{

namespace
{

constexpr std::chrono::milliseconds kConnectTimeout{1000};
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

/// \brief Returns the searched instance id of a search validated by ValidateSearchedInstanceId().
std::uint16_t GetSearchedInstanceId(const EnrichedInstanceIdentifier& enriched_instance_identifier)
{
    return enriched_instance_identifier.GetBindingSpecificInstanceId<SomeIpServiceInstanceId>().value_or(kAnyInstance);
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

bool IsMatchingSearch(const EnrichedInstanceIdentifier& search,
                      const std::uint16_t service,
                      const std::uint16_t instance) noexcept
{
    const std::uint16_t searched_instance = GetSearchedInstanceId(search);
    return (search.GetBindingSpecificServiceId<SomeIpServiceTypeDeployment>() == service) &&
           ((searched_instance == kAnyInstance) || (searched_instance == instance));
}

bool IsSameSearchTarget(const EnrichedInstanceIdentifier& lhs, const EnrichedInstanceIdentifier& rhs) noexcept
{
    return (lhs.GetBindingSpecificServiceId<SomeIpServiceTypeDeployment>() ==
            rhs.GetBindingSpecificServiceId<SomeIpServiceTypeDeployment>()) &&
           (GetSearchedInstanceId(lhs) == GetSearchedInstanceId(rhs));
}

}  // namespace

ServiceDiscoveryClient::ServiceDiscoveryClient(score::message_passing::IClientFactory& client_factory)
    : IServiceDiscoveryClient{},
      connect_mutex_{},
      mutex_{},
      searches_{},
      available_{},
      sd_client_{client_factory,
                 [this](const std::uint16_t service, const std::uint16_t instance, const bool available) {
                     OnAvailability(service, instance, available);
                 },
                 // Subscription states belong to the SOME/IP proxy events, which are not implemented yet.
                 [](const std::uint16_t, const std::uint16_t, const std::uint16_t, const bool) noexcept {}}
{
}

ServiceDiscoveryClient::~ServiceDiscoveryClient() noexcept
{
    std::lock_guard<std::recursive_mutex> lock{mutex_};
    searches_.clear();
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

    const auto connected = EnsureConnected();
    if (!connected.has_value())
    {
        return connected;
    }
    std::lock_guard<std::recursive_mutex> lock{mutex_};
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

    const auto connected = EnsureConnected();
    if (!connected.has_value())
    {
        return connected;
    }
    std::lock_guard<std::recursive_mutex> lock{mutex_};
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

    const auto connected = EnsureConnected();
    if (!connected.has_value())
    {
        return connected;
    }
    std::lock_guard<std::recursive_mutex> lock{mutex_};
    // Requested only once per target, symmetric to the release in StopFindService().
    const bool already_requested =
        std::any_of(searches_.cbegin(), searches_.cend(), [&enriched_instance_identifier](const auto& search) {
            return IsSameSearchTarget(search.second.first, enriched_instance_identifier);
        });
    const auto inserted =
        searches_.emplace(find_service_handle, std::make_pair(enriched_instance_identifier, std::move(handler)));
    if (!inserted.second)
    {
        return MakeUnexpected(ComErrc::kBindingFailure, "FindServiceHandle is already in use");
    }
    if ((!already_requested) &&
        (!sd_client_.RequestService(
            service.value(), instance.value(), major.value(), GetMinorVersion(instance_identifier))))
    {
        score::cpp::ignore = searches_.erase(find_service_handle);
        return MakeUnexpected(ComErrc::kBindingFailure, "Failed to send RequestService to the SOME/IP SD daemon");
    }

    const bool already_available =
        std::any_of(available_.cbegin(), available_.cend(), [&enriched_instance_identifier](const auto& entry) {
            return IsMatchingSearch(enriched_instance_identifier, entry.first, entry.second);
        });
    if (already_available)
    {
        CallHandler(find_service_handle);
    }
    return {};
}

Result<void> ServiceDiscoveryClient::StopFindService(const FindServiceHandle find_service_handle)
{
    std::lock_guard<std::recursive_mutex> lock{mutex_};
    const auto search = searches_.find(find_service_handle);
    if (search == searches_.end())
    {
        return {};
    }
    // Copy, as erasing the search destroys the stored identifier.
    const EnrichedInstanceIdentifier stopped_search{search->second.first};
    score::cpp::ignore = searches_.erase(search);

    const bool still_searched =
        std::any_of(searches_.cbegin(), searches_.cend(), [&stopped_search](const auto& remaining_search) {
            return IsSameSearchTarget(remaining_search.second.first, stopped_search);
        });
    bool released{true};
    if (!still_searched)
    {
        // Validated to be a SOME/IP search by StartFindService().
        const auto service = stopped_search.GetBindingSpecificServiceId<SomeIpServiceTypeDeployment>();
        released =
            service.has_value() && sd_client_.ReleaseService(service.value(), GetSearchedInstanceId(stopped_search));
    }
    RemoveUnsearchedAvailability();
    if (!released)
    {
        return MakeUnexpected(ComErrc::kBindingFailure, "Failed to send ReleaseService to the SOME/IP SD daemon");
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
    std::lock_guard<std::recursive_mutex> lock{mutex_};
    return GetAvailableHandles(enriched_instance_identifier);
}

Result<void> ServiceDiscoveryClient::EnsureConnected()
{
    // TODO(someip-service-discovery): re-register after connection loss.
    if (connected_.load(std::memory_order_acquire))
    {
        return {};
    }
    std::lock_guard<std::mutex> lock{connect_mutex_};
    if (!connected_.load(std::memory_order_acquire))
    {
        // TODO(someip-service-discovery): the register round-trip (SendWaitReply) inside Connect() has no timeout, as
        // message_passing does not support one; only waiting for the connection state is bounded by kConnectTimeout.
        if (!sd_client_.Connect(kConnectTimeout).has_value())
        {
            return MakeUnexpected(ComErrc::kBindingFailure, "Failed to connect to the SOME/IP SD daemon");
        }
        connected_.store(true, std::memory_order_release);
    }
    return {};
}

void ServiceDiscoveryClient::OnAvailability(const std::uint16_t service,
                                            const std::uint16_t instance,
                                            const bool available)
{
    // The wildcard is no valid instance id of an available service instance.
    if (instance == kAnyInstance)
    {
        return;
    }
    std::lock_guard<std::recursive_mutex> lock{mutex_};
    bool changed{false};
    if (available)
    {
        // Only searched instances are cached, which bounds available_ by the searches.
        const bool searched =
            std::any_of(searches_.cbegin(), searches_.cend(), [service, instance](const auto& search) {
                return IsMatchingSearch(search.second.first, service, instance);
            });
        changed = searched && available_.emplace(service, instance).second;
    }
    else
    {
        changed = (available_.erase({service, instance}) != 0U);
    }
    if (!changed)
    {
        return;
    }

    // Collect first, as a handler may start or stop searches and thereby modify searches_.
    std::vector<FindServiceHandle> matching_searches{};
    for (const auto& search : searches_)
    {
        if (IsMatchingSearch(search.second.first, service, instance))
        {
            matching_searches.push_back(search.first);
        }
    }
    for (const auto& find_service_handle : matching_searches)
    {
        CallHandler(find_service_handle);
    }
}

ServiceHandleContainer<HandleType> ServiceDiscoveryClient::GetAvailableHandles(
    const EnrichedInstanceIdentifier& search) const
{
    ServiceHandleContainer<HandleType> handles{};
    for (const auto& entry : available_)
    {
        if (IsMatchingSearch(search, entry.first, entry.second))
        {
            handles.push_back(make_HandleType(search.GetInstanceIdentifier(),
                                              ServiceInstanceId{SomeIpServiceInstanceId{entry.second}}));
        }
    }
    return handles;
}

void ServiceDiscoveryClient::RemoveUnsearchedAvailability()
{
    auto entry = available_.begin();
    while (entry != available_.end())
    {
        const bool searched = std::any_of(searches_.cbegin(), searches_.cend(), [&entry](const auto& search) {
            return IsMatchingSearch(search.second.first, entry->first, entry->second);
        });
        entry = searched ? std::next(entry) : available_.erase(entry);
    }
}

void ServiceDiscoveryClient::CallHandler(const FindServiceHandle& find_service_handle)
{
    auto search = searches_.find(find_service_handle);
    // The handler is empty while it is executing, i.e. it has been moved out below.
    if ((search == searches_.end()) || search->second.second.empty())
    {
        return;
    }
    // Moved out while executing, so that StopFindService() from within the handler does not destroy it.
    FindServiceHandler<HandleType> handler{std::move(search->second.second)};
    handler(GetAvailableHandles(search->second.first), find_service_handle);

    // Look up again, as the handler may have modified searches_.
    search = searches_.find(find_service_handle);
    if ((search != searches_.end()) && search->second.second.empty())
    {
        search->second.second = std::move(handler);
    }
}

}  // namespace score::mw::com::impl::someip
