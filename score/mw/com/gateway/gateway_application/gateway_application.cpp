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
#include "score/mw/com/impl/configuration/lola_service_instance_deployment.h"
#include "score/mw/com/impl/instance_identifier.h"
#include "score/mw/com/impl/runtime.h"
#include "score/mw/log/logging.h"
#include <score/assert.hpp>

#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

namespace score::mw::com::gateway
{

namespace
{
// Subscribe with 1 sample: the gateway needs the notification that data changed, and for copied instances the newest
// sample (see GetInterVmFlags()). For shared instances, the consumers read the data directly from shared memory.
constexpr std::size_t kGatewaySubscribeSamples = 1U;

}  // namespace

GatewayApplication::InterVmFlags GatewayApplication::GetInterVmFlags(const std::string& specifier_str)
{
    std::lock_guard<std::mutex> lock(inter_vm_flags_mutex_);
    const auto cached_it = inter_vm_flags_.find(specifier_str);
    if (cached_it != inter_vm_flags_.cend())
    {
        return cached_it->second;
    }

    InterVmFlags flags{};
    const auto specifier_result = score::mw::com::InstanceSpecifier::Create(std::string{specifier_str});
    if (specifier_result.has_value())
    {
        for (const auto& identifier : impl::Runtime::getInstance().resolve(specifier_result.value()))
        {
            const auto& binding_info =
                impl::InstanceIdentifierView{identifier}.GetServiceInstanceDeployment().bindingInfo_;
            const auto* const lola_deployment = std::get_if<impl::LolaServiceInstanceDeployment>(&binding_info);
            if (lola_deployment != nullptr)
            {
                flags = InterVmFlags{lola_deployment->inter_vm_support_, lola_deployment->inter_vm_forwarded_};
                break;
            }
        }
    }
    std::ignore = inter_vm_flags_.emplace(specifier_str, flags);
    return flags;
}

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
        // The proxy is kept, so that PropagateService gets retried, when the remote gateway (re-)connects (see
        // OnRemoteGatewayConnected()) or when the service instance gets found again.
        score::mw::log::LogError() << "GatewayApplication: ProvideService failed for " << specifier_str
                                   << ", will retry on reconnect or next discovery";
        return;
    }

    score::mw::log::LogInfo() << "GatewayApplication: Propagated service " << specifier_str;
}

void GatewayApplication::OnRemoteGatewayConnected()
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    // The service discovery doesn't report unchanged local services again, so they are re-propagated here.
    for (const auto& specifier_str : available_services_)
    {
        score::mw::log::LogInfo() << "GatewayApplication: Remote gateway connected, re-propagating: " << specifier_str;
        PropagateService(specifier_str);
    }
}

