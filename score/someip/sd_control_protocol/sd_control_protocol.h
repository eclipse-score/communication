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
#ifndef SCORE_SOMEIP_SD_CONTROL_PROTOCOL_SD_CONTROL_PROTOCOL_H
#define SCORE_SOMEIP_SD_CONTROL_PROTOCOL_SD_CONTROL_PROTOCOL_H

#include <score/expected.hpp>
#include <score/span.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

/// Messages exchanged between local applications (clients) and the SD daemon over score::message_passing.
/// Clients send requests; the SD daemon sends notifications. Only kRegister is sent with a reply request.
namespace score::someip::sd_control_protocol
{

/// score::message_passing service identifier of the SD daemon.
constexpr std::string_view kServiceIdentifier{"someip_sd"};

constexpr std::uint8_t kProtocolVersion{1U};

/// Every message has the same fixed size.
constexpr std::size_t kMessageSize{16U};

using Buffer = std::array<std::uint8_t, kMessageSize>;

enum class Opcode : std::uint8_t
{
    /// client -> daemon, sent with reply request: the reply carries the client id assigned by the SD daemon.
    kRegister = 0x01U,
    /// client -> daemon: find service/instance (major, minor) and report its availability.
    kRequestService = 0x02U,
    /// client -> daemon: undoes kRequestService, including all subscriptions of the client to service/instance.
    kReleaseService = 0x03U,
    /// client -> daemon: subscribe eventgroup of service/instance (major) as soon as the instance is available.
    kSubscribe = 0x04U,
    /// client -> daemon: undoes kSubscribe.
    kUnsubscribe = 0x05U,
    /// client -> daemon: offer service/instance (major, minor) via SOME/IP-SD.
    kOfferService = 0x06U,
    /// client -> daemon: undoes kOfferService.
    kStopOfferService = 0x07U,
    /// daemon -> client: service/instance (major, minor) became available (flag 1) or unavailable (flag 0).
    kAvailability = 0x81U,
    /// daemon -> client: the subscription of eventgroup of service/instance was acknowledged (flag 1) or was not
    /// acknowledged or got lost (flag 0).
    kSubscriptionState = 0x82U,
};

enum class ErrorCode : std::uint8_t
{
    kInvalidSize = 0x01U,
    kUnsupportedVersion = 0x02U,
    kUnknownOpcode = 0x03U,
    kInvalidFlag = 0x04U,
};

struct Message
{
    Opcode opcode{Opcode::kRegister};
    std::uint16_t service{0U};
    std::uint16_t instance{0U};
    std::uint8_t major{0U};
    /// 0 or 1, see kAvailability and kSubscriptionState.
    std::uint8_t flag{0U};
    std::uint32_t minor{0U};
    std::uint16_t eventgroup{0U};
    std::uint16_t client_id{0U};
};

/// Returns true for the opcodes a client sends to the SD daemon.
[[nodiscard]] bool IsClientOpcode(Opcode opcode) noexcept;

[[nodiscard]] score::cpp::expected<Buffer, ErrorCode> Encode(const Message& message) noexcept;

[[nodiscard]] score::cpp::expected<Message, ErrorCode> Decode(score::cpp::span<const std::uint8_t> data) noexcept;

}  // namespace score::someip::sd_control_protocol

#endif  // SCORE_SOMEIP_SD_CONTROL_PROTOCOL_SD_CONTROL_PROTOCOL_H
