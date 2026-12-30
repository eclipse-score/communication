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
#include <gtest/gtest.h>

#include "score/message_passing/blocking_call_limiter.h"

#include <atomic>
#include <thread>
#include <vector>

namespace score::message_passing
{
namespace
{

using Limiter = detail::BlockingCallLimiter;

TEST(BlockingCallLimiterTest, NeverAcquiresWithoutCapacity)
{
    Limiter limiter{0U};

    EXPECT_FALSE(limiter.TryAcquire());
    EXPECT_FALSE(limiter.TryAcquire());
}

TEST(BlockingCallLimiterTest, AcquiresUpToCapacityThenFails)
{
    Limiter limiter{2U};

    EXPECT_TRUE(limiter.TryAcquire());
    EXPECT_TRUE(limiter.TryAcquire());
    EXPECT_FALSE(limiter.TryAcquire());
}

TEST(BlockingCallLimiterTest, ReleaseRestoresCapacity)
{
    Limiter limiter{1U};

    EXPECT_TRUE(limiter.TryAcquire());
    EXPECT_FALSE(limiter.TryAcquire());
    limiter.Release();
    EXPECT_TRUE(limiter.TryAcquire());
    EXPECT_FALSE(limiter.TryAcquire());
}

TEST(BlockingCallLimiterTest, ConcurrentHoldersNeverExceedCapacity)
{
    constexpr std::uint32_t kCapacity = 3U;
    constexpr std::uint32_t kThreadCount = 8U;
    constexpr std::uint32_t kIterations = 2000U;

    Limiter limiter{kCapacity};
    std::atomic<std::uint32_t> holders{0U};
    std::atomic<std::uint32_t> acquisitions{0U};
    std::atomic<bool> capacity_exceeded{false};

    std::vector<std::thread> threads;
    for (std::uint32_t i = 0U; i < kThreadCount; ++i)
    {
        threads.emplace_back([&]() {
            for (std::uint32_t n = 0U; n < kIterations; ++n)
            {
                if (!limiter.TryAcquire())
                {
                    continue;
                }
                ++acquisitions;
                if (++holders > kCapacity)
                {
                    capacity_exceeded = true;
                }
                std::this_thread::yield();
                --holders;
                limiter.Release();
            }
        });
    }
    for (auto& thread : threads)
    {
        thread.join();
    }

    EXPECT_FALSE(capacity_exceeded);
    EXPECT_GT(acquisitions, 0U);

    for (std::uint32_t i = 0U; i < kCapacity; ++i)
    {
        EXPECT_TRUE(limiter.TryAcquire());
    }
    EXPECT_FALSE(limiter.TryAcquire());
}

}  // namespace
}  // namespace score::message_passing
