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
#ifndef SCORE_MW_COM_GATEWAY_GATEWAY_APPLICATION_GATEWAY_APPLICATION_H
#define SCORE_MW_COM_GATEWAY_GATEWAY_APPLICATION_GATEWAY_APPLICATION_H

#include "score/language/safecpp/scoped_function/move_only_scoped_function.h"
#include "score/language/safecpp/scoped_function/scope.h"
#include "score/mw/com/gateway/gateway_application/configuration/gateway_configuration.h"
#include "score/mw/com/gateway/gateway_application/gateway_core.h"
#include "score/mw/com/gateway/transport_layer/transport.h"
#include "score/mw/com/types.h"

#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace score::mw::com::gateway
{

class GatewayApplication : public GatewayCore
{
  public:
    explicit GatewayApplication(GatewayConfiguration&& app_configuration) noexcept
        : app_configuration_{std::move(app_configuration)}
    {
    }

    /// \brief Constructor for testing — injects a pre-built transport, skipping TransportFactory::Create in Setup().
    explicit GatewayApplication(GatewayConfiguration&& app_configuration, std::unique_ptr<Transport> transport) noexcept
        : app_configuration_{std::move(app_configuration)}, transport_layer_{std::move(transport)}
    {
    }

    ~GatewayApplication() override;

    score::Result<void> Setup();

    score::Result<void> Start();

    score::Result<void> ProvideService(score::mw::com::InstanceSpecifier service_instance_specifier,
                                       std::vector<score::mw::com::EventInfo> service_elements) override;
    void StopOfferService(score::mw::com::InstanceSpecifier service_instance_specifier) override;
    score::Result<void> OfferService(score::mw::com::InstanceSpecifier service_instance_specifier) override;
    score::Result<void> RegisterUpdateNotification(score::mw::com::InstanceSpecifier service_instance_specifier,
                                                   impl::ServiceElementType element_type,
                                                   std::string element_name) override;
    score::Result<void> UnregisterUpdateNotification(score::mw::com::InstanceSpecifier service_instance_specifier,
                                                     impl::ServiceElementType element_type,
                                                     std::string element_name) override;
    score::Result<void> NotifyUpdate(score::mw::com::InstanceSpecifier service_instance_specifier,
                                     impl::ServiceElementType updated_element_type,
                                     std::string updated_element_name,
                                     std::vector<std::uint8_t> updated_element_data) override;
    void OnRemoteGatewayConnected() override;
    void OnRemoteGatewayDisconnected() override;

  private:
    using FindCallbackScopedCb =
        safecpp::MoveOnlyScopedFunction<void(score::mw::com::ServiceHandleContainer<score::mw::com::HandleType>,
                                             score::mw::com::FindServiceHandle)>;

    GatewayConfiguration app_configuration_;
    std::unique_ptr<Transport> transport_layer_;

    std::recursive_mutex mutex_;
    std::unordered_map<std::string, score::mw::com::GenericProxy> proxies_;
    /// \brief Forwarded services, which are currently available locally (i.e. found and not disappeared again).
    /// \details proxies_ is not sufficient for this, since proxies are kept alive after a service disappeared.
    std::unordered_set<std::string> available_services_;
    std::unordered_map<std::string, score::mw::com::GenericSkeleton> skeletons_;
    std::vector<score::mw::com::FindServiceHandle> find_handles_;
    std::unordered_map<std::string, std::unordered_set<std::string>> active_event_subscriptions_;

    /// \brief The inter-VM flags of the LoLa deployment of a service instance in this gateway's mw::com configuration.
    /// \details They select, how the samples of a forwarded service instance get to the destination side:
    ///          - interVmSupport: the shm-objects of the instance are in the inter-VM shared memory region. The
    ///            destination gateway's forwarding skeleton (interVmForwarded) uses the very same shm-objects, so the
    ///            gateways only forward notifications without data.
    ///          - otherwise: the source gateway copies each sample into the update notification, and the destination
    ///            gateway sends it via its forwarding skeleton, which has shm-objects of its own (TCP data transfer).
    ///          Both flags are false for instances, which are unknown or have no LoLa deployment.
    struct InterVmFlags
    {
        bool inter_vm_support{false};
        bool inter_vm_forwarded{false};
    };
    std::mutex inter_vm_flags_mutex_;
    /// \brief The inter-VM flags of the service instances, which have been resolved so far (see GetInterVmFlags()).
    std::unordered_map<std::string, InterVmFlags> inter_vm_flags_;

    /// \brief Returns the inter-VM flags of the given service instance.
    /// \details The mw::com configuration doesn't change at runtime, so the flags are resolved only once per service
    ///          instance, since NotifyUpdate() needs them for every sample. Only service instances of proxies or
    ///          skeletons of this gateway are looked up, so the number of cached flags is bounded.
    InterVmFlags GetInterVmFlags(const std::string& specifier_str);

    /// \brief Starts asynchronous service discovery for all forwarded services.
    /// \details Uses StartFindService to continuously monitor for services.
    /// When a service appears, automatically creates a GenericProxy and propagates it via transport.
    score::Result<void> StartServiceDiscovery();

    /// \brief Checks if the service instance of the given specifier is accepted to be propagated by this gateway
    /// application based on the configuration.
    /// \return true if the service instance is accepted, false otherwise.
    bool IsServiceInstanceAccepted(std::string_view service_instance_str) const;

    void OnServiceAvailabilityChanged(const std::string& specifier_str,
                                      std::vector<score::mw::com::HandleType> handles);
    void OnServiceUnavailable(const std::string& specifier_str);
    void PropagateService(const std::string& specifier_str);

    void RegisterEventReceiveHandlerCallback(score::mw::com::GenericSkeleton& skeleton,
                                             const std::string& specifier_str,
                                             const std::string& event_name);
    void OnSubscriptionStateChanged(const std::string& specifier_str,
                                    const std::string& event_name,
                                    bool has_subscribers);
    void ReRegisterActiveEventSubscriptions(const std::string& specifier_str);

    // Test-only: grant unit-test fixtures access to private members and methods.
    friend class GatewayApplicationSubscriptionTest;
    friend class GatewayApplicationRegisterCallbackTest;
    friend class GatewayApplicationFlowTest;

    // Intentionally putting the scope as the last member, so that it gets destroyed first and thus all callbacks get
    // invalidated before any other member gets destroyed.
    safecpp::Scope<> scope_;
};

}  // namespace score::mw::com::gateway

#endif  // SCORE_MW_COM_GATEWAY_GATEWAY_APPLICATION_GATEWAY_APPLICATION_H
