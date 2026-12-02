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
#ifndef SCORE_SOMEIP_ROUTING_MODULE_TX_HANDLER_TX_HANDLER_H
#define SCORE_SOMEIP_ROUTING_MODULE_TX_HANDLER_TX_HANDLER_H

#include "score/someip/routing_control_protocol/routing_control_protocol.h"
#include "score/someip/routing_module/lola_mapping/lola_mapping.h"
#include "score/someip/routing_module/routing_manager/i_routing_command_handler.h"
#include "score/someip/routing_module/udp_transport/log.h"
#include "score/someip/routing_module/udp_transport/udp_transport.h"

#include "score/mw/com/types.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string_view>
#include <utility>
#include <vector>

namespace score::someip::routing_module
{

class TxHandler final
{
  public:
    TxHandler() noexcept = default;
    ~TxHandler() noexcept;
    TxHandler(const TxHandler&) = delete;
    TxHandler(TxHandler&&) = delete;
    TxHandler& operator=(const TxHandler&) = delete;
    TxHandler& operator=(TxHandler&&) = delete;

    CommandResult AddLocalService(const routing_control_protocol::Message& command) noexcept;
    CommandResult RemoveLocalService(ServiceInstance service_instance) noexcept;
    CommandResult AddRemoteSubscription(ServiceInstance service_instance,
                                        std::uint16_t event,
                                        Endpoint subscriber) noexcept;
    CommandResult RemoveRemoteSubscription(ServiceInstance service_instance,
                                           std::uint16_t event,
                                           Endpoint subscriber) noexcept;
    void RemoveAll() noexcept;

    void ProcessPendingSamples() noexcept;

    static void OnPayloadReleased(void* context) noexcept;

  private:
    using ServiceKey = std::pair<std::uint16_t, std::uint16_t>;

    static constexpr std::size_t kTxMaxSampleCount{3U};

    enum class LogReason : std::size_t
    {
        kInvalidService,
        kDiscovery,
        kProxy,
        kSample,
        kSend,
        kSkipped,
        kCount,
    };

    struct EndpointLess
    {
        bool operator()(const Endpoint& lhs, const Endpoint& rhs) const noexcept;
    };

    struct SubscribedEvent
    {
        score::mw::com::GenericProxyEvent* event{nullptr};
        std::atomic<bool> pending{true};
    };

    struct ProxyOwner
    {
        std::unique_ptr<score::mw::com::GenericProxy> proxy{};
        std::map<std::uint16_t, SubscribedEvent> events{};

        ~ProxyOwner() noexcept;
    };

    struct SampleLease
    {
        SampleLease(std::shared_ptr<ProxyOwner> proxy_owner, score::mw::com::SamplePtr<void> received_sample) noexcept;

        std::shared_ptr<ProxyOwner> owner;
        score::mw::com::SamplePtr<void> sample;
        std::atomic<std::uint32_t> pending_sends{0U};
    };

    struct SendContext
    {
        someip_payload_release_context release_context{};
        SampleLease* sample{nullptr};
    };

    struct ProvidedEvent
    {
        bool is_field{false};
        SubscribedEvent* subscription{nullptr};
        std::set<Endpoint, EndpointLess> subscribers{};
        std::uint16_t session{0U};
        std::uint64_t skipped{0U};
        std::shared_ptr<SampleLease> last_value{};
    };

    struct ProviderDiscovery
    {
        std::mutex mutex{};
        std::optional<score::mw::com::HandleType> handle{};
        bool changed{false};
    };

    struct LocalService
    {
        std::uint16_t port{0U};
        std::uint8_t major{0U};
        std::shared_ptr<ProviderDiscovery> discovery{};
        std::optional<score::mw::com::FindServiceHandle> find_handle{};
        std::shared_ptr<ProxyOwner> owner{};
        std::map<std::uint16_t, ProvidedEvent> events{};
    };

    std::optional<std::uint64_t> ShouldLog(LogReason reason) noexcept;
    void LogError(LogReason reason, std::string_view message) noexcept;
    void LogWarning(LogReason reason, std::string_view message, std::uint64_t count = 0U) noexcept;
    void StopFindService(LocalService& service) noexcept;
    std::shared_ptr<ProxyOwner> CreateProxyOwner(const ServiceKey& key,
                                                 LocalService& service,
                                                 const score::mw::com::HandleType& handle) noexcept;
    void ConnectAvailableProviders() noexcept;
    void DrainRetiredProxySamples() noexcept;
    void ReclaimCompletedSamples() noexcept;
    void ReclaimRetiredProxies() noexcept;
    void ProcessServiceSamples(const ServiceKey& key, LocalService& service) noexcept;
    void ProcessSample(const ServiceKey& key,
                       LocalService& service,
                       std::uint16_t event_id,
                       ProvidedEvent& event,
                       score::mw::com::SamplePtr<void> sample) noexcept;
    void SendNotification(const ServiceKey& key,
                          LocalService& service,
                          std::uint16_t event_id,
                          ProvidedEvent& event,
                          const std::shared_ptr<SampleLease>& sample,
                          const std::set<Endpoint, EndpointLess>& receivers) noexcept;

    std::map<ServiceKey, LocalService> services_{};
    std::map<ServiceKey, std::shared_ptr<ProxyOwner>> retired_proxies_{};
    std::vector<std::shared_ptr<SampleLease>> in_flight_samples_{};
    std::array<someip_log_limiter, static_cast<std::size_t>(LogReason::kCount)> log_limiters_{};
};

}  // namespace score::someip::routing_module

#endif  // SCORE_SOMEIP_ROUTING_MODULE_TX_HANDLER_TX_HANDLER_H
