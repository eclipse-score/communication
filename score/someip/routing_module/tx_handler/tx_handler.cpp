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
#include "score/someip/routing_module/tx_handler/tx_handler.h"

#include "score/someip/routing_module/udp_transport/udp_transport.h"

#include "score/mw/log/logging.h"

#include <algorithm>
#include <cerrno>
#include <limits>
#include <string>

namespace score::someip::routing_module
{
namespace
{

namespace com = score::mw::com;

constexpr auto kLogContext{"SRTM"};

bool SameEndpoint(const Endpoint& lhs, const Endpoint& rhs) noexcept
{
    return (lhs.address == rhs.address) && (lhs.port == rhs.port);
}

}  // namespace

TxHandler::~TxHandler() noexcept
{
    RemoveAll();
}

TxHandler::SendContext::SendContext() noexcept : release_context{&TxHandler::OnPayloadReleased, this, 0U} {}

bool TxHandler::SampleLease::IsIdle() const noexcept
{
    return std::none_of(sends.begin(), sends.end(), [](const SendContext& send) {
        return send.in_use.load(std::memory_order_acquire);
    });
}

TxHandler::SendContext* TxHandler::SampleLease::FindFreeSendContext() noexcept
{
    for (SendContext& send : sends)
    {
        if (!send.in_use.load(std::memory_order_acquire))
        {
            return &send;
        }
    }
    return nullptr;
}

TxHandler::SampleLease* TxHandler::SubscribedEvent::FindFreeLease() noexcept
{
    for (SampleLease& lease : leases)
    {
        if (lease.sample == nullptr)
        {
            return &lease;
        }
    }
    return nullptr;
}

bool TxHandler::SubscribedEvent::ReleaseIdleSamples(const SampleLease* const retained) noexcept
{
    bool holds_sample{false};
    for (SampleLease& lease : leases)
    {
        if ((lease.sample != nullptr) && (&lease != retained) && lease.IsIdle())
        {
            lease.sample = nullptr;
        }
        holds_sample = holds_sample || (lease.sample != nullptr);
    }
    return holds_sample;
}

TxHandler::ProxyOwner::~ProxyOwner() noexcept
{
    for (auto& entry : events)
    {
        for (SampleLease& lease : entry.second.leases)
        {
            lease.sample = nullptr;
        }
        if (entry.second.event != nullptr)
        {
            entry.second.event->Unsubscribe();
        }
    }
}

std::optional<std::uint64_t> TxHandler::ShouldLog(const LogReason reason) noexcept
{
    std::uint64_t suppressed{0U};
    if (someip_log_limiter_check(&log_limiters_.at(static_cast<std::size_t>(reason)), &suppressed) != 0)
    {
        return suppressed;
    }
    return std::nullopt;
}

void TxHandler::LogError(const LogReason reason, const std::string_view message) noexcept
{
    const auto suppressed = ShouldLog(reason);
    if (suppressed.has_value())
    {
        score::mw::log::LogError(kLogContext) << message << "suppressed" << *suppressed;
    }
}

void TxHandler::LogWarning(const LogReason reason, const std::string_view message, const std::uint64_t count) noexcept
{
    const auto suppressed = ShouldLog(reason);
    if (suppressed.has_value())
    {
        score::mw::log::LogWarn(kLogContext) << message << "count" << count << "suppressed" << *suppressed;
    }
}

CommandResult TxHandler::AddLocalService(const routing_control_protocol::Message& command) noexcept
{
    const ServiceKey key{command.service, command.instance};
    const auto log_error = [&command](const std::string_view message) noexcept {
        score::mw::log::LogError(kLogContext) << message << "service" << score::mw::log::LogHex16{command.service}
                                              << "instance" << score::mw::log::LogHex16{command.instance};
    };
    const auto log_warning = [&command](const std::string_view message) noexcept {
        score::mw::log::LogWarn(kLogContext) << message << "service" << score::mw::log::LogHex16{command.service}
                                             << "instance" << score::mw::log::LogHex16{command.instance};
    };

    if (command.local_port == 0U)
    {
        log_warning("Local service registration rejected for zero local port");
        return CommandResult::kRejected;
    }

    if (services_.find(key) != services_.end())
    {
        log_warning("Local service already registered");
        return CommandResult::kRejected;
    }

    /* Validate that each field - which is a special type of an event - in the command is also listed in the events */
    for (const std::uint16_t field : command.fields)
    {
        if (std::find(command.events.begin(), command.events.end(), field) == command.events.end())
        {
            log_warning("Local service field is not in its event list");
            return CommandResult::kRejected;
        }
    }
    someip_transport_socket* socket{nullptr};
    const int open_error = someip_transport_open_udp_socket(command.local_port, &socket);
    if ((open_error != 0) || (socket == nullptr))
    {
        log_error("Opening the local UDP port failed");
        return CommandResult::kRejected;
    }

    std::string specifier_name = LolaInstanceSpecifier(command.service, command.instance);
    auto specifier = com::InstanceSpecifier::Create(std::move(specifier_name));
    if (!specifier.has_value())
    {
        log_error("Creating the local LoLa instance specifier failed");
        return CommandResult::kRejected;
    }

    auto discovery = std::make_shared<ProviderDiscovery>();
    auto find = com::GenericProxy::StartFindService(
        [discovery](com::ServiceHandleContainer<com::HandleType> handles, com::FindServiceHandle) noexcept {
            {
                const std::lock_guard<std::mutex> lock{discovery->mutex};
                discovery->handle.reset();
                if (!handles.empty())
                {
                    static_cast<void>(discovery->handle.emplace(handles.front()));
                }
                discovery->changed = true;
            }
            someip_transport_wakeup();
        },
        std::move(*specifier));
    if (!find.has_value())
    {
        log_error("Starting local LoLa service discovery failed");
        return CommandResult::kRejected;
    }

    LocalService service{};
    service.port = command.local_port;
    service.socket = socket;
    service.major = command.major;
    service.discovery = std::move(discovery);
    static_cast<void>(service.find_handle.emplace(std::move(*find)));
    for (const std::uint16_t event : command.events)
    {
        const bool is_field = std::find(command.fields.begin(), command.fields.end(), event) != command.fields.end();
        static_cast<void>(service.events.emplace(event, ProvidedEvent{is_field}));
    }
    static_cast<void>(services_.emplace(key, std::move(service)));
    score::mw::log::LogInfo(kLogContext) << "Registered local service" << score::mw::log::LogHex16{command.service}
                                         << "instance" << score::mw::log::LogHex16{command.instance};
    return CommandResult::kApplied;
}

CommandResult TxHandler::RemoveLocalService(const ServiceInstance service_instance) noexcept
{
    const ServiceKey key{service_instance.service, service_instance.instance};
    const auto found = services_.find(key);
    if (found == services_.end())
    {
        return CommandResult::kRejected;
    }

    LocalService& service = found->second;
    StopFindService(service);
    if (service.owner != nullptr)
    {
        static_cast<void>(retired_proxies_.emplace(key, std::move(service.owner)));
    }
    static_cast<void>(services_.erase(found));
    score::mw::log::LogInfo(kLogContext) << "Removed local service"
                                         << score::mw::log::LogHex16{service_instance.service} << "instance"
                                         << score::mw::log::LogHex16{service_instance.instance};
    return CommandResult::kApplied;
}

CommandResult TxHandler::AddRemoteSubscription(const ServiceInstance service_instance,
                                               const std::uint16_t event,
                                               const Endpoint subscriber) noexcept
{
    const auto service = services_.find(ServiceKey{service_instance.service, service_instance.instance});
    if ((service == services_.end()) || (subscriber.port == 0U))
    {
        return CommandResult::kRejected;
    }
    const auto provided_event = service->second.events.find(event);
    if (provided_event == service->second.events.end())
    {
        return CommandResult::kRejected;
    }
    ProvidedEvent& provided = provided_event->second;
    for (std::size_t index = 0U; index < provided.subscriber_count; ++index)
    {
        if (SameEndpoint(provided.subscribers.at(index).endpoint, subscriber))
        {
            return CommandResult::kApplied;
        }
    }
    if (provided.subscriber_count >= kTxMaxSubscriberCount)
    {
        return CommandResult::kRejected;
    }
    provided.subscribers.at(provided.subscriber_count) =
        RemoteSubscriber{subscriber, provided.is_field && (provided.last_value != nullptr)};
    ++provided.subscriber_count;
    ReplayFieldValue(service->first, service->second, event, provided);
    return CommandResult::kApplied;
}

CommandResult TxHandler::RemoveRemoteSubscription(const ServiceInstance service_instance,
                                                  const std::uint16_t event,
                                                  const Endpoint subscriber) noexcept
{
    const auto service = services_.find(ServiceKey{service_instance.service, service_instance.instance});
    if (service == services_.end())
    {
        return CommandResult::kRejected;
    }
    const auto provided_event = service->second.events.find(event);
    if (provided_event == service->second.events.end())
    {
        return CommandResult::kRejected;
    }
    ProvidedEvent& provided = provided_event->second;
    for (std::size_t index = 0U; index < provided.subscriber_count; ++index)
    {
        if (SameEndpoint(provided.subscribers.at(index).endpoint, subscriber))
        {
            --provided.subscriber_count;
            provided.subscribers.at(index) = provided.subscribers.at(provided.subscriber_count);
            provided.subscribers.at(provided.subscriber_count) = RemoteSubscriber{};
            break;
        }
    }
    return CommandResult::kApplied;
}

void TxHandler::RemoveAll() noexcept
{
    while (!services_.empty())
    {
        const ServiceKey key = services_.begin()->first;
        static_cast<void>(RemoveLocalService(ServiceInstance{key.first, key.second}));
    }
}

void TxHandler::ProcessPendingSamples() noexcept
{
    ReclaimCompletedSamples();
    DrainRetiredProxySamples();
    ReclaimRetiredProxies();
    ConnectAvailableProviders();
    for (auto& service : services_)
    {
        ProcessServiceSamples(service.first, service.second);
    }
}

void TxHandler::OnPayloadReleased(void* const context) noexcept
{
    static_cast<SendContext*>(context)->in_use.store(false, std::memory_order_release);
    someip_transport_wakeup();
}

void TxHandler::StopFindService(LocalService& service) noexcept
{
    if (service.find_handle.has_value())
    {
        const auto result = score::mw::com::GenericProxy::StopFindService(*service.find_handle);
        if (!result.has_value())
        {
            LogError(LogReason::kDiscovery, "Stopping local LoLa service discovery failed");
        }
        service.find_handle.reset();
    }
}

std::unique_ptr<TxHandler::ProxyOwner> TxHandler::CreateProxyOwner(const ServiceKey& key,
                                                                   LocalService& service,
                                                                   const score::mw::com::HandleType& handle) noexcept
{
    const auto name = LolaInstanceSpecifier(key.first, key.second);
    auto proxy = score::mw::com::GenericProxy::Create(handle);
    if (!proxy.has_value())
    {
        LogError(LogReason::kProxy, "Creating the local LoLa proxy failed");
        return nullptr;
    }

    auto owner = std::make_unique<ProxyOwner>();
    owner->proxy = std::make_unique<score::mw::com::GenericProxy>(std::move(*proxy));
    auto proxy_events = owner->proxy->GetEvents();
    for (auto& provided_event : service.events)
    {
        const std::string event_name = LolaEventName(provided_event.first);
        const auto proxy_event = proxy_events.find(event_name);
        if (proxy_event == proxy_events.end())
        {
            LogWarning(LogReason::kProxy, "Local LoLa service has no configured SOME/IP event");
            continue;
        }

        auto& event = proxy_event->second;
        const auto size = event.GetDataTypeSizeInfo();
        if (event.HasSerializedFormat() || (size.Size() != sizeof(EventSample)) ||
            (size.Alignment() != alignof(EventSample)))
        {
            LogError(LogReason::kSample, "Local LoLa event sample type does not match the SOME/IP event sample");
            continue;
        }
        if (!event.Subscribe(kTxMaxSampleCount).has_value())
        {
            LogError(LogReason::kProxy, "Subscribing to the local LoLa event failed");
            continue;
        }

        auto subscription = owner->events.try_emplace(provided_event.first);
        subscription.first->second.event = &event;
        SubscribedEvent* const pending_event = &subscription.first->second;
        const auto receive_handler = event.SetReceiveHandler([pending_event]() noexcept {
            pending_event->pending.store(true, std::memory_order_release);
            someip_transport_wakeup();
        });
        if (!receive_handler.has_value())
        {
            event.Unsubscribe();
            static_cast<void>(owner->events.erase(subscription.first));
            LogError(LogReason::kProxy, "Setting the LoLa receive handler failed");
            continue;
        }
        provided_event.second.subscription = pending_event;
    }

    return owner;
}

void TxHandler::ConnectAvailableProviders() noexcept
{
    for (auto& service_entry : services_)
    {
        LocalService& service = service_entry.second;
        if (service.owner != nullptr)
        {
            continue;
        }
        const auto retired = retired_proxies_.find(service_entry.first);
        if (retired != retired_proxies_.end())
        {
            continue;
        }

        std::optional<score::mw::com::HandleType> handle{};
        {
            const std::lock_guard<std::mutex> lock{service.discovery->mutex};
            if (!service.discovery->changed)
            {
                continue;
            }
            service.discovery->changed = false;
            handle = service.discovery->handle;
        }
        if (!handle.has_value())
        {
            continue;
        }

        auto owner = CreateProxyOwner(service_entry.first, service, *handle);
        if (owner == nullptr)
        {
            continue;
        }
        service.owner = std::move(owner);
        StopFindService(service);
        score::mw::log::LogInfo(kLogContext) << "Connected local LoLa provider";
    }
}

void TxHandler::DrainRetiredProxySamples() noexcept
{
    for (auto& retired_service : retired_proxies_)
    {
        for (auto& subscribed : retired_service.second->events)
        {
            auto& event = *subscribed.second.event;
            if (event.GetSubscriptionState() != score::mw::com::SubscriptionState::kSubscribed)
            {
                continue;
            }
            const std::size_t available = event.GetFreeSampleCount();
            if (available == 0U)
            {
                continue;
            }
            const auto result = event.GetNewSamples([](score::mw::com::SamplePtr<void>) noexcept {}, available);
            if (!result.has_value())
            {
                LogError(LogReason::kSample, "Draining samples from a removed local provider failed");
            }
        }
    }
}

void TxHandler::ReclaimCompletedSamples() noexcept
{
    for (auto& service : services_)
    {
        for (auto& provided_event : service.second.events)
        {
            if (provided_event.second.subscription != nullptr)
            {
                static_cast<void>(
                    provided_event.second.subscription->ReleaseIdleSamples(provided_event.second.last_value));
            }
        }
    }
}

void TxHandler::ReclaimRetiredProxies() noexcept
{
    for (auto retired = retired_proxies_.begin(); retired != retired_proxies_.end();)
    {
        bool holds_sample{false};
        for (auto& subscribed : retired->second->events)
        {
            holds_sample = subscribed.second.ReleaseIdleSamples(nullptr) || holds_sample;
        }
        if (holds_sample)
        {
            ++retired;
        }
        else
        {
            retired = retired_proxies_.erase(retired);
        }
    }
}

void TxHandler::ProcessServiceSamples(const ServiceKey& key, LocalService& service) noexcept
{
    if (service.owner == nullptr)
    {
        return;
    }
    for (auto& provided_event : service.events)
    {
        ProcessEventSamples(key, service, provided_event.first, provided_event.second);
        ReplayFieldValue(key, service, provided_event.first, provided_event.second);
    }
}

void TxHandler::ProcessEventSamples(const ServiceKey& key,
                                    LocalService& service,
                                    const std::uint16_t event_id,
                                    ProvidedEvent& event) noexcept
{
    SubscribedEvent* const subscription = event.subscription;
    if ((subscription == nullptr) || !subscription->pending.exchange(false, std::memory_order_acq_rel))
    {
        return;
    }
    auto& proxy_event = *subscription->event;
    if (proxy_event.GetSubscriptionState() != score::mw::com::SubscriptionState::kSubscribed)
    {
        return;
    }

    const std::size_t free_samples = proxy_event.GetFreeSampleCount();
    const std::size_t max_new_samples =
        (event.is_field && (event.last_value != nullptr)) ? (kTxMaxSampleCount - 1U) : kTxMaxSampleCount;
    const std::size_t limit = std::min(free_samples, max_new_samples);
    if (limit == 0U)
    {
        subscription->pending.store(true, std::memory_order_release);
        return;
    }
    const auto available_result = proxy_event.GetNumNewSamplesAvailable();
    if (!available_result.has_value())
    {
        LogError(LogReason::kSample, "Querying new local LoLa samples failed");
        return;
    }
    const std::size_t available = *available_result;
    if (available > limit)
    {
        const auto skipped = static_cast<std::uint64_t>(available - limit);
        const std::uint64_t remaining = std::numeric_limits<std::uint64_t>::max() - event.skipped;
        event.skipped += std::min(skipped, remaining);
        LogWarning(LogReason::kSkipped, "Older local LoLa samples were skipped", skipped);
    }
    const auto result = proxy_event.GetNewSamples(
        [this, &key, &service, event_id, &event](score::mw::com::SamplePtr<void> sample) noexcept {
            ProcessSample(key, service, event_id, event, std::move(sample));
        },
        limit);
    if (!result.has_value())
    {
        LogError(LogReason::kSample, "Receiving new local LoLa samples failed");
    }
}

void TxHandler::ProcessSample(const ServiceKey& key,
                              const LocalService& service,
                              const std::uint16_t event_id,
                              ProvidedEvent& event,
                              score::mw::com::SamplePtr<void> sample) noexcept
{
    const auto* const event_sample = static_cast<const EventSample*>(sample.Get());
    if ((event_sample == nullptr) || (event_sample->size > kMaxPayloadSize))
    {
        LogError(LogReason::kSample, "Local LoLa sample has an invalid payload size");
        return;
    }
    SampleLease* const lease = event.subscription->FindFreeLease();
    if (lease == nullptr)
    {
        LogError(LogReason::kSample, "No free TX sample lease");
        return;
    }
    lease->sample = std::move(sample);
    if (event.is_field)
    {
        event.last_value = lease;
    }
    ForwardSample(key, service, event_id, event, *lease);
    static_cast<void>(event.subscription->ReleaseIdleSamples(event.last_value));
}

void TxHandler::ForwardSample(const ServiceKey& key,
                              const LocalService& service,
                              const std::uint16_t event_id,
                              ProvidedEvent& event,
                              SampleLease& lease) noexcept
{
    if (event.subscriber_count == 0U)
    {
        return;
    }
    const auto& event_sample = *static_cast<const EventSample*>(lease.sample.Get());
    const auto header = WriteNotificationHeader(key, service, event_id, event, event_sample.size);
    if (!header.has_value())
    {
        return;
    }
    for (std::size_t index = 0U; index < event.subscriber_count; ++index)
    {
        RemoteSubscriber& subscriber = event.subscribers.at(index);
        subscriber.replay_pending = false;
        SendContext* const context = lease.FindFreeSendContext();
        if (context == nullptr)
        {
            LogError(LogReason::kSend, "No free TX send context");
            continue;
        }
        SendDatagram(service, subscriber.endpoint, *header, event_sample, *context);
    }
}

void TxHandler::ReplayFieldValue(const ServiceKey& key,
                                 const LocalService& service,
                                 const std::uint16_t event_id,
                                 ProvidedEvent& event) noexcept
{
    if (event.last_value == nullptr)
    {
        return;
    }
    SampleLease& lease = *event.last_value;
    const auto& event_sample = *static_cast<const EventSample*>(lease.sample.Get());
    for (std::size_t index = 0U; index < event.subscriber_count; ++index)
    {
        RemoteSubscriber& subscriber = event.subscribers.at(index);
        if (!subscriber.replay_pending)
        {
            continue;
        }
        /* Retried when a release of the cached sample wakes the data-path thread. */
        SendContext* const context = lease.FindFreeSendContext();
        if (context == nullptr)
        {
            return;
        }
        subscriber.replay_pending = false;
        const auto header = WriteNotificationHeader(key, service, event_id, event, event_sample.size);
        if (header.has_value())
        {
            SendDatagram(service, subscriber.endpoint, *header, event_sample, *context);
        }
    }
}

std::optional<TxHandler::HeaderBytes> TxHandler::WriteNotificationHeader(const ServiceKey& key,
                                                                         const LocalService& service,
                                                                         const std::uint16_t event_id,
                                                                         ProvidedEvent& event,
                                                                         const std::uint32_t payload_size) noexcept
{
    event.session = (event.session == std::numeric_limits<std::uint16_t>::max())
                        ? static_cast<std::uint16_t>(1U)
                        : static_cast<std::uint16_t>(event.session + 1U);
    HeaderBytes header{};
    const SomeipMessageHeader message{key.first,
                                      event_id,
                                      0U,
                                      event.session,
                                      kSomeipProtocolVersion,
                                      service.major,
                                      kSomeipNotificationMessageType,
                                      0U,
                                      kSomeipHeaderSize + payload_size,
                                      payload_size};
    if (!SomeipMessageHeaderWriter::Write(message, header))
    {
        LogError(LogReason::kSend, "Writing a local SOME/IP notification header failed");
        return std::nullopt;
    }
    return header;
}

void TxHandler::SendDatagram(const LocalService& service,
                             const Endpoint& receiver,
                             const HeaderBytes& header,
                             const EventSample& sample,
                             SendContext& context) noexcept
{
    context.in_use.store(true, std::memory_order_relaxed);
    const int error = someip_transport_send_datagram(service.socket,
                                                     receiver.address.data(),
                                                     receiver.port,
                                                     header.data(),
                                                     sample.payload.data(),
                                                     sample.size,
                                                     &context.release_context);
    if (error != 0)
    {
        const auto suppressed = ShouldLog(LogReason::kSend);
        if (suppressed.has_value())
        {
            score::mw::log::LogError(kLogContext)
                << "Sending a local LoLa sample failed, error" << error << "local port" << service.port << "remote port"
                << receiver.port << "suppressed" << *suppressed;
        }
    }
}

}  // namespace score::someip::routing_module
