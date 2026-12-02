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
#include "score/someip/routing_module/udp_transport/qnx/page_fragments.h"

#include <gtest/gtest.h>

#include <cstdint>

namespace
{

void Trace(const char* const requirements, const char* const given, const char* const when, const char* const then)
{
    ::testing::Test::RecordProperty("lobster-tracing", requirements);
    ::testing::Test::RecordProperty("given", given);
    ::testing::Test::RecordProperty("when", when);
    ::testing::Test::RecordProperty("then", then);
}

TEST(QnxPageFragmentTest, SplitsAFragmentAtTheNextPageBoundary)
{
    Trace("RoutingModule.CR_RoutingModule_TransmitAttachment",
          "a payload beginning three bytes before a 4096-byte page boundary",
          "the QNX transport determines the next page-bounded fragment",
          "the first fragment is three bytes and the remaining bytes start at the next page");
    constexpr std::uintptr_t kPageSize{4096U};
    constexpr std::uintptr_t kStartAddress{kPageSize - 3U};

    const unsigned int first = someip_qnx_page_fragment_size(kStartAddress, 6U, static_cast<unsigned int>(kPageSize));
    const unsigned int second =
        someip_qnx_page_fragment_size(kStartAddress + first, 6U - first, static_cast<unsigned int>(kPageSize));

    EXPECT_EQ(first, 3U);
    EXPECT_EQ(second, 3U);
}

TEST(QnxPageFragmentTest, LeavesAnInPagePayloadInOneFragment)
{
    Trace("RoutingModule.CR_RoutingModule_TransmitAttachment",
          "a payload that fits within one memory page",
          "the QNX transport determines its page-bounded fragment",
          "the fragment covers the full payload");
    constexpr std::uintptr_t kPageSize{4096U};

    EXPECT_EQ(someip_qnx_page_fragment_size(512U, 1400U, static_cast<unsigned int>(kPageSize)), 1400U);
}

}  // namespace
