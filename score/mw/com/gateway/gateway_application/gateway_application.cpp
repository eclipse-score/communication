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
 *******************************************************************************/

#include "score/mw/com/gateway/gateway_application/gateway_application.h"

#include "score/language/safecpp/scoped_function/move_only_scoped_function.h"

#include "score/mw/com/gateway/gateway_application/gateway_error.h"
#include "score/mw/com/gateway/transport_layer/transport_factory.h"
#include "score/mw/log/logging.h"
#include <score/assert.hpp>

#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace score::mw::com::gateway
{

namespace
{
// Subscribe with 1 sample — the gateway just needs notification that data changed,
// actual data is read directly from shared memory by the consumer.
constexpr std::size_t kGatewaySubscribeSamples = 1U;

}  // namespace

GatewayApplication::~GatewayApplication()
{
    // Shutdown the transport BEFORE expiring the scope. Scope::Expire() blocks until all
    // in-flight scoped callbacks complete. A subscription-change callback may be executing
    // SendRequest (waiting for an ACK). Shutting down the transport first sets
    // is_connected_ = false, which unblocks any pending SendRequest immediately.
    // Without this ordering, Expire() deadlocks: it waits for the callback, but the
    // callback waits for Shutdown() (which would set is_connected_ = false) that is
    // sequenced after Expire().
    if (transport_layer_)
    {
        transport_layer_->Shutdown();
    }
    scope_.Expire();
    find_handles_.clear();
    for (auto& [specifier, skeleton] : skeletons_)
    {
        skeleton.StopOfferService();
    }
    skeletons_.clear();
    proxies_.clear();
}

score::Result<void> GatewayApplication::Setup()
{
    if (!transport_layer_)
    {
        transport_layer_ = TransportFactory::Create(
            *this, app_configuration_.GetTransportLayerId(), app_configuration_.GetTransportConfigPath());
    }
    return transport_layer_->Setup();
}

score::Result<void> GatewayApplication::Start()
{
    return StartServiceDiscovery();
}

bool GatewayApplication::IsServiceInstanceAccepted(std::string_view service_instance_str) const
{
    const auto received_services = app_configuration_.GetReceivedServices();
    return std::any_of(received_services.cbegin(),
                       received_services.cend(),
                       [service_instance_str](const std::string& expected_service) {
                           return expected_service == service_instance_str;
                       });
}

score::Result<void> GatewayApplication::StartServiceDiscovery()
{
    const auto& forwarded_services = app_configuration_.GetForwardedServices();

    for (const auto& service_str : forwarded_services)
    {
        const auto specifier_result = score::mw::com::InstanceSpecifier::Create(std::string{service_str});
        if (!specifier_result.has_value())
        {
            score::mw::log::LogError() << "GatewayApplication: Invalid instance specifier: " << service_str;
            continue;
        }

        auto scoped_find_callback = std::make_shared<FindCallbackScopedCb>(
            scope_,
            [this, specifier = std::string(service_str)](
                score::mw::com::ServiceHandleContainer<score::mw::com::HandleType> handles,
                score::mw::com::FindServiceHandle /*find_handle*/) {
                OnServiceAvailabilityChanged(specifier, std::move(handles));
            });

        auto find_result = score::mw::com::GenericProxy::StartFindService(
            [scoped_find_callback](score::mw::com::ServiceHandleContainer<score::mw::com::HandleType> handles,
                                   score::mw::com::FindServiceHandle find_handle) {
                (*scoped_find_callback)(std::move(handles), find_handle);
            },
            std::move(specifier_result).value());

        if (!find_result.has_value())
        {
            score::mw::log::LogError() << "GatewayApplication: Failed to start service discovery for " << service_str;
            continue;
        }

        find_handles_.push_back(std::move(find_result).value());
        score::mw::log::LogInfo() << "GatewayApplication: Started service discovery for " << service_str;
    }

    return {};
}

void GatewayApplication::OnServiceAvailabilityChanged(const std::string& specifier_str,
                                                      std::vector<score::mw::com::HandleType> handles)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (handles.empty())
    {
        score::mw::log::LogInfo() << "GatewayApplication: Service disappeared: " << specifier_str;
        available_services_.erase(specifier_str);
        OnServiceUnavailable(specifier_str);
        return;
    }

    if (proxies_.count(specifier_str) > 0U)
    {
        // Proxy kept alive from a previous cycle (see OnServiceUnavailable). Re-propagate so
        // the remote gateway recreates its skeleton.
        score::mw::log::LogInfo() << "GatewayApplication: Service re-found, re-propagating: " << specifier_str;
        available_services_.insert(specifier_str);
        PropagateService(specifier_str);
        return;
    }

    score::mw::log::LogInfo() << "GatewayApplication: Service found: " << specifier_str;

    auto proxy_result = score::mw::com::GenericProxy::Create(std::move(handles.front()));
    if (!proxy_result.has_value())
    {
        score::mw::log::LogError() << "GatewayApplication: Failed to create proxy for " << specifier_str;
        return;
    }

    proxies_.emplace(specifier_str, std::move(proxy_result).value());
    available_services_.insert(specifier_str);
    PropagateService(specifier_str);
}

