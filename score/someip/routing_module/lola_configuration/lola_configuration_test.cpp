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
#include "score/someip/routing_module/lola_configuration/lola_configuration.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <utility>

namespace score::someip::routing_module
{
namespace
{

LolaServiceDeployment Deployment(const std::uint16_t instance = 1U,
                                 const std::uint8_t major = 3U,
                                 const std::uint16_t event = 0x8001U,
                                 const std::uint16_t slots = 4U)
{
    LolaServiceDeployment deployment{0x1234U, instance, major, 0U, {}};
    deployment.events.push_back(LolaEventDeployment{event, slots, 1U});
    return deployment;
}

std::string Type()
{
    return LolaServiceTypeAddOn(Deployment());
}

std::string Instance(const std::uint16_t instance = 1U)
{
    return LolaServiceInstanceAddOn(Deployment(instance));
}

class LolaConfigurationGuardTest : public ::testing::Test
{
  protected:
    std::size_t merges_{0U};
    bool merge_result_{true};
    LolaConfigurationGuard guard_{[this](score::json::Any) noexcept {
        ++merges_;
        return merge_result_;
    }};
};

TEST_F(LolaConfigurationGuardTest, MergesTypeThenInstances)
{
    EXPECT_TRUE(guard_.Add(Type()));
    EXPECT_TRUE(guard_.Add(Instance(1U)));
    EXPECT_TRUE(guard_.Add(Instance(2U)));
    EXPECT_EQ(merges_, 3U);
}

TEST_F(LolaConfigurationGuardTest, RepeatedAddOnChangesNothing)
{
    ASSERT_TRUE(guard_.Add(Type()));
    ASSERT_TRUE(guard_.Add(Instance()));

    EXPECT_TRUE(guard_.Add(Type()));
    EXPECT_TRUE(guard_.Add(Instance()));
    EXPECT_EQ(merges_, 2U);
}

TEST_F(LolaConfigurationGuardTest, RejectsOtherContentForMergedEntries)
{
    ASSERT_TRUE(guard_.Add(Type()));
    ASSERT_TRUE(guard_.Add(Instance()));

    EXPECT_FALSE(guard_.Add(LolaServiceTypeAddOn(Deployment(1U, 3U, 0x8002U))));
    EXPECT_FALSE(guard_.Add(LolaServiceInstanceAddOn(Deployment(1U, 3U, 0x8001U, 8U))));
    EXPECT_EQ(merges_, 2U);
}

TEST_F(LolaConfigurationGuardTest, RejectsInstanceOfUnknownTypeOrEvent)
{
    EXPECT_FALSE(guard_.Add(Instance()));
    ASSERT_TRUE(guard_.Add(Type()));
    EXPECT_FALSE(guard_.Add(LolaServiceInstanceAddOn(Deployment(1U, 4U))));
    EXPECT_FALSE(guard_.Add(LolaServiceInstanceAddOn(Deployment(1U, 3U, 0x8009U))));
    EXPECT_EQ(merges_, 1U);
}

TEST_F(LolaConfigurationGuardTest, RejectsAddOnsThatMwComWouldTerminateOn)
{
    ASSERT_TRUE(guard_.Add(Type()));
    auto asil_b = Instance();
    asil_b.replace(asil_b.find("\"QM\""), 4U, "\"B\"");
    auto other_binding = Type();
    other_binding.replace(other_binding.find("\"SHM\""), 5U, "\"SOME/IP\"");
    other_binding.replace(other_binding.find("/someip/1234"), 12U, "/someip/5678");

    EXPECT_FALSE(guard_.Add("{not json"));
    EXPECT_FALSE(guard_.Add("[]"));
    EXPECT_FALSE(guard_.Add(R"({"serviceTypes": [], "serviceInstances": []})"));
    EXPECT_FALSE(guard_.Add(R"({"serviceTypes": [], "serviceInstances": [], "global": {}})"));
    EXPECT_FALSE(guard_.Add(R"({"serviceTypes": [1], "serviceInstances": []})"));
    EXPECT_FALSE(guard_.Add(R"({"serviceTypes": [{"serviceTypeName": "/x"}], "serviceInstances": []})"));
    EXPECT_FALSE(guard_.Add(asil_b));
    EXPECT_FALSE(guard_.Add(other_binding));
    EXPECT_EQ(merges_, 1U);
}

TEST_F(LolaConfigurationGuardTest, AddServiceDeploymentMergesTheTypeOnce)
{
    EXPECT_TRUE(AddServiceDeployment(guard_, Deployment(1U)));
    EXPECT_TRUE(AddServiceDeployment(guard_, Deployment(2U)));
    EXPECT_TRUE(AddServiceDeployment(guard_, Deployment(1U)));
    EXPECT_EQ(merges_, 3U);
}

TEST_F(LolaConfigurationGuardTest, FailedMergeIsNotRemembered)
{
    merge_result_ = false;
    EXPECT_FALSE(guard_.Add(Type()));

    merge_result_ = true;
    EXPECT_TRUE(guard_.Add(Type()));
    EXPECT_EQ(merges_, 2U);
}

}  // namespace
}  // namespace score::someip::routing_module
