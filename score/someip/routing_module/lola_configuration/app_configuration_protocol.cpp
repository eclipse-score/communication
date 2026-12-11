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
#include "score/someip/routing_module/lola_configuration/app_configuration_protocol.h"

namespace score::someip::routing_module
{
namespace
{

constexpr std::size_t kVersionOffset{0U};
constexpr std::size_t kRequestFirstIndexOffset{1U};
constexpr std::size_t kRequestAppIdOffset{2U};
constexpr std::size_t kReplyStatusOffset{1U};
constexpr std::size_t kReplyAppIdOffset{2U};
constexpr std::size_t kReplyTotalOffset{4U};
constexpr std::size_t kReplyFirstIndexOffset{5U};
constexpr std::size_t kReplyCountOffset{6U};
constexpr std::size_t kReplyReservedOffset{7U};
constexpr std::size_t kDeploymentEventCountOffset{1U};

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

bool IsKnownStatus(const std::uint8_t value) noexcept
{
    return value <= static_cast<std::uint8_t>(AppConfigurationStatus::kInvalidRequest);
}

}  // namespace

score::cpp::expected<std::size_t, DeploymentError> EncodeAppConfigurationRequest(
    const AppConfigurationRequest& request,
    const score::cpp::span<std::uint8_t> buffer) noexcept
{
    if (buffer.size() < kAppConfigurationRequestSize)
    {
        return score::cpp::make_unexpected(DeploymentError::kBufferTooSmall);
    }
    buffer[kVersionOffset] = kAppConfigurationVersion;
    buffer[kRequestFirstIndexOffset] = request.first_index;
    Put16(buffer, kRequestAppIdOffset, request.app_id);
    return kAppConfigurationRequestSize;
}

score::cpp::expected<AppConfigurationRequest, DeploymentError> DecodeAppConfigurationRequest(
    const score::cpp::span<const std::uint8_t> data) noexcept
{
    if (data.size() != kAppConfigurationRequestSize)
    {
        return score::cpp::make_unexpected(DeploymentError::kInvalidSize);
    }
    if (data[kVersionOffset] != kAppConfigurationVersion)
    {
        return score::cpp::make_unexpected(DeploymentError::kUnsupportedVersion);
    }
    return AppConfigurationRequest{Get16(data, kRequestAppIdOffset), data[kRequestFirstIndexOffset]};
}

score::cpp::expected<std::size_t, DeploymentError> EncodeAppConfigurationReply(
    const AppConfigurationReply& reply,
    const score::cpp::span<std::uint8_t> buffer) noexcept
{
    std::size_t size{kAppConfigurationReplyHeaderSize};
    for (const LolaServiceDeployment& deployment : reply.deployments)
    {
        size += EncodedSize(deployment);
    }
    if ((reply.deployments.size() > 0xFFU) || (size > kMaxAppConfigurationReplySize))
    {
        return score::cpp::make_unexpected(DeploymentError::kInvalidSize);
    }
    if (buffer.size() < size)
    {
        return score::cpp::make_unexpected(DeploymentError::kBufferTooSmall);
    }
    std::size_t offset{kAppConfigurationReplyHeaderSize};
    for (const LolaServiceDeployment& deployment : reply.deployments)
    {
        const auto written = EncodeServiceDeployment(deployment, buffer.subspan(offset));
        if (!written.has_value())
        {
            return score::cpp::make_unexpected(written.error());
        }
        offset += written.value();
    }
    buffer[kVersionOffset] = kAppConfigurationVersion;
    buffer[kReplyStatusOffset] = static_cast<std::uint8_t>(reply.status);
    Put16(buffer, kReplyAppIdOffset, reply.app_id);
    buffer[kReplyTotalOffset] = reply.total_count;
    buffer[kReplyFirstIndexOffset] = reply.first_index;
    buffer[kReplyCountOffset] = static_cast<std::uint8_t>(reply.deployments.size());
    buffer[kReplyReservedOffset] = 0U;
    return size;
}

score::cpp::expected<AppConfigurationReply, DeploymentError> DecodeAppConfigurationReply(
    const score::cpp::span<const std::uint8_t> data)
{
    if (data.size() < kAppConfigurationReplyHeaderSize)
    {
        return score::cpp::make_unexpected(DeploymentError::kInvalidSize);
    }
    if (data[kVersionOffset] != kAppConfigurationVersion)
    {
        return score::cpp::make_unexpected(DeploymentError::kUnsupportedVersion);
    }
    if ((data[kReplyReservedOffset] != 0U) || (!IsKnownStatus(data[kReplyStatusOffset])))
    {
        return score::cpp::make_unexpected(DeploymentError::kReservedNotZero);
    }
    AppConfigurationReply reply{};
    reply.status = static_cast<AppConfigurationStatus>(data[kReplyStatusOffset]);
    reply.app_id = Get16(data, kReplyAppIdOffset);
    reply.total_count = data[kReplyTotalOffset];
    reply.first_index = data[kReplyFirstIndexOffset];
    const std::size_t count = data[kReplyCountOffset];
    std::size_t offset{kAppConfigurationReplyHeaderSize};
    for (std::size_t index = 0U; index < count; ++index)
    {
        if ((data.size() - offset) < kDeploymentHeaderSize)
        {
            return score::cpp::make_unexpected(DeploymentError::kInvalidSize);
        }
        const std::size_t size =
            kDeploymentHeaderSize + (kDeploymentEventSize * data[offset + kDeploymentEventCountOffset]);
        if ((data.size() - offset) < size)
        {
            return score::cpp::make_unexpected(DeploymentError::kInvalidSize);
        }
        auto deployment = DecodeServiceDeployment(data.subspan(offset, size));
        if (!deployment.has_value())
        {
            return score::cpp::make_unexpected(deployment.error());
        }
        reply.deployments.push_back(std::move(deployment).value());
        offset += size;
    }
    if ((offset != data.size()) ||
        ((static_cast<std::size_t>(reply.first_index) + count) > static_cast<std::size_t>(reply.total_count)))
    {
        return score::cpp::make_unexpected(DeploymentError::kInvalidSize);
    }
    return reply;
}

AppConfigurationReply MakeAppConfigurationReply(const AppConfigurationRequest& request,
                                                const std::vector<LolaServiceDeployment>& deployments)
{
    AppConfigurationReply reply{};
    reply.app_id = request.app_id;
    if ((deployments.size() > 0xFFU) || (request.first_index > deployments.size()))
    {
        reply.status = AppConfigurationStatus::kInvalidRequest;
        return reply;
    }
    reply.total_count = static_cast<std::uint8_t>(deployments.size());
    reply.first_index = request.first_index;
    std::size_t size{kAppConfigurationReplyHeaderSize};
    for (std::size_t index = request.first_index; index < deployments.size(); ++index)
    {
        size += EncodedSize(deployments[index]);
        if (size > kMaxAppConfigurationReplySize)
        {
            break;
        }
        reply.deployments.push_back(deployments[index]);
    }
    return reply;
}

}  // namespace score::someip::routing_module
