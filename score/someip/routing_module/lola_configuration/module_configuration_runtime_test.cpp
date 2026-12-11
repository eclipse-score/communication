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
#include "score/someip/routing_module/lola_mapping/lola_mapping.h"

#include "score/filesystem/path.h"
#include "score/mw/com/runtime.h"
#include "score/mw/com/runtime_configuration.h"
#include "score/mw/com/types.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

namespace score::someip::routing_module
{
namespace
{

TEST(ModuleConfigurationRuntimeTest, GeneratedModuleConfigurationLoadsAndOffers)
{
    std::vector<LolaServiceDeployment> deployments{};
    for (const std::uint16_t instance : {std::uint16_t{1U}, std::uint16_t{2U}})
    {
        LolaServiceDeployment deployment{0x1234U, instance, 3U, 0U, {}};
        deployment.events.push_back(LolaEventDeployment{0x8001U, 4U, 1U});
        deployments.push_back(deployment);
    }
    const auto configuration = LolaModuleConfiguration(deployments);
    ASSERT_TRUE(configuration.has_value());
    const std::string path{::testing::TempDir() + "module_mw_com_config.json"};
    std::ofstream{path} << configuration.value();

    score::mw::com::runtime::InitializeRuntime(
        score::mw::com::runtime::RuntimeConfiguration{score::filesystem::Path{path}});

    for (const char* const name : {"someip/1234/0001", "someip/1234/0002"})
    {
        auto specifier = score::mw::com::InstanceSpecifier::Create(std::string{name});
        ASSERT_TRUE(specifier.has_value());
        const score::mw::com::EventInfo event_info{
            "event_8001", score::mw::com::DataTypeMetaInfo{sizeof(EventSample), alignof(EventSample)}};
        score::mw::com::GenericSkeletonServiceElementInfo elements{};
        elements.events = score::cpp::span<const score::mw::com::EventInfo>{&event_info, 1U};
        auto skeleton = score::mw::com::GenericSkeleton::Create(specifier.value(), elements);
        ASSERT_TRUE(skeleton.has_value());
        ASSERT_TRUE(skeleton.value().OfferService().has_value());
        skeleton.value().StopOfferService();
    }
}

}  // namespace
}  // namespace score::someip::routing_module
