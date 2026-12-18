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
#include "score/mw/com/impl/sample_allocatee_tracker.h"

#include "score/mw/log/logging.h"

#include <score/assert.hpp>
#include <score/utility.hpp>

#include <cstdlib>

namespace score::mw::com::impl
{
SampleAllocateeTracker::~SampleAllocateeTracker() noexcept
{
    TerminateIfAllocationsOutstanding("SampleAllocateeTracker destroyed");
}

void SampleAllocateeTracker::TerminateIfAllocationsOutstandingAtStopOffer() const noexcept
{
    TerminateIfAllocationsOutstanding("SkeletonEvent stop offered");
}

void SampleAllocateeTracker::TerminateIfAllocationsOutstanding(const std::string_view lifecycle_event) const noexcept
{
    const std::size_t num_allocated = GetNumAllocated();
    if (num_allocated != 0U)
    {
        score::mw::log::LogFatal("lola") << lifecycle_event << "while still holding" << num_allocated
                                         << "outstanding SampleAllocateePtr instance(s), terminating.";
        // Reachable in principle, but must not be reached in production: A SampleAllocateePtr can outlive the offer it
        // was allocated in or its owner. In production all SampleAllocateePtr instances must be released before the
        // event is stop offered and before the tracker is destroyed.
        SCORE_LANGUAGE_FUTURECPP_UNREACHABLE();
    }
}

[[nodiscard]] SampleAllocateeGuard SampleAllocateeTracker::Allocate()
{
    score::cpp::ignore = allocated_count_.fetch_add(1U);
    return SampleAllocateeGuard{*this};
}

std::size_t SampleAllocateeTracker::GetNumAllocated() const noexcept
{
    return allocated_count_.load();
}

void SampleAllocateeTracker::Deallocate()
{
    const std::size_t previous = allocated_count_.fetch_sub(1U);
    SCORE_LANGUAGE_FUTURECPP_ASSERT_PRD_MESSAGE(  // COV_JUSTIFIED sample-allocatee-tracker-deallocate-underflow-assert
        previous > 0U,
        "Deallocating more samples than were allocated.");
}

}  // namespace score::mw::com::impl
