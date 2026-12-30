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

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <random>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace score::someip::sd_control_protocol
{
namespace
{

static_assert(noexcept(Encode(std::declval<const Message&>())));
static_assert(noexcept(Decode(std::declval<score::cpp::span<const std::uint8_t>>())));
static_assert(std::is_nothrow_copy_constructible_v<Message>);

void Trace(const char* const requirements, const char* const given, const char* const when, const char* const then)
{
    ::testing::Test::RecordProperty("lobster-tracing", requirements);
    ::testing::Test::RecordProperty("given", given);
    ::testing::Test::RecordProperty("when", when);
    ::testing::Test::RecordProperty("then", then);
}

Message WithServiceInstance(const Opcode opcode)
{
    Message message{};
    message.opcode = opcode;
    message.service = 0x1234U;
    message.instance = 0x5678U;
    message.major = 0x01U;
    message.minor = 0x00020003U;
    return message;
}

Message WithEventgroup(const Opcode opcode)
{
    Message message = WithServiceInstance(opcode);
    message.minor = 0U;
    message.eventgroup = 0x4465U;
    return message;
}

Message Notification(const Opcode opcode, const std::uint8_t flag)
{
    Message message = (opcode == Opcode::kSubscriptionState) ? WithEventgroup(opcode) : WithServiceInstance(opcode);
    message.flag = flag;
    return message;
}

std::vector<Message> AllMessages()
{
    Message register_reply{};
    register_reply.client_id = 0x0101U;
    return {Message{},
            register_reply,
            WithServiceInstance(Opcode::kRequestService),
            WithServiceInstance(Opcode::kReleaseService),
            WithEventgroup(Opcode::kSubscribe),
            WithEventgroup(Opcode::kUnsubscribe),
            WithServiceInstance(Opcode::kOfferService),
            WithServiceInstance(Opcode::kStopOfferService),
            Notification(Opcode::kAvailability, 1U),
            Notification(Opcode::kAvailability, 0U),
            Notification(Opcode::kSubscriptionState, 1U),
            Notification(Opcode::kSubscriptionState, 0U)};
}

void ExpectEqual(const Message& actual, const Message& expected)
{
    EXPECT_EQ(actual.opcode, expected.opcode);
    EXPECT_EQ(actual.service, expected.service);
    EXPECT_EQ(actual.instance, expected.instance);
    EXPECT_EQ(actual.major, expected.major);
    EXPECT_EQ(actual.flag, expected.flag);
    EXPECT_EQ(actual.minor, expected.minor);
    EXPECT_EQ(actual.eventgroup, expected.eventgroup);
    EXPECT_EQ(actual.client_id, expected.client_id);
}

std::vector<std::uint8_t> EncodeToVector(const Message& message)
{
    const auto buffer = Encode(message);
    EXPECT_TRUE(buffer.has_value());
    if (!buffer.has_value())
    {
        return {};
    }
    return std::vector<std::uint8_t>(buffer.value().cbegin(), buffer.value().cend());
}

score::cpp::expected<Message, ErrorCode> DecodeVector(const std::vector<std::uint8_t>& data)
{
    return Decode(score::cpp::span<const std::uint8_t>{data.data(), data.size()});
}

TEST(SdControlProtocolTest, EveryMessageRoundTrips)
{
    Trace("SdControlProtocol.CR_SdControlProtocol_Messages,SdControlProtocol.CR_SdControlProtocol_Lossless",
          "a valid message for each opcode, notifications with both flag values",
          "the message is encoded and the result is decoded",
          "the decoded message equals the encoded one");

    for (const Message& message : AllMessages())
    {
        const auto decoded = DecodeVector(EncodeToVector(message));

        ASSERT_TRUE(decoded.has_value());
        ExpectEqual(decoded.value(), message);
    }
}

TEST(SdControlProtocolTest, MaximumFieldValuesRoundTrip)
{
    Trace("SdControlProtocol.CR_SdControlProtocol_Lossless",
          "a subscription state notification with every integer field at its maximum value and flag 1",
          "the message is encoded and the result is decoded",
          "the decoded message equals the encoded one");

    Message message{};
    message.opcode = Opcode::kSubscriptionState;
    message.service = std::numeric_limits<std::uint16_t>::max();
    message.instance = std::numeric_limits<std::uint16_t>::max();
    message.major = std::numeric_limits<std::uint8_t>::max();
    message.flag = 1U;
    message.minor = std::numeric_limits<std::uint32_t>::max();
    message.eventgroup = std::numeric_limits<std::uint16_t>::max();
    message.client_id = std::numeric_limits<std::uint16_t>::max();

    const auto decoded = DecodeVector(EncodeToVector(message));

    ASSERT_TRUE(decoded.has_value());
    ExpectEqual(decoded.value(), message);
}

TEST(SdControlProtocolTest, ServiceIdentifierIsSomeipSd)
{
    Trace("SdControlProtocol.CR_SdControlProtocol_ServiceIdentifier",
          "the SD control protocol service identifier",
          "its value is inspected",
          "it equals someip_sd");

    EXPECT_EQ(kServiceIdentifier, std::string_view{"someip_sd"});
}

TEST(SdControlProtocolTest, OnlyRequestsAreClientOpcodes)
{
    Trace("SdControlProtocol.CR_SdControlProtocol_Messages",
          "every defined opcode",
          "it is checked whether a client sends it",
          "the opcodes from register to stop offer service are client opcodes, the notifications are not");

    EXPECT_TRUE(IsClientOpcode(Opcode::kRegister));
    EXPECT_TRUE(IsClientOpcode(Opcode::kRequestService));
    EXPECT_TRUE(IsClientOpcode(Opcode::kReleaseService));
    EXPECT_TRUE(IsClientOpcode(Opcode::kSubscribe));
    EXPECT_TRUE(IsClientOpcode(Opcode::kUnsubscribe));
    EXPECT_TRUE(IsClientOpcode(Opcode::kOfferService));
    EXPECT_TRUE(IsClientOpcode(Opcode::kStopOfferService));
    EXPECT_FALSE(IsClientOpcode(Opcode::kAvailability));
    EXPECT_FALSE(IsClientOpcode(Opcode::kSubscriptionState));
}

TEST(SdControlProtocolTest, MessageIsEncodedInWireLayout)
{
    Trace("SdControlProtocol.CR_SdControlProtocol_WireFormat",
          "a subscription state notification with all parameters set",
          "the message is encoded",
          "the 16 bytes match the little-endian wire layout starting with version and opcode");

    Message message = Notification(Opcode::kSubscriptionState, 1U);
    message.major = 0x0AU;
    message.minor = 0x0A0B0C0DU;
    message.client_id = 0x0102U;
    const std::vector<std::uint8_t> expected{
        0x01U, 0x82U, 0x34U, 0x12U, 0x78U, 0x56U, 0x0AU, 0x01U, 0x0DU, 0x0CU, 0x0BU, 0x0AU, 0x65U, 0x44U, 0x02U, 0x01U};

    EXPECT_EQ(EncodeToVector(message), expected);
    EXPECT_EQ(expected.size(), kMessageSize);
}

TEST(SdControlProtocolTest, DecodeRejectsOtherVersion)
{
    Trace("SdControlProtocol.CR_SdControlProtocol_Versioning",
          "an encoded message whose version byte differs from the supported version",
          "the message is decoded",
          "decoding fails with an unsupported-version error");

    for (const std::uint8_t version : std::array<std::uint8_t, 2U>{static_cast<std::uint8_t>(kProtocolVersion - 1U),
                                                                   static_cast<std::uint8_t>(kProtocolVersion + 1U)})
    {
        auto bytes = EncodeToVector(WithServiceInstance(Opcode::kRequestService));
        bytes[0U] = version;

        const auto decoded = DecodeVector(bytes);

        ASSERT_FALSE(decoded.has_value());
        EXPECT_EQ(decoded.error(), ErrorCode::kUnsupportedVersion);
    }
}

TEST(SdControlProtocolTest, DecodeRejectsWrongSize)
{
    Trace("SdControlProtocol.CR_SdControlProtocol_RejectMalformed",
          "an encoded request service message that is empty, one byte short or one byte too long",
          "the message is decoded",
          "decoding fails with an invalid-size error");

    const auto bytes = EncodeToVector(WithServiceInstance(Opcode::kRequestService));
    std::vector<std::vector<std::uint8_t>> malformed{{}, std::vector<std::uint8_t>(bytes.cbegin(), bytes.cend() - 1)};
    malformed.push_back(bytes);
    malformed.back().push_back(0U);

    for (const auto& data : malformed)
    {
        const auto decoded = DecodeVector(data);

        ASSERT_FALSE(decoded.has_value());
        EXPECT_EQ(decoded.error(), ErrorCode::kInvalidSize);
    }
}

TEST(SdControlProtocolTest, DecodeRejectsUnknownOpcode)
{
    Trace("SdControlProtocol.CR_SdControlProtocol_RejectMalformed",
          "an encoded message with opcode 0x00, 0x08, 0x80 or 0x83",
          "the message is decoded",
          "decoding fails with an unknown-opcode error");

    for (const std::uint8_t opcode : std::array<std::uint8_t, 4U>{0x00U, 0x08U, 0x80U, 0x83U})
    {
        auto bytes = EncodeToVector(WithServiceInstance(Opcode::kRequestService));
        bytes[1U] = opcode;

        const auto decoded = DecodeVector(bytes);

        ASSERT_FALSE(decoded.has_value());
        EXPECT_EQ(decoded.error(), ErrorCode::kUnknownOpcode);
    }
}

TEST(SdControlProtocolTest, DecodeRejectsInvalidFlag)
{
    Trace("SdControlProtocol.CR_SdControlProtocol_RejectMalformed",
          "an encoded availability notification whose flag byte is 2",
          "the message is decoded",
          "decoding fails with an invalid-flag error");

    auto bytes = EncodeToVector(Notification(Opcode::kAvailability, 1U));
    bytes[7U] = 2U;

    const auto decoded = DecodeVector(bytes);

    ASSERT_FALSE(decoded.has_value());
    EXPECT_EQ(decoded.error(), ErrorCode::kInvalidFlag);
}

TEST(SdControlProtocolTest, EncodeRejectsUnknownOpcodeAndInvalidFlag)
{
    Trace("SdControlProtocol.CR_SdControlProtocol_RejectMalformed",
          "a message with an opcode outside the defined opcodes and a message with flag 2",
          "the messages are encoded",
          "encoding fails with an unknown-opcode and an invalid-flag error");

    Message unknown_opcode = WithServiceInstance(Opcode::kRequestService);
    unknown_opcode.opcode = static_cast<Opcode>(0x08U);
    Message invalid_flag = Notification(Opcode::kAvailability, 2U);

    const auto unknown_opcode_result = Encode(unknown_opcode);
    const auto invalid_flag_result = Encode(invalid_flag);

    ASSERT_FALSE(unknown_opcode_result.has_value());
    EXPECT_EQ(unknown_opcode_result.error(), ErrorCode::kUnknownOpcode);
    ASSERT_FALSE(invalid_flag_result.has_value());
    EXPECT_EQ(invalid_flag_result.error(), ErrorCode::kInvalidFlag);
}

void ExpectRejectedOrCanonical(const std::vector<std::uint8_t>& data)
{
    const auto decoded = DecodeVector(data);
    if (decoded.has_value())
    {
        EXPECT_EQ(EncodeToVector(decoded.value()), data);
    }
}

TEST(SdControlProtocolTest, DecodeHandlesEverySingleByteCorruption)
{
    Trace("SdControlProtocol.CR_SdControlProtocol_RobustDecoding",
          "every valid message with any single byte replaced by any value",
          "each corrupted message is decoded",
          "decoding returns an error or a message that encodes back to the same bytes");

    for (const Message& message : AllMessages())
    {
        const auto valid = EncodeToVector(message);
        for (std::size_t position = 0U; position < valid.size(); ++position)
        {
            for (std::uint32_t value = 0U; value <= 0xFFU; ++value)
            {
                auto corrupted = valid;
                corrupted[position] = static_cast<std::uint8_t>(value);
                ExpectRejectedOrCanonical(corrupted);
            }
        }
    }
}

TEST(SdControlProtocolTest, DecodeHandlesRandomInput)
{
    Trace("SdControlProtocol.CR_SdControlProtocol_RobustDecoding",
          "random byte sequences of 0 to kMessageSize + 2 bytes, half of them with a valid version and opcode",
          "each sequence is decoded",
          "decoding returns an error or a message that encodes back to the same bytes");

    constexpr std::array<std::uint8_t, 9U> kOpcodes{0x01U, 0x02U, 0x03U, 0x04U, 0x05U, 0x06U, 0x07U, 0x81U, 0x82U};
    std::mt19937 generator{0x5EEDU};
    std::uniform_int_distribution<std::uint32_t> byte{0U, 0xFFU};
    std::uniform_int_distribution<std::size_t> length{0U, kMessageSize + 2U};
    std::uniform_int_distribution<std::size_t> opcode{0U, kOpcodes.size() - 1U};
    for (std::uint32_t iteration = 0U; iteration < 20000U; ++iteration)
    {
        std::vector<std::uint8_t> data(length(generator));
        for (auto& element : data)
        {
            element = static_cast<std::uint8_t>(byte(generator));
        }
        if (((iteration % 2U) == 0U) && (data.size() >= 2U))
        {
            data[0U] = kProtocolVersion;
            data[1U] = kOpcodes[opcode(generator)];
        }
        ExpectRejectedOrCanonical(data);
    }
}

}  // namespace
}  // namespace score::someip::sd_control_protocol
