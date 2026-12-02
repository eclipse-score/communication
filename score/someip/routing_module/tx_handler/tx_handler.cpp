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

#include "score/someip/routing_module/someip_header/someip_message_header.h"
#include "score/someip/routing_module/udp_transport/udp_transport.h"

#include "score/mw/log/logging.h"

#include <algorithm>
#include <cerrno>
#include <limits>
#include <new>
#include <string>

namespace score::someip::routing_module
{
namespace
{

namespace com = score::mw::com;

constexpr auto kLogContext{"SRTM"};

}  // namespace

TxHandler::~TxHandler() noexcept
{
    RemoveAll();
}

bool TxHandler::EndpointLess::operator()(const Endpoint& lhs, const Endpoint& rhs) const noexcept
{
    if (lhs.address != rhs.address)
    {
        return lhs.address < rhs.address;
    }
    return lhs.port < rhs.port;
}

TxHandler::ProxyOwner::~ProxyOwner() noexcept
{
    for (auto& entry : events)
    {
        if (entry.second.event != nullptr)
        {
            entry.second.event->Unsubscribe();
        }
    }
}

TxHandler::SampleLease::SampleLease(std::shared_ptr<ProxyOwner> proxy_owner,
                                    score::mw::com::SamplePtr<void> received_sample) noexcept
    : owner{std::move(proxy_owner)}, sample{std::move(received_sample)}
{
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
        score::mw::log::LogError(kLogContext) << message << "suppressed" << suppressed.value();
    }
}

void TxHandler::LogWarning(const LogReason reason, const std::string_view message, const std::uint64_t count) noexcept
{
    const auto suppressed = ShouldLog(reason);
    if (suppressed.has_value())
    {
        score::mw::log::LogWarn(kLogContext) << message << "count" << count << "suppressed" << suppressed.value();
    }
}

CommandResult TxHandler::AddLocalService(const routing_control_protocol::Message& command) noexcept
{
    const ServiceKey key{command.service, command.instance};

    /* Validate that the local port is non-zero and the service is not already registered */
    if ((command.local_port == 0U) || (services_.find(key) != services_.end()))
    {
        LogWarning(LogReason::kInvalidService, "Local service registration rejected");
        return CommandResult::kRejected;
    }

    /* Validate that each field - which is a special type of an event - in the command is also listed in the events */
    for (const std::uint16_t field : command.fields)
    {
        if (std::find(command.events.begin(), command.events.end(), field) == command.events.end())
        {
            LogWarning(LogReason::kInvalidService, "Local service field is not in its event list");
            return CommandResult::kRejected;
        }
    }
    const int open_error = someip_transport_open_udp_socket(command.local_port);
    if (open_error != 0)
    {
        LogError(LogReason::kInvalidService, "Opening the local UDP port failed");
        return CommandResult::kRejected;
    }

    std::string specifier_name = LolaInstanceSpecifier(command.service, command.instance);
    auto specifier = com::InstanceSpecifier::Create(std::move(specifier_name));
    if (!specifier.has_value())
    {
        LogError(LogReason::kDiscovery, "Creating the local LoLa instance specifier failed");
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
                    discovery->handle.emplace(handles.front());
                }
                discovery->changed = true;
            }
            someip_transport_wakeup();
        },
        std::move(specifier).value());
    if (!find.has_value())
    {
        LogError(LogReason::kDiscovery, "Starting local LoLa service discovery failed");
        return CommandResult::kRejected;
    }

    LocalService service{};
    service.port = command.local_port;
    service.major = command.major;
    service.discovery = std::move(discovery);
    service.find_handle.emplace(std::move(find).value());
    for (const std::uint16_t event : command.events)
    {
        const bool is_field = std::find(command.fields.begin(), command.fields.end(), event) != command.fields.end();
        service.events.emplace(event, ProvidedEvent{is_field});
    }
    services_.emplace(key, std::move(service));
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
        retired_proxies_.emplace(key, std::move(service.owner));
    }
    services_.erase(found);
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
    const auto inserted = provided_event->second.subscribers.insert(subscriber);

    /* If the subscription was successfully inserted and the event is a field with a last value, send a notification to
     * the new subscriber */
    if (inserted.second && provided_event->second.is_field && (provided_event->second.last_value != nullptr))
    {
        std::set<Endpoint, EndpointLess> receiver{subscriber};
        SendNotification(service->first,
                         service->second,
                         event,
                         provided_event->second,
                         provided_event->second.last_value,
                         receiver);
    }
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
    provided_event->second.subscribers.erase(subscriber);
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
    auto* const send_context = static_cast<SendContext*>(context);
    const std::uint32_t previous = send_context->sample->pending_sends.fetch_sub(1U, std::memory_order_acq_rel);
    delete send_context;
    if (previous == 1U)
    {
        someip_transport_wakeup();
    }
}

void TxHandler::StopFindService(LocalService& service) noexcept
{
    if (service.find_handle.has_value())
    {
        const auto result = score::mw::com::GenericProxy::StopFindService(service.find_handle.value());
        if (!result.has_value())
        {
            LogError(LogReason::kDiscovery, "Stopping local LoLa service discovery failed");
        }
        service.find_handle.reset();
    }
}

