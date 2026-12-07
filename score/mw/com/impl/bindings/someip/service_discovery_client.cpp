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

}  // namespace

bool ServiceDiscoveryClient::IsMatchingSearch(const SearchTarget& search,
                                              const std::uint16_t service,
                                              const std::uint16_t instance) noexcept
{
    return (search.first == service) && ((search.second == kAnyInstance) || (search.second == instance));
}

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
    const SearchTarget target{service.value(), instance.value()};
    // Requested only once per target, symmetric to the release in StopFindService(). Versions are not part of the
    // target: ReleaseService and Availability carry no version, so the daemon cannot tell requests for different
    // versions of the same target apart. A later search with another version shares the first request, i.e. the
    // daemon matches against the first requested version. Distinguishing versions needs a protocol extension.
    const bool already_requested = std::any_of(searches_.cbegin(), searches_.cend(), [&target](const auto& search) {
        return search.second.target == target;
    });
    const auto inserted =
        searches_.emplace(find_service_handle, Search{enriched_instance_identifier, target, std::move(handler)});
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

    const bool already_available = std::any_of(available_.cbegin(), available_.cend(), [&target](const auto& entry) {
        return IsMatchingSearch(target, entry.first, entry.second);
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
    const SearchTarget stopped_target{search->second.target};
    score::cpp::ignore = searches_.erase(search);

    const bool still_searched =
        std::any_of(searches_.cbegin(), searches_.cend(), [&stopped_target](const auto& remaining_search) {
            return remaining_search.second.target == stopped_target;
        });
    bool released{true};
    if (!still_searched)
    {
        released = sd_client_.ReleaseService(stopped_target.first, stopped_target.second);
    }
    // No race with availability changes: mutex_ serializes this against OnAvailability(), and the daemon connection
    // delivers in order. A notification still in flight after the release is dropped by OnAvailability(), as only
    // searched instances are cached. A new search relies on the daemon reporting the current availability in
    // response to its RequestService.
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
    return GetAvailableHandles(enriched_instance_identifier, SearchTarget{service.value(), instance.value()});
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
                return IsMatchingSearch(search.second.target, service, instance);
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
        if (IsMatchingSearch(search.second.target, service, instance))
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
    const EnrichedInstanceIdentifier& identifier,
    const SearchTarget& target) const
{
    ServiceHandleContainer<HandleType> handles{};
    for (const auto& entry : available_)
    {
        if (IsMatchingSearch(target, entry.first, entry.second))
        {
            handles.push_back(make_HandleType(identifier.GetInstanceIdentifier(),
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
            return IsMatchingSearch(search.second.target, entry->first, entry->second);
        });
        entry = searched ? std::next(entry) : available_.erase(entry);
    }
}

void ServiceDiscoveryClient::CallHandler(const FindServiceHandle& find_service_handle)
{
    auto search = searches_.find(find_service_handle);
    // The handler is empty while it is executing, i.e. it has been moved out below.
    if ((search == searches_.end()) || search->second.handler.empty())
    {
        return;
    }
    // Moved out while executing, so that StopFindService() from within the handler does not destroy it.
    FindServiceHandler<HandleType> handler{std::move(search->second.handler)};
    handler(GetAvailableHandles(search->second.identifier, search->second.target), find_service_handle);

    // Look up again, as the handler may have modified searches_.
    search = searches_.find(find_service_handle);
    if ((search != searches_.end()) && search->second.handler.empty())
    {
        search->second.handler = std::move(handler);
    }
}

}  // namespace score::mw::com::impl::someip
