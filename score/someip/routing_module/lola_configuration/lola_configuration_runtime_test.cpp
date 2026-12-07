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
#include "score/someip/routing_module/lola_mapping/lola_mapping.h"

#include "score/filesystem/path.h"
#include "score/mw/com/runtime.h"
#include "score/mw/com/runtime_configuration.h"
#include "score/mw/com/types.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <fstream>
#include <string>
#include <utility>

namespace score::someip::routing_module
{
namespace
{

TEST(LolaConfigurationRuntimeTest, AppAddOnsCanBeOfferedAfterMergingIntoAServiceFreeBase)
{
    const std::string base_path{::testing::TempDir() + "mw_com_base_config.json"};
    // mw::com only creates its LoLa binding runtime if the base configuration has an SHM service type.
    std::ofstream{base_path} << R"({"serviceTypes": [{"serviceTypeName": "/someip/base", )"
                                R"("version": {"major": 1, "minor": 0}, "bindings": [{"binding": "SHM", )"
                                R"("serviceId": 65535, "events": []}]}], "serviceInstances": []})";
    score::mw::com::runtime::InitializeRuntime(
        score::mw::com::runtime::RuntimeConfiguration{score::filesystem::Path{base_path}});
    LolaConfigurationGuard guard{[](score::json::Any add_on) noexcept {
        return MergeIntoRuntime(std::move(add_on));
    }};
    for (const std::uint16_t instance : {std::uint16_t{1U}, std::uint16_t{2U}, std::uint16_t{1U}})
    {
        LolaServiceDeployment deployment{0x1234U, instance, 3U, 0U, {}};
        deployment.events.push_back(LolaEventDeployment{0x8001U, 4U, 1U});
        ASSERT_TRUE(AddServiceDeployment(guard, deployment));
    }

    for (const char* const specifier : {"someip/1234/0001", "someip/1234/0002"})
    {
        auto instance = score::mw::com::InstanceSpecifier::Create(std::string{specifier});
        ASSERT_TRUE(instance.has_value());
        const auto identifiers = score::mw::com::runtime::ResolveInstanceIDs(instance.value());
        ASSERT_TRUE(identifiers.has_value());
        EXPECT_EQ(identifiers.value().size(), 1U);
    }

    auto specifier = score::mw::com::InstanceSpecifier::Create(std::string{"someip/1234/0001"});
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

}  // namespace
}  // namespace score::someip::routing_module
