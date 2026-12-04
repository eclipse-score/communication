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
#include "score/message_passing/qnx_dispatch/dispatch_thread_runner.h"

#include <iostream>

namespace score::message_passing::detail
{

namespace
{

template <typename T>
auto ValueOrTerminate(const score::cpp::expected<T, score::os::Error> expected, const std::string_view error_text) -> T
{
    if (!expected.has_value())
    {
        std::cerr << "message_passing::detail: " << error_text << ": " << expected.error().ToString() << std::endl;
        std::terminate();
    }
    return expected.value();
}

template <typename T>
// coverity[autosar_cpp14_m7_3_1_violation] false-positive: namespace-scoped function, not a global (Ticket-234468)
void IfUnexpectedTerminate(const score::cpp::expected<T, score::os::Error> expected, const std::string_view error_text)
{
    if (!expected.has_value())
    {
        std::cerr << "message_passing::detail: " << error_text << ": " << expected.error().ToString() << std::endl;
        std::terminate();
    }
}

}  // namespace

DispatchChannel::DispatchChannel(score::os::Channel& channel, score::os::Dispatch& dispatch) noexcept
    : channel_{channel}, dispatch_{dispatch}, dispatch_pointer_{nullptr}, side_channel_coid_{}, mutex_{}
{
}

void DispatchChannel::Create() noexcept
{
    std::lock_guard lock(mutex_);
    if (dispatch_pointer_ != nullptr)
    {
        // already created; duplicate initialization not to be done
        return;
    }

    dispatch_pointer_ =  // NOLINTNEXTLINE(score-banned-function) implementing FFI wrapper
        ValueOrTerminate(dispatch_.dispatch_create_channel(-1, 0U), "Unable to allocate dispatch handle");
    side_channel_coid_ = ValueOrTerminate(dispatch_.message_connect(dispatch_pointer_, MSG_FLAG_SIDE_CHANNEL),
                                          "Unable to create side channel");
    IfUnexpectedTerminate(dispatch_.pulse_attach(dispatch_pointer_,
                                                 0,
                                                 DispatchThreadRunner::kQuitPulseCode,
                                                 &DispatchThreadRunner::QuitPulseCallback,
                                                 nullptr),
                          "Unable to attach quit pulse code");
}

void DispatchChannel::SendQuitPulse() noexcept
{
    // NOLINTNEXTLINE(score-banned-function) implementing FFI wrapper
    score::cpp::ignore = channel_.MsgSendPulse(side_channel_coid_, -1, DispatchThreadRunner::kQuitPulseCode, 0);
}

void DispatchChannel::Destroy() noexcept
{
    if (dispatch_pointer_ == nullptr)
    {
        return;
    }
    score::cpp::ignore = channel_.ConnectDetach(side_channel_coid_);
    // NOLINTNEXTLINE(score-banned-function) implementing FFI wrapper
    score::cpp::ignore = dispatch_.dispatch_destroy(dispatch_pointer_);
    dispatch_pointer_ = nullptr;
}

DispatchChannel::~DispatchChannel() noexcept
{
    Destroy();
}

thread_local DispatchThreadRunner* DispatchThreadRunner::t_current_runner_ = nullptr;

DispatchThreadRunner::DispatchThreadRunner(DispatchChannel& channel,
                                           score::os::Dispatch& dispatch,
                                           score::os::Signal& signal,
                                           QnxDispatchEngine* const owner_engine) noexcept
    : channel_{channel},
      dispatch_{dispatch},
      signal_{signal},
      owner_engine_{owner_engine},
      quit_flag_{false},
      thread_{},
      thread_mutex_{},
      context_pointer_{nullptr}
{
}

DispatchThreadRunner::DispatchThreadRunner(DispatchThreadRunner&& other) noexcept
    : channel_{other.channel_},
      dispatch_{other.dispatch_},
      signal_{other.signal_},
      owner_engine_{other.owner_engine_},
      quit_flag_{other.quit_flag_},
      thread_{std::move(other.thread_)},
      thread_mutex_{},
      context_pointer_{other.context_pointer_}
{
    other.context_pointer_ = nullptr;
}

void DispatchThreadRunner::Start() noexcept
{
    // block concurrent creation attempts and postpone RunOnThread() till we assign thread_
    std::lock_guard lock(thread_mutex_);
    if (context_pointer_ != nullptr)
    {
        // already started; duplicate initialization not to be done
        return;
    }

    // NOLINTNEXTLINE(score-banned-function) implementing FFI wrapper
    context_pointer_ = ValueOrTerminate(dispatch_.dispatch_context_alloc(channel_.GetDispatchPointer()),
                                        "Unable to allocate context pointer");

    // Normally, during the application lifecycle initialization, LifeCycleManager blocks the SIGTERM on the main
    // thread and creates a separate thread that catches all the SIGTERM signals coming to the process. The other
    // threads created after that will inherit the sigmask of the main thread with SIGTERM blocked.
    // However, LifeCycleManager starts using Logging before it blocks SIGTERM on the main thread. When this happens,
    // Logging will initialize Message Passing, which will create the Message Passing background thread with a sigmask
    // inherited without SIGTERM being blocked yet.
    // Thus, we need to mask SIGTERM for this thread specifically, to let the LifeCycleManager desicated SIGTERM
    // thread do its job.
    sigset_t new_set{};
    sigset_t old_set{};
    // the signal functions below, used with the parameters below, can only return EOK
    score::cpp::ignore = signal_.SigEmptySet(new_set);
    score::cpp::ignore = signal_.AddTerminationSignal(new_set);
    // NOLINTNEXTLINE(score-banned-function) by design of LifeCycleManager.
    score::cpp::ignore = signal_.PthreadSigMask(SIG_BLOCK, new_set, old_set);
    {
        thread_ = std::thread([this]() noexcept {
            {
                std::lock_guard release(thread_mutex_);  // guarantees that this->thread_ is already assigned
            }
            RunOnThread();
        });
    }
    // NOLINTNEXTLINE(score-banned-function) by design of LifeCycleManager.
    score::cpp::ignore = signal_.PthreadSigMask(SIG_SETMASK, old_set);
}

void DispatchThreadRunner::RequestStop() noexcept
{
    if (context_pointer_ == nullptr)
    {
        return;
    }
    channel_.SendQuitPulse();
}

void DispatchThreadRunner::AwaitStop() noexcept
{
    if (context_pointer_ == nullptr)
    {
        return;
    }

    thread_.join();

    // NOLINTNEXTLINE(score-banned-function) implementing FFI wrapper
    dispatch_.dispatch_context_free(context_pointer_);
    context_pointer_ = nullptr;
}

DispatchThreadRunner::~DispatchThreadRunner() noexcept
{
    Stop();
}

void DispatchThreadRunner::RunOnThread() noexcept
{
    t_current_runner_ = this;
    while (!quit_flag_)
    {
        // NOLINTNEXTLINE(score-banned-function) implementing FFI wrapper
        if (dispatch_.dispatch_block(context_pointer_))
        {
            // NOLINTNEXTLINE(score-banned-function) implementing FFI wrapper
            score::cpp::ignore = dispatch_.dispatch_handler(context_pointer_);
        }
    }
}

// Note 'C++14 A8-4-10':
// Suppress AUTOSAR C++14 A8-4-10 rule findigs: "A parameter shall be passed by reference if it can't be NULL."
// Justification: raw pointers are used in method signatures to maintain compatibility with the QNX API,
// which provides parameters as raw pointers.

// coverity[autosar_cpp14_a8_4_10_violation]: see "Note 'C++14 A8-4-10'"
std::int32_t DispatchThreadRunner::QuitPulseCallback(
    message_context_t* /*ctp*/,
    std::int32_t /*code*/,
    std::uint32_t /*flags*/,
    // coverity[autosar_cpp14_a8_4_10_violation]: see "Note 'C++14 A8-4-10'"
    void* /*handle*/) noexcept
{
    // a pulse can be delivered to whichever thread happens to be blocked on the (possibly shared) channel, so we
    // stop the calling thread's own runner (via the thread-local), not necessarily the one `handle` refers to
    if (t_current_runner_ != nullptr)
    {
        t_current_runner_->quit_flag_ = true;
    }
    return 0;
}

}  // namespace score::message_passing::detail
