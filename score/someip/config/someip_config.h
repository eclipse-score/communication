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
#ifndef SCORE_SOMEIP_CONFIG_SOMEIP_CONFIG_H
#define SCORE_SOMEIP_CONFIG_SOMEIP_CONFIG_H

#include <cstddef>
#include <cstdint>
#include <string_view>

/// System-wide constants from which the SOME/IP LoLa configurations are derived (configuration concept).
/// No generator uses them yet: the configurations in score/someip/test/config_concept are written by hand from them.
/// Names follow score/someip/routing_module/lola_mapping: "/someip/<service>", "someip/<service>/<instance>",
/// "event_<event>", IDs as four-digit lowercase hex.
namespace score::someip::config
{

/// Samples a local application may hold per SOME/IP event; the SOME/IP binding rejects Subscribe(n) above it.
constexpr std::size_t kAppMaxSamples{1U};

/// Samples the routing module holds per event it sends to the network (TxHandler::kTxMaxSampleCount).
constexpr std::size_t kRoutingModuleMaxSamples{3U};

/// All SOME/IP LoLa service instances are QM.
constexpr std::string_view kAsilLevel{"QM"};

constexpr bool kEnforceMaxSamples{true};

/// User ID of io-sock, which hosts the routing module; for allowedConsumer/allowedProvider (not used in QEMU tests).
constexpr std::uint32_t kRoutingModuleUid{33U};

/// SHM service type of the base configuration: LoLa creates its binding runtime only if the base has one.
constexpr std::string_view kBaseServiceTypeName{"/someip/base"};
/// Reserved SOME/IP service ID, so it never collides with a routed service.
constexpr std::uint16_t kBaseServiceId{0xFFFFU};

/// Event received from the network: the routing module provides it, each local application holds kAppMaxSamples
/// and the routing module needs one more slot to write.
constexpr std::size_t RxSampleSlots(const std::size_t local_consumers) noexcept
{
    return (kAppMaxSamples * local_consumers) + 1U;
}

constexpr std::size_t RxMaxSubscribers(const std::size_t local_consumers) noexcept
{
    return local_consumers;
}

/// Event sent to the network: the application provides it and the routing module is its only subscriber.
constexpr std::size_t kTxSampleSlots{kRoutingModuleMaxSamples + 1U};
constexpr std::size_t kTxMaxSubscribers{1U};

}  // namespace score::someip::config

#endif  // SCORE_SOMEIP_CONFIG_SOMEIP_CONFIG_H
