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
#include "score/someip/sd_daemon/testing/fake_service_router.h"

#include "socket/IP4Address.h"

#include <stdexcept>

namespace score::someip::sd_daemon::testing
{

void FakeServiceRouter::init()
{
    if (throw_on_init)
    {
        throw std::runtime_error("FakeServiceRouter: init failed");
    }
}

std::shared_ptr<lgsomeip::osabstraction::Address> FakeServiceRouter::make_address()
{
    return std::make_shared<lgsomeip::osabstraction::IP4Address>();
}

bool FakeServiceRouter::add_route(std::uint16_t,
                                  std::uint16_t,
                                  std::uint16_t,
                                  std::shared_ptr<lgsomeip::osabstraction::Address>,
                                  std::uint16_t,
                                  std::shared_ptr<lgsomeip::osabstraction::Address>,
                                  std::uint16_t,
                                  std::uint8_t,
                                  std::shared_ptr<std::vector<std::shared_ptr<lgsomeip::osabstraction::Address>>>)
{
    ++add_route_calls;
    return true;
}

}  // namespace score::someip::sd_daemon::testing
