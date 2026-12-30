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
#ifndef SCORE_LIB_MESSAGE_PASSING_QNX_DISPATCH_DISPATCH_THREAD_RUNNER_H
#define SCORE_LIB_MESSAGE_PASSING_QNX_DISPATCH_DISPATCH_THREAD_RUNNER_H

#include "score/os/qnx/channel.h"
#include "score/os/qnx/dispatch.h"
#include "score/os/utils/signal_impl.h"

#include <mutex>
#include <thread>

namespace score::message_passing
{

class QnxDispatchEngine;

}  // namespace score::message_passing

namespace score::message_passing::detail
{

/// \brief Owns the QNX dispatch channel (dispatch_pointer_ + side_channel_coid_) that one or more
///        DispatchThreadRunner threads run on.
/// \details Exactly one DispatchChannel object owns a given channel and is responsible for creating and tearing
///          it down; DispatchThreadRunner only ever references one, never owns it. This keeps channel lifetime
///          unambiguous even when several DispatchThreadRunner threads share the same DispatchChannel - the
///          caller must ensure Destroy() is only called after every DispatchThreadRunner referencing it has
///          already been asked to stop and joined (see QnxDispatchEngine for how this is orchestrated).
class DispatchChannel
{
  public:
    DispatchChannel(score::os::Channel& channel, score::os::Dispatch& dispatch) noexcept;
    ~DispatchChannel() noexcept;

    DispatchChannel(const DispatchChannel&) = delete;
    DispatchChannel(DispatchChannel&&) = delete;
    DispatchChannel& operator=(const DispatchChannel&) = delete;
    DispatchChannel& operator=(DispatchChannel&&) = delete;

    // \brief Creates the channel. Any further channel-specific setup (e.g. resmgr_attach) is the caller's
    //        responsibility, using GetDispatchPointer(), once this returns.
    void Create() noexcept;

    // \brief Sends the quit pulse; does not wait for any DispatchThreadRunner to actually react to it.
    void SendQuitPulse() noexcept;

    // \brief Tears the channel down. The caller must guarantee that no DispatchThreadRunner referencing this
    //        channel is still running (i.e. AwaitStop() has already returned for every one of them).
    void Destroy() noexcept;

    dispatch_t* GetDispatchPointer() const& noexcept
    {
        return dispatch_pointer_;
    }
    std::int32_t GetSideChannelCoid() const& noexcept
    {
        return side_channel_coid_;
    }
    // guards resmgr_attach/resmgr_detach calls against this dispatch_pointer_ (QNX defect PR# 2561573: those
    // calls are not thread-safe for the same dispatch_pointer_)
    std::mutex& GetMutex() & noexcept
    {
        return mutex_;
    }

  private:
    score::os::Channel& channel_;
    score::os::Dispatch& dispatch_;

    dispatch_t* dispatch_pointer_;
    std::int32_t side_channel_coid_;
    std::mutex mutex_;
};

/// \brief Encapsulates the single OS thread that runs a QNX dispatch loop on a (possibly shared) DispatchChannel.
/// \details Several instances of this class may reference the same DispatchChannel, to run several dispatch
///          threads on one channel; a dedicated instance handles QnxDispatchEngine's client replies and housekeeping
///          while server workers wait in client calls.
class DispatchThreadRunner
{
  public:
    DispatchThreadRunner(DispatchChannel& channel,
                         score::os::Dispatch& dispatch,
                         score::os::Signal& signal,
                         QnxDispatchEngine* owner_engine) noexcept;
    ~DispatchThreadRunner() noexcept;

    // only ever exercised (at compile-time and, if it ever reallocates, at runtime) while the owning vector of
    // runners is being populated, strictly before any of them is started - see QnxDispatchEngine::server_runners_
    DispatchThreadRunner(DispatchThreadRunner&& other) noexcept;

    DispatchThreadRunner(const DispatchThreadRunner&) = delete;
    DispatchThreadRunner& operator=(const DispatchThreadRunner&) = delete;
    DispatchThreadRunner& operator=(DispatchThreadRunner&&) = delete;

    static constexpr std::int32_t kQuitPulseCode = _PULSE_CODE_MINAVAIL;

    void Start() noexcept;

    // \brief Sends the quit pulse via the channel (if started); does not wait for the thread to actually stop.
    //        Split out from AwaitStop() so that, when several runners share one DispatchChannel, all of them can
    //        be asked to stop (one pulse each - every thread stops upon reading exactly one pulse) before waiting
    //        for any of them to actually finish.
    void RequestStop() noexcept;
    // \brief Joins this runner's thread (if started) and releases its own resources. Does not touch the
    //        (possibly shared) DispatchChannel at all - see DispatchChannel::Destroy().
    void AwaitStop() noexcept;

    void Stop() noexcept
    {
        RequestStop();
        AwaitStop();
    }

    // \brief Returns the DispatchThreadRunner whose dispatch loop the calling thread is running, or nullptr if the
    //        calling thread isn't one.
    static DispatchThreadRunner* GetCurrent() noexcept
    {
        return t_current_runner_;
    }

    QnxDispatchEngine* GetOwnerEngine() const noexcept
    {
        return owner_engine_;
    }

  private:
    void RunOnThread() noexcept;

    static std::int32_t QuitPulseCallback(message_context_t* ctp,
                                          std::int32_t code,
                                          std::uint32_t flags,
                                          void* handle) noexcept;

    // needs to register QuitPulseCallback via pulse_attach()
    friend class DispatchChannel;

    DispatchChannel& channel_;
    score::os::Dispatch& dispatch_;
    score::os::Signal& signal_;
    QnxDispatchEngine* owner_engine_;

    bool quit_flag_;

    // NOLINTNEXTLINE(score-banned-type) TODO: wait for new clarification of CB #26380215 from QNX
    std::thread thread_;
    std::mutex thread_mutex_;

    dispatch_context_t* context_pointer_;

    // identifies, for the calling thread, which DispatchThreadRunner instance's dispatch loop it is running; lets
    // QuitPulseCallback stop precisely the calling thread even when several runners share one DispatchChannel (a
    // pulse can be delivered to any thread blocked on that shared channel, not necessarily any specific one)
    static thread_local DispatchThreadRunner* t_current_runner_;

    // Suppress "AUTOSAR C++14 A11-3-1" rule finding: "Friend declarations shall not be used."
    // QnxDispatchEngine acts like a module scope
    // coverity[autosar_cpp14_a11_3_1_violation]
    friend QnxDispatchEngine;
};

}  // namespace score::message_passing::detail

#endif  // SCORE_LIB_MESSAGE_PASSING_QNX_DISPATCH_DISPATCH_THREAD_RUNNER_H
