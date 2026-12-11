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
#ifndef SCORE_SOMEIP_SD_DAEMON_TESTING_FAKE_SERVICE_ROUTER_H
#define SCORE_SOMEIP_SD_DAEMON_TESTING_FAKE_SERVICE_ROUTER_H

#include "score/someip/sd_daemon/service_manager/lg_someip_system_headers.h"

#include "packetrouter/ServiceRouter.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace score::someip::sd_daemon::testing
{

/// ServiceRouter without sockets or threads for unit tests of components that drive lg-someip's ServiceManager.
/// It counts the routes the ServiceManager adds.
class FakeServiceRouter final : public lgsomeip::ServiceRouter
{
  public:
    std::atomic<std::uint32_t> add_route_calls{0U};

    void init() override {}
    void start() override {}
    void stop() override {}

    std::shared_ptr<lgsomeip::osabstraction::Multiplexer> get_multiplexer() override
    {
        return multiplexer_;
    }
    std::shared_ptr<lgsomeip::Endpoint> get_service_discovery_multicast_endpoint() override
    {
        return nullptr;
    }
    std::shared_ptr<lgsomeip::Endpoint> get_service_discovery_unicast_endpoint() override
    {
        return nullptr;
    }
    std::shared_ptr<lgsomeip::osabstraction::Address> make_address() override;

    void set_instance_id(std::uint16_t, std::uint16_t, std::uint16_t) override {}
    bool add_route(std::uint16_t,
                   std::uint16_t,
                   std::uint16_t,
                   std::shared_ptr<lgsomeip::osabstraction::Address>,
                   std::uint16_t,
                   std::shared_ptr<lgsomeip::osabstraction::Address>,
                   std::uint16_t,
                   std::uint8_t,
                   std::shared_ptr<std::vector<std::shared_ptr<lgsomeip::osabstraction::Address>>>) override;
    void remove_route(std::uint16_t, std::uint16_t) override {}
    std::int32_t find_connection(std::uint16_t,
                                 std::uint16_t,
                                 std::shared_ptr<lgsomeip::osabstraction::Address>) override
    {
        return 1;
    }
    void add_subscribe_route(std::uint16_t,
                             std::uint16_t,
                             std::uint16_t,
                             std::uint16_t,
                             std::shared_ptr<lgsomeip::osabstraction::Address>,
                             std::uint16_t) override
    {
    }
    void remove_subscribe_route(std::uint16_t,
                                std::uint16_t,
                                std::uint16_t,
                                std::uint16_t,
                                std::shared_ptr<lgsomeip::osabstraction::Address>) override
    {
    }
    void remove_subscribe_route(std::uint16_t, std::uint16_t, std::uint16_t, std::uint16_t) override {}
    void send_internal_message(std::uint8_t*, std::size_t, std::uint16_t) override {}
    void send_external_sd_message(std::uint8_t*,
                                  std::size_t,
                                  std::shared_ptr<lgsomeip::osabstraction::Address>,
                                  bool) override
    {
    }
    void check_and_send_magic_cookies() override {}
    void reboot_route(std::shared_ptr<lgsomeip::osabstraction::Address>) override {}

#if defined(ENABLE_QNX_MESSAGE_PASSING)
    void message_passing_set_timer(std::int32_t, std::uint32_t, bool, std::function<void(void)>) override {}
    void message_passing_kill_timer(std::int32_t) override {}
#endif

  private:
    // Never started, so the router has no thread; the ServiceManager registers its timer on it.
    std::shared_ptr<lgsomeip::osabstraction::Multiplexer> multiplexer_{
        std::make_shared<lgsomeip::osabstraction::Multiplexer>()};
};

}  // namespace score::someip::sd_daemon::testing

#endif  // SCORE_SOMEIP_SD_DAEMON_TESTING_FAKE_SERVICE_ROUTER_H