void GatewayApplication::OnServiceUnavailable(const std::string& specifier_str)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    const auto it = proxies_.find(specifier_str);

    SCORE_LANGUAGE_FUTURECPP_ASSERT_PRD_MESSAGE(it != proxies_.cend(),
                                                "GatewayApplication: Service unavailable but proxy not found");

    score::mw::log::LogInfo() << "GatewayApplication: Service no longer available: " << specifier_str;

    auto specifier_result = score::mw::com::InstanceSpecifier::Create(std::string{specifier_str});
    if (specifier_result.has_value())
    {
        auto result = transport_layer_->StopOfferService(std::move(specifier_result).value());
        if (!result.has_value())
        {
            score::mw::log::LogWarn() << "GatewayApplication: Failed to forward StopOfferService for " << specifier_str;
        }
    }

    // Note: Do NOT erase the proxy. For MemorySharing gateways the proxy instance holds the
    //  service_usage_marker_file lock, which prevents SHM object unlinking while remote
    //  proxies on the destination domain may still be accessing the shared memory.
}

void GatewayApplication::PropagateService(const std::string& specifier_str)
{
    const auto proxy_it = proxies_.find(specifier_str);

    SCORE_LANGUAGE_FUTURECPP_ASSERT_PRD_MESSAGE(proxy_it != proxies_.cend(),
                                                "GatewayApplication: Proxy not found in PropagateService");

    auto specifier_result = score::mw::com::InstanceSpecifier::Create(std::string{specifier_str});
    if (!specifier_result.has_value())
    {
        score::mw::log::LogError() << "GatewayApplication: Invalid instance specifier: " << specifier_str;
        return;
    }

    std::vector<score::mw::com::EventInfo> elements{};
    const auto& event_map = proxy_it->second.GetEvents();
    for (const auto& [event_name, event] : std::as_const(event_map))
    {
        const auto sample_size_info = event.GetDataTypeSizeInfo();
        elements.push_back(score::mw::com::impl::EventInfo{
            event_name, score::mw::com::impl::DataTypeMetaInfo{sample_size_info.Size(), sample_size_info.Alignment()}});
    }

    auto provide_result = transport_layer_->ProvideService(std::move(specifier_result).value(), std::move(elements));
    if (!provide_result.has_value())
    {
        score::mw::log::LogError() << "GatewayApplication: ProvideService failed for " << specifier_str
                                   << ", will retry on reconnect or next discovery";
        // Keep the proxy: PropagateService gets retried either when the remote gateway (re-)connects (see
        // OnRemoteGatewayConnected) or when the service instance gets found again.
        return;
    }

    score::mw::log::LogInfo() << "GatewayApplication: Propagated service " << specifier_str;
}

