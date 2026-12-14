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
#ifndef SCORE_SOMEIP_ROUTING_MODULE_LOLA_CONFIGURATION_SERVICE_DEPLOYMENT_H
#define SCORE_SOMEIP_ROUTING_MODULE_LOLA_CONFIGURATION_SERVICE_DEPLOYMENT_H

#include "score/someip/routing_module/lola_configuration/lola_add_on.h"

#include <score/expected.hpp>
#include <score/span.hpp>

#include <cstddef>
#include <cstdint>

/// Parameters of one SOME/IP service instance that the SD daemon shares with an application. The application builds
/// its LoLa add-ons from them; binding (SHM), ASIL (QM), sample type (EventSample) and names follow fixed rules.
namespace score::someip::routing_module
{

constexpr std::uint8_t kDeploymentVersion{1U};
constexpr std::size_t kDeploymentHeaderSize{12U};
constexpr std::size_t kDeploymentEventSize{5U};
constexpr std::size_t kMaxDeploymentSize{kDeploymentHeaderSize + (kDeploymentEventSize * kMaxDeploymentEvents)};

enum class DeploymentError : std::uint8_t
{
    kBufferTooSmall = 0x01U,
    kInvalidSize = 0x02U,
    kUnsupportedVersion = 0x03U,
    kTooManyEvents = 0x04U,
    kReservedNotZero = 0x05U,
    /// No events, an event ID twice, or an event without sample slots or subscribers.
    kInvalidEvents = 0x06U,
};

/// Little-endian wire layout: version, event count, service, instance, major, reserved, minor, then per event its ID,
/// sample slots and max subscribers. Returns the number of bytes written; buffer is not modified on error.
[[nodiscard]] score::cpp::expected<std::size_t, DeploymentError> EncodeServiceDeployment(
    const LolaServiceDeployment& deployment,
    score::cpp::span<std::uint8_t> buffer) noexcept;

[[nodiscard]] score::cpp::expected<LolaServiceDeployment, DeploymentError> DecodeServiceDeployment(
    score::cpp::span<const std::uint8_t> data) noexcept;

[[nodiscard]] std::size_t EncodedSize(const LolaServiceDeployment& deployment) noexcept;

}  // namespace score::someip::routing_module

#endif  // SCORE_SOMEIP_ROUTING_MODULE_LOLA_CONFIGURATION_SERVICE_DEPLOYMENT_H
