/********************************************************************************
 * Copyright (c) 2026 Contributors to the Eclipse Foundation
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

#include <cstdint>

namespace score::mw::com::impl::someip
{

/// \brief Service discovery client of the SOME/IP binding.
///
/// \details Validates and converts middleware identifiers, then forwards discovery operations to SdClient.
class ServiceDiscoveryClient final : public IServiceDiscoveryClient
{
  public:
    /// \param client_factory Factory used to connect to the SD daemon. Must outlive this object.
    explicit ServiceDiscoveryClient(score::message_passing::IClientFactory& client_factory);
    ~ServiceDiscoveryClient() noexcept override = default;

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
    score::someip_sd::SdClient sd_client_;
};

}  // namespace score::mw::com::impl::someip

#endif  // SCORE_MW_COM_IMPL_BINDINGS_SOMEIP_SERVICE_DISCOVERY_CLIENT_H