void GatewayApplication::OnRemoteGatewayConnected()
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    // The remote gateway may have been restarted and lost its skeletons. Since the local service discovery won't
    // report our (unchanged) local services again, we have to re-propagate them explicitly.
    for (const auto& specifier_str : available_services_)
    {
        score::mw::log::LogInfo() << "GatewayApplication: Remote gateway connected, re-propagating: " << specifier_str;
        PropagateService(specifier_str);
    }
}

void GatewayApplication::RegisterEventReceiveHandlerCallback(score::mw::com::GenericSkeleton& skeleton,
                                                             const std::string& specifier_str,
                                                             const std::string& event_name)
{
    using NotificationCallback = safecpp::MoveOnlyScopedFunction<void(bool)>;
    auto scoped_callback = std::make_shared<NotificationCallback>(
        scope_, [this, specifier = specifier_str, event = event_name](bool has_subscribers) {
            OnSubscriptionStateChanged(specifier, event, has_subscribers);
        });

    auto event_map = skeleton.GetEvents();
    auto event_it = event_map.find(event_name);
    if (event_it == event_map.cend())
    {
        score::mw::log::LogError() << "GatewayApplication: Event " << event_name << " not found in skeleton for "
                                   << specifier_str;
        return;
    }

    auto result = event_it->second.SetReceiveHandlerRegistrationChangedHandler([scoped_callback](bool has_subscribers) {
        (*scoped_callback)(has_subscribers);
    });

    if (!result.has_value())
    {
        score::mw::log::LogError() << "GatewayApplication: Failed to set subscription callback for " << event_name
                                   << " of " << specifier_str;
    }
}

void GatewayApplication::OnSubscriptionStateChanged(const std::string& specifier_str,
                                                    const std::string& event_name,
                                                    bool has_subscribers)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    const auto specifier_result = score::mw::com::InstanceSpecifier::Create(std::string{specifier_str});
    if (!specifier_result.has_value())
    {
        score::mw::log::LogError() << "GatewayApplication: Invalid instance specifier in subscription callback: "
                                   << specifier_str;
        return;
    }

    auto& active_events = active_event_subscriptions_[specifier_str];

    if (has_subscribers)
    {
        if (!active_events.insert(event_name).second)
        {
            // Already registered — LoLa fires this callback more than once during the
            // PrepareOffer/PrepareStopOffer/PrepareOffer SHM resize cycle. Deduplicate.
            score::mw::log::LogDebug() << "GatewayApplication: Duplicate subscription callback for " << event_name
                                       << " of " << specifier_str << ", skipping";
            return;
        }

        score::mw::log::LogInfo() << "GatewayApplication: Consumer subscribed to " << event_name << " of "
                                  << specifier_str << ", registering for updates at source gateway";

        auto result = transport_layer_->RegisterUpdateNotification(
            std::move(specifier_result).value(), impl::ServiceElementType::EVENT, std::string{event_name});
        if (!result.has_value())
        {
            score::mw::log::LogError() << "GatewayApplication: Failed to register for updates: " << event_name << " of "
                                       << specifier_str;
        }
    }
    else
    {
        if (active_events.erase(event_name) == 0U)
        {
            return;
        }

        score::mw::log::LogInfo() << "GatewayApplication: All consumers unsubscribed from " << event_name << " of "
                                  << specifier_str << ", unregistering from updates at source gateway";

        auto result = transport_layer_->UnregisterUpdateNotification(
            std::move(specifier_result).value(), impl::ServiceElementType::EVENT, std::string{event_name});
        if (!result.has_value())
        {
            score::mw::log::LogError() << "GatewayApplication: Failed to unregister from updates: " << event_name
                                       << " of " << specifier_str;
        }
    }
}

