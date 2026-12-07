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
#ifndef SCORE_MW_COM_IMPL_BINDINGS_SOMEIP_SERVICE_DISCOVERY_CLIENT_H
#define SCORE_MW_COM_IMPL_BINDINGS_SOMEIP_SERVICE_DISCOVERY_CLIENT_H

#include "score/mw/com/impl/enriched_instance_identifier.h"
#include "score/mw/com/impl/find_service_handle.h"
#include "score/mw/com/impl/find_service_handler.h"
#include "score/mw/com/impl/handle_type.h"
#include "score/mw/com/impl/i_service_discovery.h"
#include "score/mw/com/impl/i_service_discovery_client.h"
#include "score/mw/com/impl/instance_identifier.h"

#include "score/message_passing/i_client_factory.h"
#include "score/result/result.h"
#include "score/someip/sd_client/sd_client.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <set>
#include <unordered_map>
#include <utility>

namespace score::mw::com::impl::someip
{

/// \brief Service discovery client of the SOME/IP binding.
///
/// \details Forwards offers and searches to the SOME/IP SD daemon via score::someip_sd::SdClient and caches the
///          availability notifications of the daemon. The connection to the daemon is established lazily on the first
///          call, so that creating the runtime does not fail if the daemon is not running yet; a failed connection
///          attempt is retried on the next call.
///
///          Lock order: connect_mutex_ is only taken by EnsureConnected() before mutex_, never on the message_passing
///          thread and never while holding mutex_ (calls from within a FindServiceHandler hold mutex_, but only happen
///          after a successful connect and thus take the lock free fast path of EnsureConnected()).
class ServiceDiscoveryClient final : public IServiceDiscoveryClient
{
  public:
    /// \param client_factory Factory used to connect to the SD daemon. Must outlive this object.
    explicit ServiceDiscoveryClient(score::message_passing::IClientFactory& client_factory);
    /// \brief Waits for a running FindServiceHandler and drops all searches, so that no handler is called while
    ///        sd_client_ is destroyed.
    ~ServiceDiscoveryClient() noexcept override;

    ServiceDiscoveryClient(const ServiceDiscoveryClient&) = delete;
    ServiceDiscoveryClient(ServiceDiscoveryClient&&) noexcept = delete;
    ServiceDiscoveryClient& operator=(const ServiceDiscoveryClient&) & = delete;
    ServiceDiscoveryClient& operator=(ServiceDiscoveryClient&&) & noexcept = delete;

    [[nodiscard]] Result<void> OfferService(const InstanceIdentifier instance_identifier) override;
    [[nodiscard]] Result<void> StopOfferService(
        const InstanceIdentifier instance_identifier,
        const IServiceDiscovery::QualityTypeSelector quality_type_selector) override;
    [[nodiscard]] Result<void> StartFindService(const FindServiceHandle find_service_handle,
                                                FindServiceHandler<HandleType> handler,
                                                const EnrichedInstanceIdentifier enriched_instance_identifier) override;
    [[nodiscard]] Result<void> StopFindService(const FindServiceHandle find_service_handle) override;
    [[nodiscard]] Result<ServiceHandleContainer<HandleType>> FindService(
        const EnrichedInstanceIdentifier enriched_instance_identifier) override;

  private:
    using ServiceInstance = std::pair<std::uint16_t, std::uint16_t>;
    /// \brief Validated (service id, searched instance id); the instance id is the wildcard for a find-any search.
    using SearchTarget = std::pair<std::uint16_t, std::uint16_t>;

    struct Search
    {
        EnrichedInstanceIdentifier identifier;
        SearchTarget target;
        FindServiceHandler<HandleType> handler;
    };

    [[nodiscard]] static bool IsMatchingSearch(const SearchTarget& search,
                                               const std::uint16_t service,
                                               const std::uint16_t instance) noexcept;

    /// \brief Connects to the SD daemon unless already connected. Must not be called while holding mutex_, unless
    ///        already connected.
    [[nodiscard]] Result<void> EnsureConnected();
    void OnAvailability(const std::uint16_t service, const std::uint16_t instance, const bool available);
    [[nodiscard]] ServiceHandleContainer<HandleType> GetAvailableHandles(const EnrichedInstanceIdentifier& identifier,
                                                                         const SearchTarget& target) const;
    void CallHandler(const FindServiceHandle& find_service_handle);
    void RemoveUnsearchedAvailability();

    /// \brief Serializes connection attempts, see the lock order above.
    std::mutex connect_mutex_;
    std::atomic<bool> connected_{false};

    /// \brief Protects searches_ and available_ and serializes the send calls on sd_client_.
    ///
    /// The lock is held while calling a FindServiceHandler (from StartFindService() and from the message_passing
    /// thread). It must stay recursive, so that StartFindService() and StopFindService() can be called from within
    /// the handler without deadlocking.
    std::recursive_mutex mutex_;
    std::unordered_map<FindServiceHandle, Search> searches_;
    /// \brief (service id, instance id) pairs currently reported available by the SD daemon.
    /// Only entries matching at least one search are kept.
    std::set<ServiceInstance> available_;
    /// \brief Connect() is only called under connect_mutex_, all other calls are made under mutex_ after connected_
    ///        became true.
    ///
    ///        Declared last, so that it is destroyed first and stops the message_passing callbacks before the members
    ///        above are destroyed.
    score::someip_sd::SdClient sd_client_;
};

}  // namespace score::mw::com::impl::someip

#endif  // SCORE_MW_COM_IMPL_BINDINGS_SOMEIP_SERVICE_DISCOVERY_CLIENT_H