void GatewayApplication::OnRemoteGatewayDisconnected()
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    // Only skeletons with interVmForwarded are stop-offered (and kept). Skeletons with shm-objects of their own stay
    // offered, since offering the same object again could terminate the gateway (see StopOfferService()).
    for (auto& [specifier_str, skeleton] : skeletons_)
    {
        if (!GetInterVmFlags(specifier_str).inter_vm_forwarded)
        {
            continue;
        }
        score::mw::log::LogInfo() << "GatewayApplication: Remote gateway disconnected, stop offering " << specifier_str;
        skeleton.StopOfferService();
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
        // A kept skeleton may be stop-offered (see StopOfferService() and OnRemoteGatewayDisconnected()).
        // Reuse the existing skeleton. Creating a new one would do placement-new on the SHM
        // EventSubscriptionControl, zeroing it while the local consumer proxy still holds an
        // active subscription — causing a fatal Unsubscribe assertion crash at shutdown.
        // Re-offer (if stopped by HandleStopOfferServiceRequest) and re-register event
        // subscriptions so the (re-started) source gateway knows which events have active consumers.
        score::mw::log::LogInfo() << "GatewayApplication: Reusing existing skeleton for " << service_instance_specifier;

        auto offer_result = existing_it->second.OfferService();
        if (!offer_result.has_value())
        {
            score::mw::log::LogWarn() << "GatewayApplication: OfferService on reused skeleton returned error for "
                                      << service_instance_specifier << " (may already be offered)";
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

    auto offer_result = skeleton.OfferService();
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

    // A skeleton with interVmForwarded uses the provider's shm-objects, which it never creates nor removes. So stop
    // offering but keep the skeleton: the source side may decide to re-offer anytime, then we need our skeleton anyhow.
    if (GetInterVmFlags(service_instance_specifier_str).inter_vm_forwarded)
    {
        score::mw::log::LogInfo() << "GatewayApplication: Stopped offering " << service_instance_specifier
                                  << " (skeleton kept for reuse)";
        return;
    }

    // A skeleton with shm-objects of its own (TCP data transfer) is always torn down completely here, regardless of
    // whether a local consumer still looks subscribed. This is not just "mirrors a real provider restart" — it is
    // required for correctness: if StopOfferService() above could not exclusively lock the usage marker file (a proxy
    // is still attached), lola::Skeleton::PrepareStopOffer() takes an early return and never calls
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

    auto offer_result = it->second.OfferService();
    if (!offer_result.has_value())
    {
        score::mw::log::LogError() << "GatewayApplication: Failed to offer service for " << service_instance_specifier;
        return MakeUnexpected(GatewayErrorc::kSkeletonOfferFailed);
    }

    score::mw::log::LogInfo() << "GatewayApplication: Offered skeleton service for " << service_instance_specifier;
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

    // The samples of an instance with interVmSupport are shared via the inter-VM shared memory region, so only the
    // notification is forwarded. Otherwise each new sample is copied into the notification (see GetInterVmFlags()).
    const bool copy_samples = !GetInterVmFlags(specifier_str).inter_vm_support;

    using ReceiveCallback = safecpp::MoveOnlyScopedFunction<void()>;
    auto scoped_handler = std::make_shared<ReceiveCallback>(
        scope_,
        [this, spec = specifier_str, elem_name = std::string(element_name), elem_type = element_type, copy_samples]() {
            std::lock_guard<std::recursive_mutex> lock(mutex_);
            score::mw::log::LogDebug() << "GatewayApplication: scoped_handler for " << spec << " element " << elem_name;

            std::vector<std::uint8_t> sample_data{};
            if (copy_samples)
            {
                const auto proxy_it = proxies_.find(spec);
                if (proxy_it == proxies_.cend())
                {
                    score::mw::log::LogError()
                        << "GatewayApplication: No proxy found for " << spec << " in update receive handler";
                    return;
                }

                auto proxy_event_map = proxy_it->second.GetEvents();
                const auto proxy_event_it = proxy_event_map.find(elem_name);
                if (proxy_event_it == proxy_event_map.cend())
                {
                    score::mw::log::LogError() << "GatewayApplication: Event " << elem_name
                                               << " not found in proxy for " << spec << " in update receive handler";
                    return;
                }

                auto& source_proxy_event = proxy_event_it->second;
                const auto data_size = source_proxy_event.GetDataTypeSizeInfo().Size();

                const auto get_samples_result = source_proxy_event.GetNewSamples(
                    [&sample_data, data_size](auto sample) {
                        sample_data.resize(data_size);
                        std::memcpy(sample_data.data(), sample.get(), data_size);
                    },
                    kGatewaySubscribeSamples);
                if (!get_samples_result.has_value())
                {
                    score::mw::log::LogError()
                        << "GatewayApplication: Failed to read new samples for " << elem_name << " of " << spec;
                }
            }

            auto specifier_result = score::mw::com::InstanceSpecifier::Create(std::string{spec});
            if (specifier_result.has_value())
            {
                const auto notify_update_result = transport_layer_->NotifyUpdate(
                    std::move(specifier_result).value(), elem_type, std::string{elem_name}, std::move(sample_data));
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
                                                     std::string updated_element_name,
                                                     std::vector<std::uint8_t> updated_element_data)
{
    auto specifier_str = std::string(service_instance_specifier.ToString());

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

    auto& skeleton_event = event_it->second;
    const bool inter_vm_forwarded = GetInterVmFlags(specifier_str).inter_vm_forwarded;

    // A forwarding skeleton with interVmForwarded uses the shm-objects of the actual provider in the inter-VM shared
    // memory region, so it must not allocate samples of its own: it only notifies (see GetInterVmFlags()).
    if (!updated_element_data.empty() && inter_vm_forwarded)
    {
        score::mw::log::LogWarn() << "GatewayApplication: Ignoring the data in the update notification for "
                                  << updated_element_name << " of " << specifier_str
                                  << ", since its forwarding skeleton is interVmForwarded. The source gateway's "
                                     "instance should have interVmSupport.";
        updated_element_data.clear();
    }

    // A forwarding skeleton with shm-objects of its own only gets new samples via the data of update notifications.
    // Without data, its consumers would be notified without any new sample.
    if (updated_element_data.empty() && !inter_vm_forwarded)
    {
        score::mw::log::LogError() << "GatewayApplication: No data in the update notification for "
                                   << updated_element_name << " of " << specifier_str
                                   << ", although its forwarding skeleton isn't interVmForwarded. Either the source "
                                      "gateway's instance shouldn't have interVmSupport, or this one should have "
                                      "interVmForwarded.";
        return MakeUnexpected(GatewayErrorc::kNotificationFailed);
    }

    if (!updated_element_data.empty())
    {
        // The data comes from the remote gateway, so it isn't trusted to fit into a sample of this event.
        const auto sample_size = skeleton_event.GetSizeInfo().size;
        if (updated_element_data.size() != sample_size)
        {
            score::mw::log::LogError() << "GatewayApplication: Size " << updated_element_data.size()
                                       << " of the data in the update notification for " << updated_element_name
                                       << " doesn't match the sample size " << sample_size;
            return MakeUnexpected(GatewayErrorc::kNotificationFailed);
        }

        auto allocate_result = skeleton_event.Allocate();
        if (!allocate_result.has_value())
        {
            score::mw::log::LogError() << "GatewayApplication: Failed to allocate sample for update notification of "
                                       << updated_element_name;
            return MakeUnexpected(GatewayErrorc::kNotificationFailed);
        }

        auto sample = std::move(allocate_result).value();
        std::memcpy(sample.Get(), updated_element_data.data(), updated_element_data.size());

        const auto send_result = skeleton_event.Send(std::move(sample));
        if (!send_result.has_value())
        {
            score::mw::log::LogError() << "GatewayApplication: Failed to send update notification data for "
                                       << updated_element_name;
            return MakeUnexpected(GatewayErrorc::kNotificationFailed);
        }
        return {};
    }
    else
    {
        const auto notify_result = skeleton_event.Notify();
        if (!notify_result.has_value())
        {
            score::mw::log::LogError() << "GatewayApplication: Failed to notify update for event "
                                       << updated_element_name;
            return MakeUnexpected(GatewayErrorc::kNotificationFailed);
        }
    }
    return {};
}

}  // namespace score::mw::com::gateway