void GatewayApplication::ReRegisterActiveEventSubscriptions(const std::string& specifier_str)
{
    const auto sub_it = active_event_subscriptions_.find(specifier_str);
    if (sub_it == active_event_subscriptions_.end() || sub_it->second.empty())
    {
        score::mw::log::LogInfo() << "GatewayApplication: No active event subscriptions to re-register for "
                                  << specifier_str;
        return;
    }

    for (const auto& event_name : sub_it->second)
    {
        auto specifier_result = score::mw::com::InstanceSpecifier::Create(std::string{specifier_str});
        if (!specifier_result.has_value())
        {
            continue;
        }

        score::mw::log::LogInfo() << "GatewayApplication: Re-registering subscription for " << event_name << " of "
                                  << specifier_str;

        auto result = transport_layer_->RegisterUpdateNotification(
            std::move(specifier_result).value(), impl::ServiceElementType::EVENT, std::string{event_name});
        if (!result.has_value())
        {
            score::mw::log::LogError() << "GatewayApplication: Failed to re-register for updates: " << event_name
                                       << " of " << specifier_str;
        }
    }
}

void GatewayApplication::UnregisterStaleUpdateNotification(
    const score::mw::com::InstanceSpecifier& service_instance_specifier,
    const std::string& specifier_str,
    impl::ServiceElementType element_type,
    const std::string& element_name)
{
    const auto sub_it = active_event_subscriptions_.find(specifier_str);
    if ((sub_it != active_event_subscriptions_.cend()) && (sub_it->second.count(element_name) > 0U))
    {
        return;
    }

    score::mw::log::LogInfo() << "GatewayApplication: Received update for " << element_name << " of " << specifier_str
                              << " without active local subscription, unregistering at source gateway";

    auto result =
        transport_layer_->UnregisterUpdateNotification(service_instance_specifier, element_type, element_name);
    if (!result.has_value())
    {
        // Not critical: the next stale update triggers another attempt.
        score::mw::log::LogWarn() << "GatewayApplication: Failed to unregister stale update notification for "
                                  << element_name << " of " << specifier_str;
    }
}

score::Result<void> GatewayApplication::ProvideService(score::mw::com::InstanceSpecifier service_instance_specifier,
                                                       std::vector<score::mw::com::EventInfo> service_elements)
{
    if (!IsServiceInstanceAccepted(service_instance_specifier.ToString()))
    {
        score::mw::log::LogWarn()
            << "GatewayApplication: Received request to provide a service instance locally, which has not "
               "been whitelisted in the configuration under <expected-received-services>: "
            << service_instance_specifier;
        return MakeUnexpected(GatewayErrorc::kNonWhitelistedService);
    }
    // transparent hashing/key-equal is only there in C++20 for std::unordered_map::find ... so we have to create
    // a std::string from the specifiers string_view 1st ... but it is just a PoC right now ;)
    auto service_instance_specifier_str = std::string(service_instance_specifier.ToString());
    auto existing_it = skeletons_.find(service_instance_specifier_str);
    if (existing_it != skeletons_.end())
    {
        // A skeleton for this specifier already exists. Since StopOfferService() below always erases the skeleton,
        // it is still offered: this is a re-propagation after a connection loss or a source gateway restart (see
        // OnRemoteGatewayConnected()), not a restart of the service. Reuse it: creating a new one here would do
        // placement-new on the SHM EventSubscriptionControl while the still-offered skeleton's local consumer proxy
        // holds an active subscription — a fatal Unsubscribe assertion crash at shutdown. OfferSkeletonIfNotOffered()
        // makes sure the already offered skeleton is not offered a second time. Re-register event subscriptions so
        // the (re-started) source gateway knows which events have active consumers.
        score::mw::log::LogInfo() << "GatewayApplication: Reusing existing skeleton for " << service_instance_specifier;

        auto offer_result = OfferSkeletonIfNotOffered(service_instance_specifier_str, existing_it->second);
        if (!offer_result.has_value())
        {
            score::mw::log::LogWarn() << "GatewayApplication: OfferService on reused skeleton returned error for "
                                      << service_instance_specifier;
        }

        ReRegisterActiveEventSubscriptions(service_instance_specifier_str);
        return {};
    }

    score::mw::com::GenericSkeletonServiceElementInfo skeleton_info;
    skeleton_info.events = service_elements;
    auto skeleton_result = score::mw::com::GenericSkeleton::Create(service_instance_specifier, skeleton_info);
    if (!skeleton_result.has_value())
    {
        score::mw::log::LogError() << "GatewayApplication: Failed to create skeleton for "
                                   << service_instance_specifier;
        return MakeUnexpected(GatewayErrorc::kSkeletonCreationFailed);
    }

    skeletons_.emplace(service_instance_specifier_str, std::move(skeleton_result).value());

    // Register per-event receive handler registration callbacks. When a local consumer/proxy registers an
    // event-receive-handler for an event at the skeleton, the callback we register here, forwards a
    // RegisterUpdateNotification to the source gateway, which then registers an event-receive-handler at the actual
    // proxy event and begins forwarding update notifications back to the destination gateway.
    auto& skeleton = skeletons_.at(service_instance_specifier_str);
    for (const auto& element : service_elements)
    {
        RegisterEventReceiveHandlerCallback(skeleton, service_instance_specifier_str, std::string{element.name});
    }

    auto offer_result = OfferSkeletonIfNotOffered(service_instance_specifier_str, skeleton);
    if (!offer_result.has_value())
    {
        score::mw::log::LogError() << "GatewayApplication: Failed to offer service for " << service_instance_specifier;
        skeletons_.erase(service_instance_specifier_str);
        return MakeUnexpected(GatewayErrorc::kSkeletonCreationFailed);
    }

    score::mw::log::LogInfo() << "GatewayApplication: Created and offered skeleton for "
                              << service_instance_specifier_str;
    return {};
}

