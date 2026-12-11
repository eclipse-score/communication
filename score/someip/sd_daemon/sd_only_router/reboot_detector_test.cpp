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
#include "score/someip/sd_daemon/sd_only_router/reboot_detector.h"

#include <gtest/gtest.h>

namespace score::someip::sd_daemon
{
namespace
{

constexpr auto kPeer{"10.0.3.2"};
constexpr auto kOwnAddress{"10.0.3.1"};
constexpr auto kOwnMulticast{"224.244.224.245"};

void Trace(const char* const given, const char* const when, const char* const then)
{
    ::testing::Test::RecordProperty("lobster-tracing", "SomeipSdDaemon.CR_SdDaemon_RebootDetection");
    ::testing::Test::RecordProperty("given", given);
    ::testing::Test::RecordProperty("when", when);
    ::testing::Test::RecordProperty("then", then);
}

TEST(RebootDetectorTest, FirstMessageOfAPeerIsNoReboot)
{
    Trace("a reboot detector without state",
          "the first SD message of a peer arrives with reboot flag set",
          "no reboot is detected");

    RebootDetector detector{};

    EXPECT_FALSE(detector.Update(kPeer, kOwnAddress, true, 1U));
}

TEST(RebootDetectorTest, IncreasingSessionIsNoReboot)
{
    Trace("a peer that sent session 1 with reboot flag set",
          "it sends session 2 with reboot flag set and then session 3 without reboot flag",
          "no reboot is detected");

    RebootDetector detector{};
    static_cast<void>(detector.Update(kPeer, kOwnAddress, true, 1U));

    EXPECT_FALSE(detector.Update(kPeer, kOwnAddress, true, 2U));
    EXPECT_FALSE(detector.Update(kPeer, kOwnAddress, false, 3U));
}

TEST(RebootDetectorTest, ReappearingRebootFlagIsAReboot)
{
    Trace("a peer whose last SD message had the reboot flag cleared",
          "it sends an SD message with reboot flag set",
          "a reboot is detected");

    RebootDetector detector{};
    static_cast<void>(detector.Update(kPeer, kOwnAddress, false, 100U));

    EXPECT_TRUE(detector.Update(kPeer, kOwnAddress, true, 101U));
}

TEST(RebootDetectorTest, NonIncreasingSessionWithRebootFlagIsAReboot)
{
    Trace("a peer that sent session 5 with reboot flag set",
          "it sends session 5 and later session 1 with reboot flag set",
          "a reboot is detected each time");

    RebootDetector detector{};
    static_cast<void>(detector.Update(kPeer, kOwnAddress, true, 5U));

    EXPECT_TRUE(detector.Update(kPeer, kOwnAddress, true, 5U));
    static_cast<void>(detector.Update(kPeer, kOwnAddress, true, 6U));
    EXPECT_TRUE(detector.Update(kPeer, kOwnAddress, true, 1U));
}

TEST(RebootDetectorTest, RebootResetsTheStateOfAllReceiverAddressesOfThePeer)
{
    Trace("a peer whose SD messages were received on the unicast and on the multicast address, flag cleared on both",
          "a reboot is detected on the unicast address and the peer then sends on the multicast address with reboot "
          "flag set",
          "the message on the multicast address is treated as the first one and no second reboot is detected");

    RebootDetector detector{};
    static_cast<void>(detector.Update(kPeer, kOwnAddress, false, 10U));
    static_cast<void>(detector.Update(kPeer, kOwnMulticast, false, 11U));

    EXPECT_TRUE(detector.Update(kPeer, kOwnAddress, true, 1U));
    EXPECT_FALSE(detector.Update(kPeer, kOwnMulticast, true, 2U));
}

TEST(RebootDetectorTest, PeersAreTrackedIndependently)
{
    Trace("two peers whose last SD messages had the reboot flag cleared",
          "one of them sends an SD message with reboot flag set",
          "a reboot is detected only for that peer");

    RebootDetector detector{};
    static_cast<void>(detector.Update(kPeer, kOwnAddress, false, 10U));
    static_cast<void>(detector.Update("10.0.3.3", kOwnAddress, false, 10U));

    EXPECT_TRUE(detector.Update(kPeer, kOwnAddress, true, 1U));
    EXPECT_FALSE(detector.Update("10.0.3.3", kOwnAddress, false, 11U));
}

}  // namespace
}  // namespace score::someip::sd_daemon
