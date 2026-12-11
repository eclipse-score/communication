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

// App1 uses SOME/IP only: it sends event_A and receives event_B.

#include "score/someip/test/config_concept/app1/someip_lola_config_json.h"
#include "score/someip/test/config_concept/app_common.h"

#include "score/filesystem/path.h"
#include "score/json/json_parser.h"
#include "score/mw/com/runtime.h"
#include "score/someip/routing_module/lola_mapping/lola_mapping.h"

#include <chrono>
#include <exception>
#include <iostream>
#include <thread>
#include <utility>
#include <vector>

int main()
{
    using namespace score::someip::config_concept;
    using namespace std::chrono_literals;
    try
    {
        // Only SOME/IP: the base holds the global section and the SHM type LoLa needs to start.
        score::mw::com::runtime::InitializeRuntime(score::mw::com::runtime::RuntimeConfiguration{
            score::filesystem::Path{"/opt/someip_routing/etc/app1/someip_lola_config_json_base.json"}});
        auto someip_config = score::json::JsonParser{}.FromBuffer(app1::kSomeipLolaConfigJson);
        Require(someip_config.has_value(), "App1 SOME/IP LoLa configuration is not valid JSON");
        Require(score::mw::com::runtime::AddConfiguration(std::move(someip_config).value()).has_value(),
                "App1 could not merge its SOME/IP LoLa configuration");

        EventProvider event_a{"someip/1001/0001", "event_8001", sizeof(score::someip::routing_module::EventSample)};
        SomeipEventConsumer event_b{"someip/2002/0001", "event_8002"};
        const std::vector<std::uint8_t> payload_a{0xA1U, 0xA2U, 0xA3U};
        const std::vector<std::uint8_t> payload_b{0xB1U, 0xB2U, 0xB3U};

        const auto deadline = std::chrono::steady_clock::now() + 20s;
        while (std::chrono::steady_clock::now() < deadline)
        {
            static_cast<void>(event_a.PublishSomeip(payload_a));
            if (event_b.TryConnect())
            {
                for (const auto& payload : event_b.Receive())
                {
                    Require(payload == payload_b, "App1 received a wrong event_B payload");
                    std::cout << "App1 received event_B\n";
                    return 0;
                }
            }
            std::this_thread::sleep_for(50ms);
        }
        Require(false, "App1 did not receive event_B");
    }
    catch (const std::exception& error)
    {
        std::cerr << "App1: " << error.what() << '\n';
    }
    return 1;
}