void GatewayApplication::StopOfferService(score::mw::com::InstanceSpecifier service_instance_specifier)
{
    auto service_instance_specifier_str = std::string(service_instance_specifier.ToString());
    score::mw::log::LogInfo() << "GatewayApplication: StopOfferService for " << service_instance_specifier;

    auto it = skeletons_.find(service_instance_specifier_str);
    if (it == skeletons_.end())
    {
        score::mw::log::LogWarn() << "GatewayApplication: No skeleton found for " << service_instance_specifier;
        return;
    }

    it->second.StopOfferService();

    // Always tear the skeleton down completely here, regardless of whether a local consumer still looks
    // subscribed. This is not just "mirrors a real provider restart" — it is required for correctness:
    // if StopOfferService() above could not exclusively lock the usage marker file (a proxy is still
    // attached), lola::Skeleton::PrepareStopOffer() takes an early return and never calls
    // memory_manager_.Reset() (score/mw/com/impl/bindings/lola/skeleton.cpp ~line 485-489, 519). If we
    // later called OfferService() again on this SAME C++ object, PrepareOffer() would eventually pick
    // kRecreateShm (once the proxy is actually gone) and call RemoveStaleSharedMemoryArtefacts(), which
    // fatally asserts because this process's SharedMemoryFactory still tracks the never-reset resource
    // ("RemoveStaleArtefacts must not be called when the path corresponds to a currently owned resource",
    // score/memory/shared/shared_memory_factory_impl.cpp ~line 364-370) — terminating the whole gateway.
    // Destroying the C++ object here instead means any future re-offer goes through a fresh Create(),
    // whose brand-new memory_manager_ never hits that stale-tracking conflict: PrepareOffer() on the
    // fresh object still correctly reuses the SHM (no placement-new) if a proxy is still attached, and
    // only recreates it once the usage marker file flock is genuinely free — which can only happen once
    // no live Proxy could still call Unsubscribe() against it. ProvideService() creates a fresh skeleton
    // if/when the source side re-offers.
    offered_skeletons_.erase(service_instance_specifier_str);
    skeletons_.erase(it);
    score::mw::log::LogInfo() << "GatewayApplication: Stopped offering and reset skeleton for "
                              << service_instance_specifier;
}

