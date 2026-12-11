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

// App2 uses IPC and SOME/IP: it provides the IPC event_D from its own configuration and receives event_B.

#include "score/someip/test/config_concept/app2/someip_lola_config_json.h"
#include "score/someip/test/config_concept/app_common.h"

#include "score/filesystem/path.h"
#include "score/json/json_parser.h"
#include "score/mw/com/runtime.h"

#include <chrono>
#include <cstdint>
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
        // IPC and SOME/IP: the developer's own configuration is the base.
        score::mw::com::runtime::InitializeRuntime(score::mw::com::runtime::RuntimeConfiguration{
            score::filesystem::Path{"/opt/someip_routing/etc/app2/mw_com_config.json"}});
        auto someip_config = score::json::JsonParser{}.FromBuffer(app2::kSomeipLolaConfigJson);
        Require(someip_config.has_value(), "App2 SOME/IP LoLa configuration is not valid JSON");
        Require(score::mw::com::runtime::AddConfiguration(std::move(someip_config).value()).has_value(),
                "App2 could not merge its SOME/IP LoLa configuration");

        EventProvider event_d{"app2/ipc_d", "event_d", sizeof(std::uint32_t)};
        Require(event_d.PublishRaw({0xD1U, 0xD2U, 0xD3U, 0xD4U}), "App2 could not publish event_D");
        SomeipEventConsumer event_b{"someip/2002/0001", "event_8002"};
        const std::vector<std::uint8_t> payload_b{0xB1U, 0xB2U, 0xB3U};

        const auto deadline = std::chrono::steady_clock::now() + 20s;
        while (std::chrono::steady_clock::now() < deadline)
        {
            if (event_b.TryConnect())
            {
                for (const auto& payload : event_b.Receive())
                {
                    Require(payload == payload_b, "App2 received a wrong event_B payload");
                    std::cout << "App2 received event_B\n";
                    return 0;
                }
            }
            std::this_thread::sleep_for(50ms);
        }
        Require(false, "App2 did not receive event_B");
    }
    catch (const std::exception& error)
    {
        std::cerr << "App2: " << error.what() << '\n';
    }
    return 1;
}
