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
#ifndef SCORE_LIB_MESSAGE_PASSING_TIMED_COMMAND_QUEUE_DRIVER_H
#define SCORE_LIB_MESSAGE_PASSING_TIMED_COMMAND_QUEUE_DRIVER_H

#include "score/message_passing/non_allocating_future/non_allocating_future.h"
#include "score/message_passing/timed_command_queue.h"

#include <score/callback.hpp>

#include <condition_variable>
#include <mutex>
#include <optional>
#include <utility>

namespace score::message_passing::detail
{

/// \brief Wraps a TimedCommandQueue with the event loop thread wakeup and owner-cleanup mechanics.
class TimedCommandQueueDriver
{
  public:
    using Clock = TimedCommandQueue::Clock;
    using TimePoint = TimedCommandQueue::TimePoint;
    using QueuedCallback = TimedCommandQueue::QueuedCallback;
    using Entry = TimedCommandQueue::Entry;

    using WakeUpCallback = score::cpp::callback<void() /* noexcept */>;
    using RemoveOwnerCallback = score::cpp::callback<void(const void*) /* noexcept */>;

    TimedCommandQueueDriver(WakeUpCallback wake_up, RemoveOwnerCallback remove_owner_resources) noexcept
        : queue_{}, wake_up_{std::move(wake_up)}, remove_owner_resources_{std::move(remove_owner_resources)}
    {
    }

    TimedCommandQueueDriver(const TimedCommandQueueDriver&) = delete;
    TimedCommandQueueDriver(TimedCommandQueueDriver&&) = delete;
    TimedCommandQueueDriver& operator=(const TimedCommandQueueDriver&) = delete;
    TimedCommandQueueDriver& operator=(TimedCommandQueueDriver&&) = delete;
    ~TimedCommandQueueDriver() noexcept = default;

    void Enqueue(Entry& entry, const TimePoint until, QueuedCallback callback, const void* const owner) noexcept
    {
        queue_.RegisterTimedEntry(entry, until, std::move(callback), owner);
        wake_up_();
    }

    // this call is blocking
    void CleanUpOwner(const void* const owner, const bool on_callback_thread) noexcept
    {
        if (owner == nullptr)
        {
            return;
        }
        if (on_callback_thread)
        {
            ProcessCleanup(owner);
        }
        else
        {
            NonAllocatingFuture future(cleanup_mutex_, cleanup_condition_);
            Entry cleanup_command;
            queue_.RegisterImmediateEntry(
                cleanup_command,
                [this, owner, &future](auto) noexcept {
                    ProcessCleanup(owner);
                    future.MarkReady();
                },
                owner);
            wake_up_();
            future.Wait();
        }
    }

    std::optional<Clock::duration> ProcessQueue(const TimePoint now) noexcept
    {
        const auto then = queue_.ProcessQueue(now);
        if (then == TimePoint{})
        {
            return std::nullopt;
        }
        return then - Clock::now();
    }

  private:
    void ProcessCleanup(const void* const owner) noexcept
    {
        remove_owner_resources_(owner);
        queue_.CleanUpOwner(owner);
    }

    TimedCommandQueue queue_;
    WakeUpCallback wake_up_;
    RemoveOwnerCallback remove_owner_resources_;
    std::mutex cleanup_mutex_;
    std::condition_variable cleanup_condition_;
};

}  // namespace score::message_passing::detail

#endif  // SCORE_LIB_MESSAGE_PASSING_TIMED_COMMAND_QUEUE_DRIVER_H