score::Result<void> GatewayApplication::OfferService(score::mw::com::InstanceSpecifier service_instance_specifier)
{
    auto specifier_str = std::string(service_instance_specifier.ToString());
    score::mw::log::LogInfo() << "GatewayApplication: HandleOfferServiceRequest for " << service_instance_specifier;

    auto it = skeletons_.find(specifier_str);
    if (it == skeletons_.end())
    {
        score::mw::log::LogError() << "GatewayApplication: No skeleton found for " << service_instance_specifier;
        return MakeUnexpected(GatewayErrorc::kSkeletonOfferFailed);
    }

    auto offer_result = OfferSkeletonIfNotOffered(specifier_str, it->second);
    if (!offer_result.has_value())
    {
        score::mw::log::LogError() << "GatewayApplication: Failed to offer service for " << service_instance_specifier;
        return MakeUnexpected(GatewayErrorc::kSkeletonOfferFailed);
    }

    score::mw::log::LogInfo() << "GatewayApplication: Offered skeleton service for " << service_instance_specifier;
    return {};
}

score::Result<void> GatewayApplication::OfferSkeletonIfNotOffered(const std::string& specifier_str,
                                                                  score::mw::com::GenericSkeleton& skeleton)
{
    if (offered_skeletons_.count(specifier_str) > 0U)
    {
        score::mw::log::LogDebug() << "GatewayApplication: Skeleton for " << specifier_str
                                   << " is already offered, skipping OfferService";
        return {};
    }

    auto offer_result = skeleton.OfferService();
    if (!offer_result.has_value())
    {
        return offer_result;
    }
    offered_skeletons_.insert(specifier_str);
    return {};
}

score::Result<void> GatewayApplication::RegisterUpdateNotification(
    score::mw::com::InstanceSpecifier service_instance_specifier,
    impl::ServiceElementType element_type,
    std::string element_name)
{
    auto specifier_str = std::string(service_instance_specifier.ToString());
    score::mw::log::LogInfo() << "GatewayApplication: HandleRegisterNotificationRequest for "
                              << service_instance_specifier << " element " << element_name;

    auto it = proxies_.find(specifier_str);
    if (it == proxies_.end())
    {
        score::mw::log::LogError() << "GatewayApplication: No proxy found for " << specifier_str;
        return MakeUnexpected(GatewayErrorc::kUnknownServiceInstance);
    }

    auto event_map = it->second.GetEvents();
    auto event_it = event_map.find(element_name);
    if (event_it == event_map.cend())
    {
        score::mw::log::LogError() << "GatewayApplication: Event " << element_name << " not found in proxy for "
                                   << specifier_str;
        return MakeUnexpected(GatewayErrorc::kUnknownServiceElement);
    }

    auto& proxy_event = event_it->second;
    const auto subscribe_result = proxy_event.Subscribe(kGatewaySubscribeSamples);
    if (!subscribe_result.has_value())
    {
        score::mw::log::LogError() << "GatewayApplication: Failed to subscribe to " << element_name;
        return MakeUnexpected(GatewayErrorc::kSubscriptionFailed);
    }

    using ReceiveCallback = safecpp::MoveOnlyScopedFunction<void()>;
    auto scoped_handler = std::make_shared<ReceiveCallback>(
        scope_, [this, spec = specifier_str, elem_name = std::string(element_name), elem_type = element_type]() {
            std::lock_guard<std::recursive_mutex> lock(mutex_);
            auto specifier_result = score::mw::com::InstanceSpecifier::Create(std::string{spec});
            if (specifier_result.has_value())
            {
                const auto notify_update_result = transport_layer_->NotifyUpdate(
                    std::move(specifier_result).value(), elem_type, std::string{elem_name});
                if (!notify_update_result.has_value())
                {
                    score::mw::log::LogError() << "GatewayApplication: Failed to notify update for " << elem_name;
                }
            }
        });

    auto handler_result = proxy_event.SetReceiveHandler([scoped_handler]() noexcept {
        (*scoped_handler)();
    });

    if (!handler_result.has_value())
    {
        score::mw::log::LogError() << "GatewayApplication: Failed to set receive handler for " << element_name;
        return MakeUnexpected(GatewayErrorc::kReceiveHandlerRegistrationFailed);
    }
    return {};
}