std::shared_ptr<TxHandler::ProxyOwner> TxHandler::CreateProxyOwner(const ServiceKey& key,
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

    auto owner = std::make_shared<ProxyOwner>();
    owner->proxy = std::make_unique<score::mw::com::GenericProxy>(std::move(proxy).value());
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
            owner->events.erase(subscription.first);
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

        auto owner = CreateProxyOwner(service_entry.first, service, handle.value());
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
    in_flight_samples_.erase(std::remove_if(in_flight_samples_.begin(),
                                            in_flight_samples_.end(),
                                            [](const auto& sample) {
                                                return sample->pending_sends.load(std::memory_order_acquire) == 0U;
                                            }),
                             in_flight_samples_.end());
}

void TxHandler::ReclaimRetiredProxies() noexcept
{
    for (auto retired = retired_proxies_.begin(); retired != retired_proxies_.end();)
    {
        if (retired->second.use_count() == 1)
        {
            retired = retired_proxies_.erase(retired);
        }
        else
        {
            ++retired;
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
        SubscribedEvent* const subscription = provided_event.second.subscription;
        if ((subscription == nullptr) || !subscription->pending.exchange(false, std::memory_order_acq_rel))
        {
            continue;
        }
        auto& proxy_event = *subscription->event;
        if (proxy_event.GetSubscriptionState() != score::mw::com::SubscriptionState::kSubscribed)
        {
            continue;
        }

        const std::size_t free_samples = proxy_event.GetFreeSampleCount();
        const std::size_t max_new_samples =
            provided_event.second.is_field && (provided_event.second.last_value != nullptr) ? (kTxMaxSampleCount - 1U)
                                                                                            : kTxMaxSampleCount;
        const std::size_t limit = std::min(free_samples, max_new_samples);
        if (limit == 0U)
        {
            subscription->pending.store(true, std::memory_order_release);
            continue;
        }
        const auto available_result = proxy_event.GetNumNewSamplesAvailable();
        if (!available_result.has_value())
        {
            LogError(LogReason::kSample, "Querying new local LoLa samples failed");
            continue;
        }
        const std::size_t available = available_result.value();
        if (available > limit)
        {
            const auto skipped = static_cast<std::uint64_t>(available - limit);
            const std::uint64_t remaining = std::numeric_limits<std::uint64_t>::max() - provided_event.second.skipped;
            provided_event.second.skipped += std::min(skipped, remaining);
            LogWarning(LogReason::kSkipped, "Older local LoLa samples were skipped", skipped);
        }
        const auto result = proxy_event.GetNewSamples(
            [this, &key, &service, &provided_event](score::mw::com::SamplePtr<void> sample) noexcept {
                ProcessSample(key, service, provided_event.first, provided_event.second, std::move(sample));
            },
            limit);
        if (!result.has_value())
        {
            LogError(LogReason::kSample, "Receiving new local LoLa samples failed");
        }
    }
}

void TxHandler::ProcessSample(const ServiceKey& key,
                              LocalService& service,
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
    auto lease = std::make_shared<SampleLease>(service.owner, std::move(sample));
    if (event.is_field)
    {
        event.last_value = lease;
    }
    SendNotification(key, service, event_id, event, lease, event.subscribers);
}

void TxHandler::SendNotification(const ServiceKey& key,
                                 LocalService& service,
                                 const std::uint16_t event_id,
                                 ProvidedEvent& event,
                                 const std::shared_ptr<SampleLease>& sample,
                                 const std::set<Endpoint, EndpointLess>& receivers) noexcept
{
    const auto* const event_sample = static_cast<const EventSample*>(sample->sample.Get());
    if ((event_sample == nullptr) || (event_sample->size > kMaxPayloadSize) || receivers.empty())
    {
        return;
    }

    event.session = (event.session == std::numeric_limits<std::uint16_t>::max())
                        ? 1U
                        : static_cast<std::uint16_t>(event.session + 1U);
    std::array<std::uint8_t, kSomeipHeaderSize> header{};
    const SomeipMessageHeader message{key.first,
                                      event_id,
                                      0U,
                                      event.session,
                                      kSomeipProtocolVersion,
                                      service.major,
                                      kSomeipNotificationMessageType,
                                      0U,
                                      kSomeipHeaderSize + event_sample->size,
                                      event_sample->size};
    if (!SomeipMessageHeaderWriter::Write(message, header))
    {
        LogError(LogReason::kSend, "Writing a local SOME/IP notification header failed");
        return;
    }

    in_flight_samples_.push_back(sample);
    for (const Endpoint& receiver : receivers)
    {
        auto* const send_context = new (std::nothrow) SendContext{};
        if (send_context == nullptr)
        {
            LogError(LogReason::kSend, "Allocating the TX release context failed");
            continue;
        }
        send_context->sample = sample.get();
        send_context->release_context = someip_payload_release_context{&TxHandler::OnPayloadReleased, send_context};
        sample->pending_sends.fetch_add(1U, std::memory_order_release);
        const int error = someip_transport_send_datagram(service.port,
                                                         receiver.address.data(),
                                                         receiver.port,
                                                         header.data(),
                                                         event_sample->payload.data(),
                                                         event_sample->size,
                                                         &send_context->release_context);
        if (error != 0)
        {
            const auto suppressed = ShouldLog(LogReason::kSend);
            if (suppressed.has_value())
            {
                score::mw::log::LogError(kLogContext)
                    << "Sending a local LoLa sample failed, error" << error << "local port" << service.port
                    << "remote port" << receiver.port << "suppressed" << suppressed.value();
            }
        }
    }
}

}  // namespace score::someip::routing_module
