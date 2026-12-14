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

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <vector>

namespace score::someip::routing_module
{
namespace
{

static_assert(kMaxDeploymentSize <= 2048U, "a service deployment has to fit one QNX message_passing message");

LolaServiceDeployment Deployment(const std::uint16_t instance = 1U)
{
    LolaServiceDeployment deployment{};
    deployment.service = 0x1234U;
    deployment.instance = instance;
    deployment.major = 3U;
    deployment.minor = 0x00010002U;
    deployment.events.push_back(LolaEventDeployment{0x8001U, 4U, 1U});
    deployment.events.push_back(LolaEventDeployment{0x8002U, 8U, 2U});
    return deployment;
}

std::vector<std::uint8_t> Encode(const LolaServiceDeployment& deployment)
{
    std::array<std::uint8_t, kMaxDeploymentSize> buffer{};
    const auto size = EncodeServiceDeployment(deployment, buffer);
    EXPECT_TRUE(size.has_value());
    return std::vector<std::uint8_t>(buffer.cbegin(), buffer.cbegin() + static_cast<std::ptrdiff_t>(size.value()));
}

score::cpp::expected<LolaServiceDeployment, DeploymentError> Decode(const std::vector<std::uint8_t>& bytes)
{
    return DecodeServiceDeployment(score::cpp::span<const std::uint8_t>{bytes.data(), bytes.size()});
}

TEST(ServiceDeploymentTest, IsEncodedInWireLayout)
{
    const std::vector<std::uint8_t> expected{0x01U, 0x02U, 0x34U, 0x12U, 0x01U, 0x00U, 0x03U, 0x00U, 0x02U, 0x00U,
                                             0x01U, 0x00U, 0x01U, 0x80U, 0x04U, 0x00U, 0x01U, 0x02U, 0x80U, 0x08U,
                                             0x00U, 0x02U};

    EXPECT_EQ(Encode(Deployment()), expected);
}

TEST(ServiceDeploymentTest, RoundTripsWithTheMaximumNumberOfEvents)
{
    LolaServiceDeployment deployment = Deployment();
    deployment.events.clear();
    for (std::uint16_t index = 0U; index < kMaxDeploymentEvents; ++index)
    {
        deployment.events.push_back(LolaEventDeployment{static_cast<std::uint16_t>(0x8000U + index), 4U, 1U});
    }

    const auto bytes = Encode(deployment);
    const auto decoded = Decode(bytes);

    EXPECT_EQ(bytes.size(), kMaxDeploymentSize);
    EXPECT_EQ(EncodedSize(deployment), kMaxDeploymentSize);
    ASSERT_TRUE(decoded.has_value());
    EXPECT_EQ(LolaServiceInstanceAddOn(decoded.value()), LolaServiceInstanceAddOn(deployment));
    EXPECT_EQ(decoded.value().minor, deployment.minor);
}

TEST(ServiceDeploymentTest, RejectsInvalidEvents)
{
    std::array<std::uint8_t, kMaxDeploymentSize> buffer{};
    LolaServiceDeployment no_events = Deployment();
    no_events.events.clear();
    LolaServiceDeployment duplicate = Deployment();
    duplicate.events.push_back(LolaEventDeployment{0x8001U, 4U, 1U});
    LolaServiceDeployment no_slots = Deployment();
    no_slots.events[0U].sample_slots = 0U;
    LolaServiceDeployment no_subscribers = Deployment();
    no_subscribers.events[1U].max_subscribers = 0U;

    for (const auto& deployment : {no_events, duplicate, no_slots, no_subscribers})
    {
        const auto size = EncodeServiceDeployment(deployment, buffer);
        ASSERT_FALSE(size.has_value());
        EXPECT_EQ(size.error(), DeploymentError::kInvalidEvents);
    }
    auto bytes = Encode(Deployment());
    bytes[17U] = 0x01U;
    const auto decoded = Decode(bytes);
    ASSERT_FALSE(decoded.has_value());
    EXPECT_EQ(decoded.error(), DeploymentError::kInvalidEvents);
}

TEST(ServiceDeploymentTest, DecodeRejectsMalformedData)
{
    const auto valid = Encode(Deployment());
    auto other_version = valid;
    other_version[0U] = 2U;
    auto reserved = valid;
    reserved[7U] = 1U;
    auto too_many = valid;
    too_many[1U] = static_cast<std::uint8_t>(kMaxDeploymentEvents + 1U);
    const std::vector<std::uint8_t> short_header(valid.cbegin(), valid.cbegin() + 11);
    const std::vector<std::uint8_t> truncated(valid.cbegin(), valid.cend() - 1);

    EXPECT_EQ(Decode(other_version).error(), DeploymentError::kUnsupportedVersion);
    EXPECT_EQ(Decode(reserved).error(), DeploymentError::kReservedNotZero);
    EXPECT_EQ(Decode(too_many).error(), DeploymentError::kTooManyEvents);
    EXPECT_EQ(Decode(short_header).error(), DeploymentError::kInvalidSize);
    EXPECT_EQ(Decode(truncated).error(), DeploymentError::kInvalidSize);
}

TEST(ServiceDeploymentTest, EncodeRejectsTooSmallBuffer)
{
    std::array<std::uint8_t, kDeploymentHeaderSize + kDeploymentEventSize> buffer{};

    const auto size = EncodeServiceDeployment(Deployment(), buffer);

    ASSERT_FALSE(size.has_value());
    EXPECT_EQ(size.error(), DeploymentError::kBufferTooSmall);
}

}  // namespace
}  // namespace score::someip::routing_module
