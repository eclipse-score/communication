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
#include "score/someip/routing_module/lola_configuration/lola_add_on.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

namespace score::someip::routing_module
{
namespace
{

LolaServiceDeployment Deployment(const std::uint16_t instance = 1U, const std::uint16_t first_event = 0x8001U)
{
    LolaServiceDeployment deployment{0x1234U, instance, 3U, 0U, {}};
    deployment.events.push_back(LolaEventDeployment{first_event, 4U, 1U});
    deployment.events.push_back(LolaEventDeployment{0x8002U, 8U, 2U});
    return deployment;
}

TEST(LolaAddOnTest, BuildsServiceTypeAddOnFromTheSomeipIds)
{
    EXPECT_EQ(LolaServiceTypeName(0x1234U), "/someip/1234");
    EXPECT_EQ(LolaServiceTypeAddOn(Deployment()),
              R"({"serviceTypes": [{"serviceTypeName": "/someip/1234", "version": {"major": 3, "minor": 0}, )"
              R"("bindings": [{"binding": "SHM", "serviceId": 4660, "events": [{"eventName": "event_8001", )"
              R"("eventId": 32769}, {"eventName": "event_8002", "eventId": 32770}]}]}], "serviceInstances": []})");
}

TEST(LolaAddOnTest, BuildsServiceInstanceAddOnFromTheSomeipIds)
{
    EXPECT_EQ(LolaServiceInstanceAddOn(Deployment()),
              R"({"serviceTypes": [], "serviceInstances": [{"instanceSpecifier": "someip/1234/0001", )"
              R"("serviceTypeName": "/someip/1234", "version": {"major": 3, "minor": 0}, "instances": [{)"
              R"("instanceId": 1, "asil-level": "QM", "binding": "SHM", "events": [{"eventName": "event_8001", )"
              R"("numberOfSampleSlots": 4, "maxSubscribers": 1}, {"eventName": "event_8002", )"
              R"("numberOfSampleSlots": 8, "maxSubscribers": 2}]}]}]})");
}

TEST(LolaAddOnTest, ModuleConfigurationListsEachServiceTypeOnceAndEveryInstance)
{
    const std::vector<LolaServiceDeployment> deployments{Deployment(1U), Deployment(2U)};

    const auto configuration = LolaModuleConfiguration(deployments);

    ASSERT_TRUE(configuration.has_value());
    const std::string& text = configuration.value();
    std::size_t types{0U};
    for (auto position = text.find("\"bindings\""); position != std::string::npos;
         position = text.find("\"bindings\"", position + 1U))
    {
        ++types;
    }
    EXPECT_EQ(types, 1U);
    EXPECT_NE(text.find("\"someip/1234/0001\""), std::string::npos);
    EXPECT_NE(text.find("\"someip/1234/0002\""), std::string::npos);
}

TEST(LolaAddOnTest, ModuleConfigurationRejectsInconsistentDeployments)
{
    const std::vector<LolaServiceDeployment> other_events{Deployment(1U), Deployment(2U, 0x8003U)};
    const std::vector<LolaServiceDeployment> duplicate{Deployment(1U), Deployment(1U)};

    EXPECT_FALSE(LolaModuleConfiguration(other_events).has_value());
    EXPECT_FALSE(LolaModuleConfiguration(duplicate).has_value());
}

}  // namespace
}  // namespace score::someip::routing_module
