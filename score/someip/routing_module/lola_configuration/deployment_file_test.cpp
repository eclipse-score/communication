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
#include "score/someip/routing_module/lola_configuration/deployment_file.h"

#include <gtest/gtest.h>

#include <string>

namespace score::someip::routing_module
{
namespace
{

constexpr auto kValid = R"({
  "services": [
    {"service": 4660, "instance": 1, "major": 3, "minor": 0,
     "events": [{"event": 32769, "sampleSlots": 4, "maxSubscribers": 1}]},
    {"service": 4660, "instance": 2, "major": 3, "minor": 0,
     "events": [{"event": 32769, "sampleSlots": 4, "maxSubscribers": 1}]}
  ],
  "applications": [
    {"id": 1, "uid": 0, "services": [{"service": 4660, "instance": 2}, {"service": 4660, "instance": 1}]},
    {"id": 2, "services": []}
  ]
})";

TEST(DeploymentFileTest, ParsesServicesAndApplications)
{
    const auto deployment = ParseSomeipDeployment(kValid);

    ASSERT_TRUE(deployment.has_value()) << deployment.error();
    ASSERT_EQ(deployment.value().services.size(), 2U);
    EXPECT_EQ(deployment.value().services[0U].events[0U].event, 32769U);
    const auto* const application = FindApplication(deployment.value(), 1U);
    ASSERT_NE(application, nullptr);
    EXPECT_EQ(application->uid, 0U);
    ASSERT_EQ(application->services.size(), 2U);
    EXPECT_EQ(application->services[0U].instance, 2U);
    EXPECT_FALSE(FindApplication(deployment.value(), 2U)->uid.has_value());
    EXPECT_EQ(FindApplication(deployment.value(), 3U), nullptr);
}

TEST(DeploymentFileTest, RejectsInvalidDeployments)
{
    const std::string valid{kValid};
    auto replace = [&valid](const std::string& from, const std::string& to) {
        auto text = valid;
        text.replace(text.find(from), from.size(), to);
        return text;
    };

    EXPECT_FALSE(ParseSomeipDeployment("{not json").has_value());
    EXPECT_FALSE(ParseSomeipDeployment(R"({"services": []})").has_value());
    EXPECT_FALSE(ParseSomeipDeployment(replace("\"instance\": 2, \"major\"", "\"instance\": 1, \"major\"")).has_value());
    EXPECT_FALSE(ParseSomeipDeployment(replace("\"sampleSlots\": 4", "\"sampleSlots\": 0")).has_value());
    EXPECT_FALSE(ParseSomeipDeployment(replace("\"service\": 4660, \"instance\": 2}", "\"service\": 1, \"instance\": 2}"))
                     .has_value());
    EXPECT_FALSE(ParseSomeipDeployment(replace("{\"id\": 2", "{\"id\": 1")).has_value());
    EXPECT_FALSE(ParseSomeipDeployment(replace("\"major\": 3", "\"major\": 300")).has_value());
}

}  // namespace
}  // namespace score::someip::routing_module
