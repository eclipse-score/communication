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
#include "score/someip/routing_module/someip_header/someip_message_header.h"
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
#include <string_view>
#include <utility>

#ifndef SOMEIP_TX_MAX_SAMPLE_COUNT
#error "SOMEIP_TX_MAX_SAMPLE_COUNT is set by //score/someip/flags:tx_max_sample_count"
#endif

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

    using HeaderBytes = std::array<std::uint8_t, kSomeipHeaderSize>;

    static constexpr std::size_t kTxMaxSampleCount{SOMEIP_TX_MAX_SAMPLE_COUNT};
    // A larger LoLa subscription aborts the process, here io-sock.
    static_assert((kTxMaxSampleCount >= 1U) && (kTxMaxSampleCount <= 255U),
                  "LoLa supports 1 to 255 samples per subscription");
    // TODO: take the limit from the deployment.
    static constexpr std::size_t kTxMaxSubscriberCount{1U};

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

    struct SendContext
    {
        SendContext() noexcept;

        someip_payload_release_context release_context;
        std::atomic<bool> in_use{false};
    };

    struct SampleLease
    {
        bool IsIdle() const noexcept;
        SendContext* FindFreeSendContext() noexcept;

        score::mw::com::SamplePtr<void> sample{};
        std::array<SendContext, kTxMaxSubscriberCount> sends{};
    };

    struct SubscribedEvent
    {
        SampleLease* FindFreeLease() noexcept;
        /* Returns whether a sample is still held. */
        bool ReleaseIdleSamples(const SampleLease* retained) noexcept;

        score::mw::com::GenericProxyEvent* event{nullptr};
        std::atomic<bool> pending{true};
        std::array<SampleLease, kTxMaxSampleCount> leases{};
    };

    struct ProxyOwner
    {
        std::unique_ptr<score::mw::com::GenericProxy> proxy{};
        std::map<std::uint16_t, SubscribedEvent> events{};

        ~ProxyOwner() noexcept;
    };

    struct RemoteSubscriber
    {
        Endpoint endpoint{};
        bool replay_pending{false};
    };

    struct ProvidedEvent
    {
        bool is_field{false};
        SubscribedEvent* subscription{nullptr};
        std::array<RemoteSubscriber, kTxMaxSubscriberCount> subscribers{};
        std::size_t subscriber_count{0U};
        std::uint16_t session{0U};
        std::uint64_t skipped{0U};
        SampleLease* last_value{nullptr};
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
        someip_transport_socket* socket{nullptr};
        std::uint8_t major{0U};
        std::shared_ptr<ProviderDiscovery> discovery{};
        std::optional<score::mw::com::FindServiceHandle> find_handle{};
        std::unique_ptr<ProxyOwner> owner{};
        std::map<std::uint16_t, ProvidedEvent> events{};
    };

    std::optional<std::uint64_t> ShouldLog(LogReason reason) noexcept;
    void LogError(LogReason reason, std::string_view message) noexcept;
    void LogWarning(LogReason reason, std::string_view message, std::uint64_t count = 0U) noexcept;
    void StopFindService(LocalService& service) noexcept;
    std::unique_ptr<ProxyOwner> CreateProxyOwner(const ServiceKey& key,
                                                 LocalService& service,
                                                 const score::mw::com::HandleType& handle) noexcept;
    void ConnectAvailableProviders() noexcept;
    void DrainRetiredProxySamples() noexcept;
    void ReclaimCompletedSamples() noexcept;
    void ReclaimRetiredProxies() noexcept;
    void ProcessServiceSamples(const ServiceKey& key, LocalService& service) noexcept;
    void ProcessEventSamples(const ServiceKey& key,
                             LocalService& service,
                             std::uint16_t event_id,
                             ProvidedEvent& event) noexcept;
    void ProcessSample(const ServiceKey& key,
                       const LocalService& service,
                       std::uint16_t event_id,
                       ProvidedEvent& event,
                       score::mw::com::SamplePtr<void> sample) noexcept;
    void ForwardSample(const ServiceKey& key,
                       const LocalService& service,
                       std::uint16_t event_id,
                       ProvidedEvent& event,
                       SampleLease& lease) noexcept;
    void ReplayFieldValue(const ServiceKey& key,
                          const LocalService& service,
                          std::uint16_t event_id,
                          ProvidedEvent& event) noexcept;
    std::optional<HeaderBytes> WriteNotificationHeader(const ServiceKey& key,
                                                       const LocalService& service,
                                                       std::uint16_t event_id,
                                                       ProvidedEvent& event,
                                                       std::uint32_t payload_size) noexcept;
    void SendDatagram(const LocalService& service,
                      const Endpoint& receiver,
                      const HeaderBytes& header,
                      const EventSample& sample,
                      SendContext& context) noexcept;

    std::map<ServiceKey, LocalService> services_{};
    std::map<ServiceKey, std::unique_ptr<ProxyOwner>> retired_proxies_{};
    std::array<someip_log_limiter, static_cast<std::size_t>(LogReason::kCount)> log_limiters_{};
};

}  // namespace score::someip::routing_module

#endif  // SCORE_SOMEIP_ROUTING_MODULE_TX_HANDLER_TX_HANDLER_H
