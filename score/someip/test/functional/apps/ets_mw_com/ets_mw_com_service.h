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
#ifndef SCORE_SOMEIP_TEST_FUNCTIONAL_APPS_ETS_MW_COM_ETS_MW_COM_SERVICE_H
#define SCORE_SOMEIP_TEST_FUNCTIONAL_APPS_ETS_MW_COM_ETS_MW_COM_SERVICE_H

#include "score/mw/com/types.h"

#include <cstdint>

namespace score::someip::test
{

/// The part of the Enhanced Testability Service (ETS) that the functional tests use.
/// The element names and IDs are in config/mw_com_config.json.
template <typename Trait>
class EtsInterface : public Trait::Base
{
  public:
    using Trait::Base::Base;

    typename Trait::template Event<std::uint8_t> test_event_uint8_{*this, "TestEventUINT8"};
    /// Arguments: start, duration, debounce. Fire-and-forget.
    typename Trait::template Method<void(std::uint8_t, std::uint8_t, std::uint8_t)> trigger_event_uint8_{
        *this,
        "triggerEventUINT8"};
    typename Trait::template Method<std::uint8_t(std::uint8_t)> echo_uint8_{*this, "echoUINT8"};
};

using EtsSkeleton = score::mw::com::AsSkeleton<EtsInterface>;

}  // namespace score::someip::test

#endif  // SCORE_SOMEIP_TEST_FUNCTIONAL_APPS_ETS_MW_COM_ETS_MW_COM_SERVICE_H
