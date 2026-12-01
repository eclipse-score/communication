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
#include "score/someip/sd_control_protocol/sd_control_protocol.h"

namespace score::someip::sd_control_protocol
{
namespace
{

// Wire layout, multi-byte integers little endian.
constexpr std::size_t kVersionOffset{0U};
constexpr std::size_t kOpcodeOffset{1U};
constexpr std::size_t kServiceOffset{2U};
constexpr std::size_t kInstanceOffset{4U};
constexpr std::size_t kMajorOffset{6U};
constexpr std::size_t kFlagOffset{7U};
constexpr std::size_t kMinorOffset{8U};
constexpr std::size_t kEventgroupOffset{12U};
constexpr std::size_t kClientIdOffset{14U};

constexpr std::uint8_t kMaxFlag{1U};

constexpr bool IsKnownOpcode(const std::uint8_t value) noexcept
{
    return ((value >= static_cast<std::uint8_t>(Opcode::kRegister)) &&
            (value <= static_cast<std::uint8_t>(Opcode::kStopOfferService))) ||
           (value == static_cast<std::uint8_t>(Opcode::kAvailability)) ||
           (value == static_cast<std::uint8_t>(Opcode::kSubscriptionState));
}

void Put16(const score::cpp::span<std::uint8_t> buffer, const std::size_t offset, const std::uint16_t value) noexcept
{
    buffer[offset] = static_cast<std::uint8_t>(value & 0xFFU);
    buffer[offset + 1U] = static_cast<std::uint8_t>(value >> 8U);
}

void Put32(const score::cpp::span<std::uint8_t> buffer, const std::size_t offset, const std::uint32_t value) noexcept
{
    Put16(buffer, offset, static_cast<std::uint16_t>(value & 0xFFFFU));
    Put16(buffer, offset + 2U, static_cast<std::uint16_t>(value >> 16U));
}

std::uint16_t Get16(const score::cpp::span<const std::uint8_t> data, const std::size_t offset) noexcept
{
    return static_cast<std::uint16_t>(static_cast<std::uint16_t>(data[offset]) |
                                      static_cast<std::uint16_t>(static_cast<std::uint16_t>(data[offset + 1U]) << 8U));
}

std::uint32_t Get32(const score::cpp::span<const std::uint8_t> data, const std::size_t offset) noexcept
{
    return static_cast<std::uint32_t>(Get16(data, offset)) |
           (static_cast<std::uint32_t>(Get16(data, offset + 2U)) << 16U);
}

}  // namespace

bool IsClientOpcode(const Opcode opcode) noexcept
{
    const auto value = static_cast<std::uint8_t>(opcode);
    return (value >= static_cast<std::uint8_t>(Opcode::kRegister)) &&
           (value <= static_cast<std::uint8_t>(Opcode::kStopOfferService));
}

score::cpp::expected<Buffer, ErrorCode> Encode(const Message& message) noexcept
{
    if (!IsKnownOpcode(static_cast<std::uint8_t>(message.opcode)))
    {
        return score::cpp::make_unexpected(ErrorCode::kUnknownOpcode);
    }
    if (message.flag > kMaxFlag)
    {
        return score::cpp::make_unexpected(ErrorCode::kInvalidFlag);
    }
    Buffer buffer{};
    buffer[kVersionOffset] = kProtocolVersion;
    buffer[kOpcodeOffset] = static_cast<std::uint8_t>(message.opcode);
    Put16(buffer, kServiceOffset, message.service);
    Put16(buffer, kInstanceOffset, message.instance);
    buffer[kMajorOffset] = message.major;
    buffer[kFlagOffset] = message.flag;
    Put32(buffer, kMinorOffset, message.minor);
    Put16(buffer, kEventgroupOffset, message.eventgroup);
    Put16(buffer, kClientIdOffset, message.client_id);
    return buffer;
}

score::cpp::expected<Message, ErrorCode> Decode(const score::cpp::span<const std::uint8_t> data) noexcept
{
    if (data.size() != kMessageSize)
    {
        return score::cpp::make_unexpected(ErrorCode::kInvalidSize);
    }
    if (data[kVersionOffset] != kProtocolVersion)
    {
        return score::cpp::make_unexpected(ErrorCode::kUnsupportedVersion);
    }
    if (!IsKnownOpcode(data[kOpcodeOffset]))
    {
        return score::cpp::make_unexpected(ErrorCode::kUnknownOpcode);
    }
    if (data[kFlagOffset] > kMaxFlag)
    {
        return score::cpp::make_unexpected(ErrorCode::kInvalidFlag);
    }
    Message message{};
    message.opcode = static_cast<Opcode>(data[kOpcodeOffset]);
    message.service = Get16(data, kServiceOffset);
    message.instance = Get16(data, kInstanceOffset);
    message.major = data[kMajorOffset];
    message.flag = data[kFlagOffset];
    message.minor = Get32(data, kMinorOffset);
    message.eventgroup = Get16(data, kEventgroupOffset);
    message.client_id = Get16(data, kClientIdOffset);
    return message;
}

}  // namespace score::someip::sd_control_protocol
