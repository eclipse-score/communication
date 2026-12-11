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
#include "score/someip/routing_module/lola_configuration/service_deployment.h"

#include <algorithm>

namespace score::someip::routing_module
{
namespace
{

constexpr std::size_t kVersionOffset{0U};
constexpr std::size_t kEventCountOffset{1U};
constexpr std::size_t kServiceOffset{2U};
constexpr std::size_t kInstanceOffset{4U};
constexpr std::size_t kMajorOffset{6U};
constexpr std::size_t kReservedOffset{7U};
constexpr std::size_t kMinorOffset{8U};

void Put16(const score::cpp::span<std::uint8_t> buffer, const std::size_t offset, const std::uint16_t value) noexcept
{
    const std::uint32_t wide_value = value;
    buffer[offset] = static_cast<std::uint8_t>(wide_value & 0xFFU);
    buffer[offset + 1U] = static_cast<std::uint8_t>(wide_value >> 8U);
}

std::uint16_t Get16(const score::cpp::span<const std::uint8_t> data, const std::size_t offset) noexcept
{
    const std::uint32_t low_byte = data[offset];
    const std::uint32_t high_byte = static_cast<std::uint32_t>(data[offset + 1U]) << 8U;
    return static_cast<std::uint16_t>(low_byte | high_byte);
}

bool EventsValid(const LolaServiceDeployment& deployment) noexcept
{
    const auto& events = deployment.events;
    if (events.empty())
    {
        return false;
    }
    for (auto event = events.cbegin(); event != events.cend(); ++event)
    {
        const bool duplicate = std::any_of(events.cbegin(), event, [event](const LolaEventDeployment& other) {
            return other.event == event->event;
        });
        if (duplicate || (event->sample_slots == 0U) || (event->max_subscribers == 0U))
        {
            return false;
        }
    }
    return true;
}

}  // namespace

score::cpp::expected<std::size_t, DeploymentError> EncodeServiceDeployment(const LolaServiceDeployment& deployment,
                                                                          const score::cpp::span<std::uint8_t> buffer) noexcept
{
    if (!EventsValid(deployment))
    {
        return score::cpp::make_unexpected(DeploymentError::kInvalidEvents);
    }
    const std::size_t size = EncodedSize(deployment);
    if (buffer.size() < size)
    {
        return score::cpp::make_unexpected(DeploymentError::kBufferTooSmall);
    }
    buffer[kVersionOffset] = kDeploymentVersion;
    buffer[kEventCountOffset] = static_cast<std::uint8_t>(deployment.events.size());
    Put16(buffer, kServiceOffset, deployment.service);
    Put16(buffer, kInstanceOffset, deployment.instance);
    buffer[kMajorOffset] = deployment.major;
    buffer[kReservedOffset] = 0U;
    Put16(buffer, kMinorOffset, static_cast<std::uint16_t>(deployment.minor & 0xFFFFU));
    Put16(buffer, kMinorOffset + 2U, static_cast<std::uint16_t>(deployment.minor >> 16U));
    std::size_t offset{kDeploymentHeaderSize};
    for (const LolaEventDeployment& event : deployment.events)
    {
        Put16(buffer, offset, event.event);
        Put16(buffer, offset + 2U, event.sample_slots);
        buffer[offset + 4U] = event.max_subscribers;
        offset += kDeploymentEventSize;
    }
    return size;
}

score::cpp::expected<LolaServiceDeployment, DeploymentError> DecodeServiceDeployment(
    const score::cpp::span<const std::uint8_t> data) noexcept
{
    if (data.size() < kDeploymentHeaderSize)
    {
        return score::cpp::make_unexpected(DeploymentError::kInvalidSize);
    }
    if (data[kVersionOffset] != kDeploymentVersion)
    {
        return score::cpp::make_unexpected(DeploymentError::kUnsupportedVersion);
    }
    if (data[kReservedOffset] != 0U)
    {
        return score::cpp::make_unexpected(DeploymentError::kReservedNotZero);
    }
    const std::size_t event_count = data[kEventCountOffset];
    if (event_count > kMaxDeploymentEvents)
    {
        return score::cpp::make_unexpected(DeploymentError::kTooManyEvents);
    }
    if (data.size() != (kDeploymentHeaderSize + (kDeploymentEventSize * event_count)))
    {
        return score::cpp::make_unexpected(DeploymentError::kInvalidSize);
    }
    LolaServiceDeployment deployment{};
    deployment.service = Get16(data, kServiceOffset);
    deployment.instance = Get16(data, kInstanceOffset);
    deployment.major = data[kMajorOffset];
    deployment.minor = static_cast<std::uint32_t>(Get16(data, kMinorOffset)) |
                       (static_cast<std::uint32_t>(Get16(data, kMinorOffset + 2U)) << 16U);
    std::size_t offset{kDeploymentHeaderSize};
    for (std::size_t index = 0U; index < event_count; ++index)
    {
        deployment.events.push_back(LolaEventDeployment{Get16(data, offset), Get16(data, offset + 2U), data[offset + 4U]});
        offset += kDeploymentEventSize;
    }
    if (!EventsValid(deployment))
    {
        return score::cpp::make_unexpected(DeploymentError::kInvalidEvents);
    }
    return deployment;
}

std::size_t EncodedSize(const LolaServiceDeployment& deployment) noexcept
{
    return kDeploymentHeaderSize + (kDeploymentEventSize * deployment.events.size());
}

}  // namespace score::someip::routing_module
