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
#ifndef SCORE_LIB_MESSAGE_PASSING_BLOCKING_CALL_LIMITER_H
#define SCORE_LIB_MESSAGE_PASSING_BLOCKING_CALL_LIMITER_H

#include <score/assert.hpp>
#include <score/utility.hpp>

#include <atomic>
#include <cstdint>

namespace score::message_passing::detail
{

/// \brief Caps the number of threads of a pool that may be blocked in a client IPC call at the same time.
class BlockingCallLimiter
{
  public:
    explicit BlockingCallLimiter(const std::uint32_t max_holders) noexcept : max_holders_{max_holders}, holders_{0U} {}
    ~BlockingCallLimiter() noexcept = default;

    BlockingCallLimiter(const BlockingCallLimiter&) = delete;
    BlockingCallLimiter(BlockingCallLimiter&&) = delete;
    BlockingCallLimiter& operator=(const BlockingCallLimiter&) = delete;
    BlockingCallLimiter& operator=(BlockingCallLimiter&&) = delete;

    bool TryAcquire() noexcept
    {
        std::uint32_t holders = holders_.load();
        while (holders < max_holders_)
        {
            if (holders_.compare_exchange_weak(holders, holders + 1U))
            {
                return true;
            }
        }
        return false;
    }

    void Release() noexcept
    {
        SCORE_LANGUAGE_FUTURECPP_ASSERT_DBG(holders_.load() > 0U);
        score::cpp::ignore = holders_.fetch_sub(1U);
    }

  private:
    const std::uint32_t max_holders_;
    std::atomic<std::uint32_t> holders_;
};

}  // namespace score::message_passing::detail

#endif  // SCORE_LIB_MESSAGE_PASSING_BLOCKING_CALL_LIMITER_H