score::Result<void> GatewayApplication::UnregisterUpdateNotification(
    score::mw::com::InstanceSpecifier service_instance_specifier,
    impl::ServiceElementType element_type,
    std::string element_name)
{
    auto specifier_str = std::string(service_instance_specifier.ToString());

    score::mw::log::LogInfo() << "GatewayApplication: HandleUnregisterNotificationRequest for " << specifier_str
                              << " element " << element_name;

    auto it = proxies_.find(specifier_str);
    if (it == proxies_.end())
    {
        return MakeUnexpected(GatewayErrorc::kUnknownServiceInstance);
    }

    SCORE_LANGUAGE_FUTURECPP_ASSERT_PRD_MESSAGE(
        element_type == impl::ServiceElementType::EVENT,
        "GatewayApplication: UnregisterUpdateNotification only supports events!");

    auto event_map = it->second.GetEvents();
    auto event_it = event_map.find(element_name);
    if (event_it == event_map.cend())
    {
        return MakeUnexpected(GatewayErrorc::kUnknownServiceElement);
    }

    // Any errors in this call have no adverse effect, since Unsubscribe below fully cleans up the receive handler
    // anyway.
    std::ignore = event_it->second.UnsetReceiveHandler();
    event_it->second.Unsubscribe();
    return {};
}

score::Result<void> GatewayApplication::NotifyUpdate(score::mw::com::InstanceSpecifier service_instance_specifier,
                                                     impl::ServiceElementType updated_element_type,
                                                     std::string updated_element_name)
{
    auto specifier_str = std::string(service_instance_specifier.ToString());

    {
        // Locked, so that checking active_event_subscriptions_ and sending a stale-unregistration is serialized
        // with OnSubscriptionStateChanged. Otherwise a stale UnregisterUpdateNotification could overtake a
        // concurrent RegisterUpdateNotification for the same event. Not held while notifying below: Notify() may
        // wait up to LoLa's connect timeout for the connection to a new consumer, which LoLa's message passing
        // thread establishes - the thread that calls OnSubscriptionStateChanged and would be blocked on this lock
        // meanwhile. skeletons_ needs no lock: it is only used from the transport's dispatch thread.
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        UnregisterStaleUpdateNotification(
            service_instance_specifier, specifier_str, updated_element_type, updated_element_name);
    }

    auto it = skeletons_.find(specifier_str);
    if (it == skeletons_.end())
    {
        score::mw::log::LogWarn() << "GatewayApplication: No skeleton found for update notification " << specifier_str;
        return MakeUnexpected(GatewayErrorc::kUnknownServiceInstance);
    }

    SCORE_LANGUAGE_FUTURECPP_ASSERT_PRD_MESSAGE(updated_element_type == impl::ServiceElementType::EVENT,
                                                "GatewayApplication: NotifyUpdate only supports events!");

    auto event_map = it->second.GetEvents();
    auto event_it = event_map.find(updated_element_name);
    if (event_it == event_map.cend())
    {
        score::mw::log::LogWarn() << "GatewayApplication: Event " << updated_element_name
                                  << " not found in skeleton for update notification";
        return MakeUnexpected(GatewayErrorc::kUnknownServiceElement);
    }

    const auto notify_result = event_it->second.Notify();
    if (!notify_result.has_value())
    {
        score::mw::log::LogError() << "GatewayApplication: Failed to notify update for event " << updated_element_name;
        return MakeUnexpected(GatewayErrorc::kNotificationFailed);
    }
    return {};
}

}  // namespace score::mw::com::gateway
