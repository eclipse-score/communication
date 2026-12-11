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

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <vector>

namespace score::someip::routing_module
{
namespace
{

LolaServiceDeployment Deployment(const std::uint16_t instance, const std::size_t event_count)
{
    LolaServiceDeployment deployment{0x1234U, instance, 3U, 0U, {}};
    for (std::size_t index = 0U; index < event_count; ++index)
    {
        deployment.events.push_back(LolaEventDeployment{static_cast<std::uint16_t>(0x8000U + index), 4U, 1U});
    }
    return deployment;
}

std::vector<std::uint8_t> EncodeReply(const AppConfigurationReply& reply)
{
    std::array<std::uint8_t, kMaxAppConfigurationReplySize> buffer{};
    const auto size = EncodeAppConfigurationReply(reply, buffer);
    EXPECT_TRUE(size.has_value());
    return std::vector<std::uint8_t>(buffer.cbegin(), buffer.cbegin() + static_cast<std::ptrdiff_t>(size.value()));
}

TEST(AppConfigurationProtocolTest, RequestRoundTrips)
{
    std::array<std::uint8_t, kAppConfigurationRequestSize> buffer{};
    const auto size = EncodeAppConfigurationRequest(AppConfigurationRequest{0x0102U, 3U}, buffer);
    ASSERT_TRUE(size.has_value());
    EXPECT_EQ(buffer, (std::array<std::uint8_t, kAppConfigurationRequestSize>{1U, 3U, 0x02U, 0x01U}));

    const auto decoded = DecodeAppConfigurationRequest(buffer);

    ASSERT_TRUE(decoded.has_value());
    EXPECT_EQ(decoded.value().app_id, 0x0102U);
    EXPECT_EQ(decoded.value().first_index, 3U);
}

TEST(AppConfigurationProtocolTest, DecodeRequestRejectsWrongSizeOrVersion)
{
    const std::array<std::uint8_t, 3U> short_request{1U, 0U, 1U};
    const std::array<std::uint8_t, 4U> other_version{2U, 0U, 1U, 0U};

    EXPECT_EQ(DecodeAppConfigurationRequest(short_request).error(), DeploymentError::kInvalidSize);
    EXPECT_EQ(DecodeAppConfigurationRequest(other_version).error(), DeploymentError::kUnsupportedVersion);
}

TEST(AppConfigurationProtocolTest, ReplyRoundTripsWithSeveralDeployments)
{
    const std::vector<LolaServiceDeployment> deployments{Deployment(1U, 1U), Deployment(2U, 3U)};
    const auto reply = MakeAppConfigurationReply(AppConfigurationRequest{7U, 0U}, deployments);

    const auto decoded = DecodeAppConfigurationReply(EncodeReply(reply));

    ASSERT_TRUE(decoded.has_value());
    EXPECT_EQ(decoded.value().status, AppConfigurationStatus::kOk);
    EXPECT_EQ(decoded.value().app_id, 7U);
    EXPECT_EQ(decoded.value().total_count, 2U);
    ASSERT_EQ(decoded.value().deployments.size(), 2U);
    EXPECT_EQ(LolaServiceInstanceAddOn(decoded.value().deployments[1U]), LolaServiceInstanceAddOn(deployments[1U]));
}

TEST(AppConfigurationProtocolTest, LargeApplicationsNeedSeveralReplies)
{
    std::vector<LolaServiceDeployment> deployments{};
    for (std::uint16_t instance = 1U; instance <= 10U; ++instance)
    {
        deployments.push_back(Deployment(instance, kMaxDeploymentEvents));
    }
    std::vector<LolaServiceDeployment> received{};
    std::uint8_t first_index{0U};
    std::size_t replies{0U};
    while (received.size() < deployments.size())
    {
        const auto reply = MakeAppConfigurationReply(AppConfigurationRequest{1U, first_index}, deployments);
        const auto decoded = DecodeAppConfigurationReply(EncodeReply(reply));
        ASSERT_TRUE(decoded.has_value());
        ASSERT_FALSE(decoded.value().deployments.empty());
        received.insert(received.end(), decoded.value().deployments.cbegin(), decoded.value().deployments.cend());
        first_index = static_cast<std::uint8_t>(received.size());
        ++replies;
    }

    EXPECT_EQ(replies, 2U);
    EXPECT_EQ(received.back().instance, 10U);
}

TEST(AppConfigurationProtocolTest, UnknownApplicationAndInvalidIndex)
{
    AppConfigurationReply unknown{};
    unknown.status = AppConfigurationStatus::kUnknownApplication;
    unknown.app_id = 9U;
    const std::vector<LolaServiceDeployment> deployments{Deployment(1U, 1U)};

    const auto decoded = DecodeAppConfigurationReply(EncodeReply(unknown));
    const auto invalid = MakeAppConfigurationReply(AppConfigurationRequest{1U, 2U}, deployments);

    ASSERT_TRUE(decoded.has_value());
    EXPECT_EQ(decoded.value().status, AppConfigurationStatus::kUnknownApplication);
    EXPECT_TRUE(decoded.value().deployments.empty());
    EXPECT_EQ(invalid.status, AppConfigurationStatus::kInvalidRequest);
}

TEST(AppConfigurationProtocolTest, DecodeReplyRejectsMalformedData)
{
    const std::vector<LolaServiceDeployment> deployments{Deployment(1U, 2U)};
    const auto valid = EncodeReply(MakeAppConfigurationReply(AppConfigurationRequest{1U, 0U}, deployments));
    auto truncated = valid;
    truncated.pop_back();
    auto extra = valid;
    extra.push_back(0U);
    auto wrong_total = valid;
    wrong_total[4U] = 0U;
    auto unknown_status = valid;
    unknown_status[1U] = 9U;

    EXPECT_FALSE(DecodeAppConfigurationReply(truncated).has_value());
    EXPECT_FALSE(DecodeAppConfigurationReply(extra).has_value());
    EXPECT_FALSE(DecodeAppConfigurationReply(wrong_total).has_value());
    EXPECT_FALSE(DecodeAppConfigurationReply(unknown_status).has_value());
}

}  // namespace
}  // namespace score::someip::routing_module
