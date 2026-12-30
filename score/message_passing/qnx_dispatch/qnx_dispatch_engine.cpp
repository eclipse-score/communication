/********************************************************************************
 * Copyright (c) 2025 Contributors to the Eclipse Foundation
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
#include "score/message_passing/qnx_dispatch/qnx_dispatch_engine.h"

#include "score/message_passing/log/log.h"
#include "score/message_passing/qnx_dispatch/qnx_resource_path.h"

#include <algorithm>
#include <array>
#include <iostream>
#include <limits>
#include <tuple>
#include <utility>

#include <sys/siginfo.h>

namespace score::message_passing
{

namespace
{

struct select_msg_t
{
    _io_msg hdr;
    sigevent select_event;
    sigevent ping_event;
};

constexpr std::uint16_t kIomgrStickySelect = _IOMGR_PRIVATE_BASE;

// Pulse signals from server to client that we have...
constexpr std::uint32_t kSignalNewData = 0U;  // new protocol message to read
constexpr std::uint32_t kSignalPing = 1U;     // ping to react on

template <typename T>
auto ValueOrTerminate(const score::cpp::expected<T, score::os::Error> expected, const std::string_view error_text) -> T
{
    if (!expected.has_value())
    {
        std::cerr << "QnxDispatchEngine: " << error_text << ": " << expected.error().ToString() << std::endl;
        std::terminate();
    }
    return expected.value();
}

template <typename T>
void IfUnexpectedTerminate(const score::cpp::expected<T, score::os::Error> expected, const std::string_view error_text)
{
    if (!expected.has_value())
    {
        std::cerr << "QnxDispatchEngine: " << error_text << ": " << expected.error().ToString() << std::endl;
        std::terminate();
    }
}

struct SelectPulseValue
{
    std::size_t index;
    std::uint32_t signal;
    std::uint32_t nonce;
};

inline std::uintptr_t PackSelectPulseValue(const SelectPulseValue value)
{
    return (static_cast<uintptr_t>(value.nonce) << 48U) + (static_cast<uintptr_t>(value.signal) << 32U) + value.index;
}

inline SelectPulseValue UnpackSelectPulseValue(const std::uintptr_t pulse_value)
{
    SelectPulseValue value{};
    value.index = static_cast<std::size_t>(pulse_value & UINT32_MAX);
    value.signal = static_cast<std::uint32_t>((pulse_value >> 32U) & std::numeric_limits<std::uint16_t>::max());
    value.nonce = static_cast<std::uint32_t>(pulse_value >> 48U);
    return value;
}

}  // namespace

thread_local bool QnxDispatchEngine::t_in_connect_callback_ = false;

QnxDispatchEngine::QnxDispatchEngine(EngineConfig config, OsResources os_resources) noexcept
    : ISharedResourceEngine{},
      memory_resource_{config.memory_resource},
      os_resources_{std::move(os_resources)},
      logger_{std::move(config.logger)},
      max_message_size_{config.max_message_size},
      client_channel_{*os_resources_.channel, *os_resources_.dispatch},
      client_runner_{client_channel_, *os_resources_.dispatch, *os_resources_.signal, this},
      server_channel_{*os_resources_.channel, *os_resources_.dispatch},
      server_runners_{config.memory_resource},
      server_blocking_limiter_{config.server_thread_count > 0U ? config.server_thread_count - 1U : 0U},
      command_queue_{[this]() noexcept {
                         WakeUpCommandQueue();
                     },
                     [this](const void* const owner) noexcept {
                         RemoveCommandsByOwner(owner);
                     }},
      poll_endpoints_{config.memory_resource},
      posix_endpoint_list_{},
      posix_receive_buffer_{config.memory_resource},
      timer_id_{},
      // attach_mutex_{},
      connect_funcs_{},
      io_funcs_{}
{
    // QNX reports the full received extent in the signed msglen field.
    constexpr auto kMaxPayloadSize = static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max()) -
                                     sizeof(io_write_t) - sizeof(std::uint8_t);
    if (max_message_size_ > kMaxPayloadSize)
    {
        LogFatal(logger_, "QnxDispatchEngine: max_message_size exceeds the QNX receive size limit");
        std::terminate();
    }

    if (!config.client_enabled && (config.server_thread_count == 0U))
    {
        LogFatal(logger_, "QnxDispatchEngine: invalid configuration, neither client nor server enabled");
        std::terminate();
    }

    SetupResourceManagerCallbacks();

    if (config.client_enabled)
    {
        client_channel_.Create();
        InitClientChannel();
        client_runner_.Start();
    }
    if (config.server_thread_count > 0U)
    {
        server_channel_.Create();
        InitServerChannel();

        // reserved up-front, and never grown past this point, so server_runners_ never needs to reallocate once
        // its elements are started
        server_runners_.reserve(config.server_thread_count);
        for (std::uint32_t i = 0U; i < config.server_thread_count; ++i)
        {
            server_runners_.emplace_back(server_channel_, *os_resources_.dispatch, *os_resources_.signal, this);
            server_runners_.back().Start();
        }
    }
}

void QnxDispatchEngine::InitServerChannel() noexcept
{
    dispatch_t* dispatch_pointer = server_channel_.GetDispatchPointer();

    // Preserve the native default minimum while accommodating the header, code byte and user payload.
    resmgr_attr_t resmgr_attr{};
    resmgr_attr.nparts_max = 1U;
    resmgr_attr.msg_max_size = static_cast<std::size_t>(
        std::max(2088U, max_message_size_ + static_cast<std::uint32_t>(sizeof(io_write_t) + sizeof(std::uint8_t))));
    IfUnexpectedTerminate(os_resources_.dispatch->resmgr_attach(
                              dispatch_pointer, &resmgr_attr, nullptr, _FTYPE_ANY, 0U, nullptr, nullptr, nullptr),
                          "Unable to set up resource manager operations");
}

void QnxDispatchEngine::InitClientChannel() noexcept
{
    dispatch_t* dispatch_pointer = client_channel_.GetDispatchPointer();
    std::int32_t side_channel_coid = client_channel_.GetSideChannelCoid();
    IfUnexpectedTerminate(
        os_resources_.dispatch->pulse_attach(dispatch_pointer, 0, kTimerPulseCode, &TimerPulseCallback, this),
        "Unable to attach timer pulse code");
    IfUnexpectedTerminate(
        os_resources_.dispatch->pulse_attach(dispatch_pointer, 0, kSelectPulseCode, &SelectPulseCallback, this),
        "Unable to attach select pulse code");
    IfUnexpectedTerminate(
        os_resources_.dispatch->pulse_attach(dispatch_pointer, 0, _PULSE_CODE_COIDDEATH, &CoidDeathPulseCallback, this),
        "Unable to attach CoidDeath pulse code");
    struct sigevent event{};
    // Suppress "AUTOSAR C++14 M5-0-21" rule finding: "Bitwise operators shall only be applied to operands of unsigned
    // underlying type.". 'SIGEV_PULSE' is a macro of QNX API, which defines bitwise operation of two flags. This macro
    // cannot be modified.
    // coverity[autosar_cpp14_m5_0_21_violation]
    event.sigev_notify = static_cast<decltype(event.sigev_notify)>(SIGEV_PULSE);
    event.sigev_coid = side_channel_coid;
    event.sigev_priority = SIGEV_PULSE_PRIO_INHERIT;
    static_assert(kTimerPulseCode <= std::numeric_limits<decltype(event.sigev_code)>::max());
    event.sigev_code = static_cast<decltype(event.sigev_code)>(kTimerPulseCode);
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-union-access) C API
    event.sigev_value.sival_int = 0;
    timer_id_ = ValueOrTerminate(os_resources_.timer->TimerCreate(CLOCK_MONOTONIC, &event), "Unable to create timer");
}

// Note 'C++14 A8-4-10':
// Suppress AUTOSAR C++14 A8-4-10 rule findigs: "A parameter shall be passed by reference if it can't be NULL."
// Justification: raw pointers are used in method signatures to maintain compatibility with the QNX API,
// which provides parameters as raw pointers.

std::int32_t QnxDispatchEngine::TimerPulseCallback(
    message_context_t* /*ctp*/,
    std::int32_t /*code*/,
    std::uint32_t /*flags*/,
    // coverity[autosar_cpp14_a8_4_10_violation]: see "Note 'C++14 A8-4-10'"
    void* handle) noexcept
{
    // Suppress "AUTOSAR C++14 M5-2-8" rule finding: "An object with integer type or pointer to void type shall not be
    // converted to an object with pointer type".
    // QNX API
    // coverity[autosar_cpp14_m5_2_8_violation]
    static_cast<QnxDispatchEngine*>(handle)->ProcessTimerQueue();
    return 0;
}

// coverity[autosar_cpp14_a8_4_10_violation]: see "Note 'C++14 A8-4-10'"
std::int32_t QnxDispatchEngine::SelectPulseCallback(
    message_context_t* ctp,
    std::int32_t /*code*/,
    std::uint32_t /*flags*/,
    // coverity[autosar_cpp14_a8_4_10_violation]: see "Note 'C++14 A8-4-10'"
    void* handle) noexcept
{
    // Suppress "AUTOSAR C++14 M5-2-8" rule finding: "An object with integer type or pointer to void type shall not be
    // converted to an object with pointer type".
    // QNX API
    // coverity[autosar_cpp14_m5_2_8_violation]
    QnxDispatchEngine& self = *static_cast<QnxDispatchEngine*>(handle);

    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-union-access) C API
    const auto pulse_value = reinterpret_cast<std::uintptr_t>(ctp->msg->pulse.value.sival_ptr);
    const auto value = UnpackSelectPulseValue(pulse_value);
    if ((value.index >= self.poll_endpoints_.size()) ||
        (static_cast<std::uint32_t>(self.poll_endpoints_[value.index].nonce) != value.nonce) ||
        (self.poll_endpoints_[value.index].endpoint == nullptr))
    {
        // invalid or obsolete pulse; return without doing anything
        return 0;
    }
    if (value.signal == kSignalPing)
    {
        self.poll_endpoints_[value.index].endpoint->ping();
    }
    else
    {
        // event though it comes from IPC, we can only receive signals that we have registered locally,
        // and we only register kSignalPing and kSignalNewData. So, it's kSignalNewData here.
        self.poll_endpoints_[value.index].endpoint->input();
    }
    return 0;
}

// coverity[autosar_cpp14_a8_4_10_violation]: see "Note 'C++14 A8-4-10'"
std::int32_t QnxDispatchEngine::CoidDeathPulseCallback(
    message_context_t* ctp,
    std::int32_t /*code*/,
    std::uint32_t /*flags*/,
    // coverity[autosar_cpp14_a8_4_10_violation]: see "Note 'C++14 A8-4-10'"
    void* handle) noexcept
{
    // Suppress "AUTOSAR C++14 M5-2-8" rule finding: "An object with integer type or pointer to void type shall not be
    // converted to an object with pointer type".
    // QNX API
    // coverity[autosar_cpp14_m5_2_8_violation]
    QnxDispatchEngine& self = *static_cast<QnxDispatchEngine*>(handle);
    LogDebug(self.logger_, "QnxDispatchEngine::CoidDeathPulseCallback ", &self);

    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-union-access) C API
    const std::int32_t coid = ctp->msg->pulse.value.sival_int;

    const auto coid_expected = self.os_resources_.channel->ConnectServerInfo(0, coid, nullptr);
    if (coid_expected.has_value() && (coid_expected.value() == coid))
    {
        LogDebug(self.logger_, "QnxDispatchEngine::CoidDeathPulseCallback pulse obsolete ", &self);
        // we already got new connection with the same fd; return without doing anything
        return 0;
    }

    const auto found = std::find_if(
        self.poll_endpoints_.begin(), self.poll_endpoints_.end(), [coid](const PollEndpoint& poll) noexcept {
            return (poll.endpoint != nullptr) && (poll.endpoint->fd == coid);
        });
    if (found != self.poll_endpoints_.end())
    {
        LogDebug(self.logger_, "QnxDispatchEngine::CoidDeathPulseCallback crash pulse ", &self);
        // simulate input and trigger input fault. Shall only happen on unclean disconnects
        found->endpoint->input();
    }
    return 0;
}

QnxDispatchEngine::~QnxDispatchEngine() noexcept
{
    // enforce joining client and server threads, if they are running
    // otherwise we would depend on order of destruction of not explicitly related class members
    //
    // all server_runners_ share server_channel_, and a pulse sent to it can be picked up by any thread still
    // blocked on it - so every thread is asked to stop (one pulse each; each thread stops upon reading exactly
    // one) before we wait for any of them to actually finish. server_channel_ is only ever torn down afterwards,
    // once every server thread has already joined - unlike DispatchThreadRunner, it is never ambiguous who owns
    // (and is responsible for tearing down) the channel.
    for (auto& runner : server_runners_)
    {
        runner.RequestStop();
    }
    for (auto& runner : server_runners_)
    {
        runner.AwaitStop();
    }
    server_channel_.Destroy();

    if (client_channel_.GetDispatchPointer() != nullptr)
    {
        // client was initialized, which means timer was created
        score::cpp::ignore = os_resources_.timer->TimerDestroy(timer_id_);
        client_runner_.Stop();
        client_channel_.Destroy();
    }
}

score::cpp::expected<std::int32_t, score::os::Error> QnxDispatchEngine::TryOpenClientConnection(
    std::string_view identifier) noexcept
{
    const detail::QnxResourcePath path{identifier};
    // NOLINTNEXTLINE(score-banned-function) implementing FFI wrapper
    return os_resources_.fcntl->open(path.c_str(),
                                     score::os::Fcntl::Open::kReadWrite | score::os::Fcntl::Open::kCloseOnExec);
}

void QnxDispatchEngine::CloseClientConnection(std::int32_t client_fd) noexcept
{
    // NOLINTNEXTLINE(score-banned-function) implementing FFI wrapper
    score::cpp::ignore = os_resources_.unistd->close(client_fd);
}

void QnxDispatchEngine::RegisterPosixEndpoint(PosixEndpointEntry& endpoint) noexcept
{
    SCORE_LANGUAGE_FUTURECPP_ASSERT_PRD(IsOnClientCallbackThread());

    const auto needed_buffer_size = static_cast<std::size_t>(endpoint.max_receive_size) + 1U;
    if (posix_receive_buffer_.size() < needed_buffer_size)
    {
        posix_receive_buffer_.resize(needed_buffer_size);
    }

    posix_endpoint_list_.push_back(endpoint);

    std::size_t index = poll_endpoints_.size();
    const auto found =
        std::find_if(poll_endpoints_.begin(), poll_endpoints_.end(), [](const PollEndpoint& poll) noexcept {
            return poll.endpoint == nullptr;
        });
    if (found != poll_endpoints_.end())
    {
        index = static_cast<std::size_t>(std::distance(poll_endpoints_.begin(), found));
        found->endpoint = &endpoint;
        ++found->nonce;
    }
    else
    {
        // LCOV_EXCL_START
        if (index == UINT32_MAX)
        {
            // not realistic to happen, but let's make our linters happy
            return;
            // - in this unrealistic situation we won't get notifications from the server,
            // but otherwise should be "fine". Our cleanup procedures ignore non-registered entries
        }
        // LCOV_EXCL_STOP

        poll_endpoints_.push_back(PollEndpoint{&endpoint, 0U, {}});
        // now at poll_endpoints_[index]
    }
    const auto nonce = poll_endpoints_[index].nonce;

    select_msg_t select_msg{};
    select_msg.hdr.type = _IO_MSG;
    select_msg.hdr.combine_len = sizeof(select_msg.hdr);
    select_msg.hdr.mgrid = kIomgrStickySelect;
    select_msg.hdr.subtype = 0U;

    auto& registered_events = poll_endpoints_[index].registered_events;
    const std::array registrations{std::make_tuple(kSignalNewData, &select_msg.select_event, &registered_events[0U]),
                                   std::make_tuple(kSignalPing, &select_msg.ping_event, &registered_events[1U])};
    for (const auto& [signal, event_ptr, registered] : registrations)
    {
        SelectPulseValue value{};
        value.index = index;
        value.signal = signal;
        value.nonce = nonce;
        const uintptr_t pulse_value = PackSelectPulseValue(value);

        std::int32_t side_channel_coid = client_channel_.GetSideChannelCoid();
        SIGEV_PULSE_INIT(event_ptr, side_channel_coid, SIGEV_PULSE_PRIO_INHERIT, kSelectPulseCode, pulse_value);

        // NOLINTNEXTLINE(score-banned-function) implementing FFI wrapper
        const auto register_expected = os_resources_.channel->MsgRegisterEvent(event_ptr, endpoint.fd);
        if (!register_expected.has_value())
        {
            LogError(logger_,
                     "QnxDispatchEngine::RegisterPosixEndpoint ",
                     this,
                     " MsgRegisterEvent error ",
                     register_expected.error().ToString());
        }
        registered->event = *event_ptr;
        registered->is_registered = register_expected.has_value();
    }

    // NOLINTBEGIN(score-banned-function) implementing FFI wrapper
    const auto send_expected =
        os_resources_.channel->MsgSend(endpoint.fd, &select_msg, sizeof(select_msg), nullptr, 0UL);
    // NOLINTEND(score-banned-function) implementing FFI wrapper
    if (!send_expected.has_value())
    {
        LogError(logger_,
                 "QnxDispatchEngine::RegisterPosixEndpoint ",
                 this,
                 " MsgSend error ",
                 send_expected.error().ToString());
    }
}

void QnxDispatchEngine::UnregisterPosixEndpoint(PosixEndpointEntry& endpoint) noexcept
{
    SCORE_LANGUAGE_FUTURECPP_ASSERT_PRD(IsOnClientCallbackThread());

    score::cpp::ignore = posix_endpoint_list_.erase(posix_endpoint_list_.iterator_to(endpoint));
    UnselectEndpoint(endpoint);
}

void QnxDispatchEngine::UnselectEndpoint(PosixEndpointEntry& endpoint) noexcept
{
    const auto found =
        std::find_if(poll_endpoints_.begin(), poll_endpoints_.end(), [&endpoint](const PollEndpoint& poll) noexcept {
            return poll.endpoint == &endpoint;
        });
    if (found != poll_endpoints_.end())  // LCOV_EXCL_BR_LINE for unrealisting condition of insertion failure
    {
        found->endpoint = nullptr;

        for (auto& registered : found->registered_events)
        {
            if (!registered.is_registered)
            {
                continue;
            }
            registered.is_registered = false;
            // NOLINTNEXTLINE(score-banned-function) implementing FFI wrapper
            const auto unregister_expected = os_resources_.channel->MsgUnregisterEvent(&registered.event);
            if (!unregister_expected.has_value())
            {
                LogError(logger_,
                         "QnxDispatchEngine::UnselectEndpoint ",
                         this,
                         " MsgUnregisterEvent error ",
                         unregister_expected.error().ToString());
            }
        }
    }

    if (!endpoint.disconnect.empty())
    {
        endpoint.disconnect();
    }
}

void QnxDispatchEngine::EnqueueCommand(CommandQueueEntry& entry,
                                       const TimePoint until,
                                       CommandCallback callback,
                                       const void* const owner) noexcept
{
    command_queue_.Enqueue(entry, until, std::move(callback), owner);
}

void QnxDispatchEngine::CleanUpOwner(const void* const owner) noexcept
{
    command_queue_.CleanUpOwner(owner, IsOnClientCallbackThread());
}

QnxDispatchEngine* QnxDispatchEngine::GetOwnerOfCurrentThread() noexcept
{
    const auto* const runner = detail::DispatchThreadRunner::GetCurrent();
    return (runner != nullptr) ? runner->GetOwnerEngine() : nullptr;
}

score::cpp::expected_blank<score::os::Error> QnxDispatchEngine::TryBeginBlockingCall() noexcept
{
    // The listener attribute lock still held by io_open prevents reserved-worker progress.
    if (t_in_connect_callback_)
    {
        return score::cpp::make_unexpected(score::os::Error::createFromErrno(EDEADLK));
    }

    // decided by the calling thread's own engine, which can differ from this one
    QnxDispatchEngine* const owner = GetOwnerOfCurrentThread();
    if (owner == nullptr)
    {
        return {};
    }
    if (owner->IsOnClientCallbackThread())
    {
        // the replies are processed by this very thread
        return score::cpp::make_unexpected(score::os::Error::createFromErrno(EDEADLK));
    }
    if (!owner->server_blocking_limiter_.TryAcquire())
    {
        LogWarn(
            owner->logger_, "QnxDispatchEngine::TryBeginBlockingCall ", owner, " keeping the last server thread free");
        return score::cpp::make_unexpected(score::os::Error::createFromErrno(EDEADLK));
    }
    return {};
}

void QnxDispatchEngine::EndBlockingCall() noexcept
{
    QnxDispatchEngine* const owner = GetOwnerOfCurrentThread();
    if ((owner != nullptr) && !owner->IsOnClientCallbackThread())
    {
        owner->server_blocking_limiter_.Release();
    }
}

score::cpp::expected_blank<score::os::Error> QnxDispatchEngine::SendProtocolMessage(
    const std::int32_t fd,
    std::uint8_t code,
    const score::cpp::span<const std::uint8_t> message) noexcept
{
    constexpr auto kVectorCount = 2UL;
    std::array<iov_t, kVectorCount> io{};
    // NOLINTBEGIN(cppcoreguidelines-pro-type-union-access) C API
    io[0].iov_base = &code;
    io[0].iov_len = sizeof(code);
    // Suppress "AUTOSAR C++14 A5-2-3" rule finding: A cast shall not remove any const or volatile
    // qualification from the type of a pointer or reference.
    // Rationale: OS API
    // coverity[autosar_cpp14_a5_2_3_violation]
    io[1].iov_base = const_cast<std::uint8_t*>(message.data());
    io[1].iov_len = static_cast<std::size_t>(message.size());
    // NOLINTEND(cppcoreguidelines-pro-type-union-access) C API
    auto result_expected = os_resources_.uio->writev(fd, io.data(), static_cast<std::int32_t>(io.size()));
    if (result_expected.has_value())
    {
        return {};
    }
    return score::cpp::make_unexpected(result_expected.error());
}

score::cpp::expected<score::cpp::span<const std::uint8_t>, score::os::Error> QnxDispatchEngine::ReceiveProtocolMessage(
    const std::int32_t fd,
    std::uint8_t& code) noexcept
{
    // NOLINTNEXTLINE(score-banned-function) implementing FFI wrapper
    auto size_expected = os_resources_.unistd->read(fd, posix_receive_buffer_.data(), posix_receive_buffer_.size());
    if (!size_expected.has_value())
    {
        return score::cpp::make_unexpected(size_expected.error());
    }
    ssize_t size = size_expected.value();
    if (size < 1)
    {
        // other side disconnected
        return score::cpp::make_unexpected(score::os::Error::createFromErrno(EPIPE));
    }
    code = posix_receive_buffer_[0];
    const auto span_size = static_cast<score::cpp::span<const std::uint8_t>::size_type>(size) - 1U;
    return score::cpp::span<const std::uint8_t>{&posix_receive_buffer_[1], span_size};
}

void QnxDispatchEngine::WakeUpCommandQueue() noexcept
{
    std::int32_t side_channel_coid = client_channel_.GetSideChannelCoid();
    // NOLINTNEXTLINE(score-banned-function) implementing FFI wrapper
    score::cpp::ignore = os_resources_.channel->MsgSendPulse(side_channel_coid, -1, kTimerPulseCode, 0);
}

void QnxDispatchEngine::RemoveCommandsByOwner(const void* const owner) noexcept
{
    posix_endpoint_list_.remove_and_dispose_if(
        [owner](auto& endpoint) noexcept {
            return endpoint.owner == owner;
        },
        [this](auto* endpoint) noexcept {
            UnselectEndpoint(*endpoint);
        });
}

void QnxDispatchEngine::ProcessTimerQueue() noexcept
{
    const auto wait = command_queue_.ProcessQueue(Clock::now());
    if (!wait.has_value())
    {
        // no future event to wait for (yet); no need to re-arm timer
        return;
    }
    // +1 avoids a zero value, which would disarm the timer; unsigned arithmetic wraps without overflow UB
    const auto distance =
        static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(*wait).count()) + 1U;
    struct _itimer itimer{};
    itimer.nsec = distance;
    itimer.interval_nsec = 0U;
    score::cpp::ignore = os_resources_.timer->TimerSettime(timer_id_, 0, &itimer, nullptr);
}

void QnxDispatchEngine::SetupResourceManagerCallbacks() noexcept
{
    // pre-configure resmgr callback data
    os_resources_.iofunc->iofunc_func_init(static_cast<std::uint32_t>(_RESMGR_CONNECT_NFUNCS),
                                           &connect_funcs_,
                                           static_cast<std::uint32_t>(_RESMGR_IO_NFUNCS),
                                           &io_funcs_);
    // Suppress "AUTOSAR C++14 M5-2-6", The rule states: "A cast shall not convert a pointer to a function
    // to any other pointer type, including a pointer to function type used."
    // QNX API
    // coverity[autosar_cpp14_m5_2_6_violation]
    connect_funcs_.open = &io_open;
    // coverity[autosar_cpp14_m5_2_6_violation]
    io_funcs_.write = &io_write;
    // coverity[autosar_cpp14_m5_2_6_violation]
    io_funcs_.read = &io_read;
    // coverity[autosar_cpp14_m5_2_6_violation]
    io_funcs_.close_ocb = &io_close_ocb;
    // coverity[autosar_cpp14_m5_2_6_violation]
    io_funcs_.msg = &io_msg;
}

score::cpp::expected_blank<score::os::Error> QnxDispatchEngine::StartServer(ResourceManagerServer& server,
                                                                            const QnxResourcePath& path) noexcept
{
    if (server_channel_.GetDispatchPointer() == nullptr)
    {
        // server functionality was disabled via EngineConfig::server_thread_count == 0
        return score::cpp::make_unexpected(score::os::Error::createFromErrno(ENOSYS));
    }

    // QNX defect PR# 2561573: resmgr_attach/message_attach calls are not thread-safe for the same dispatch_pointer
    std::lock_guard guard(server_channel_.GetMutex());

    const auto id_expected = os_resources_.dispatch->resmgr_attach(server_channel_.GetDispatchPointer(),
                                                                   nullptr,
                                                                   path.c_str(),
                                                                   _FTYPE_ANY,
                                                                   static_cast<std::uint32_t>(_RESMGR_FLAG_SELF),
                                                                   &connect_funcs_,
                                                                   &io_funcs_,
                                                                   &server);
    if (!id_expected.has_value())
    {
        return score::cpp::make_unexpected(id_expected.error());
    }
    server.resmgr_id_ = id_expected.value();

    // pre-configure resmgr access rights data; attr member is from the extended_dev_attr_t base class

    // Suppress "AUTOSAR C++14 M5-0-21" rule finding: "Bitwise operators shall only be applied
    // to operands of unsigned underlying type.".
    // All permission macros (S_IRUSR, S_IWUSR, etc.) are defined as unsigned constants.
    // The bitwise OR operation is performed exclusively on unsigned values,
    // and the result is assigned to an auto-deduced unsigned type
    // coverity[autosar_cpp14_m5_0_21_violation]
    constexpr auto perm_0666 = static_cast<std::uint32_t>(S_IRUSR) | static_cast<std::uint32_t>(S_IWUSR) |
                               static_cast<std::uint32_t>(S_IRGRP) | static_cast<std::uint32_t>(S_IWGRP) |
                               static_cast<std::uint32_t>(S_IROTH) | static_cast<std::uint32_t>(S_IWOTH);
    constexpr mode_t attrMode{static_cast<std::uint32_t>(S_IFNAM) | perm_0666};
    os_resources_.iofunc->iofunc_attr_init(&server.attr, attrMode, nullptr, nullptr);

    return {};
}

void QnxDispatchEngine::StopServer(ResourceManagerServer& server) noexcept
{
    {
        // QNX defect PR# 2561573: resmgr_attach/message_attach calls are not thread-safe for the same dispatch_pointer
        std::lock_guard guard(server_channel_.GetMutex());
        if (server.resmgr_id_ != -1)
        {
            const auto result = os_resources_.dispatch->resmgr_detach(server_channel_.GetDispatchPointer(),
                                                                      server.resmgr_id_,
                                                                      static_cast<std::uint32_t>(_RESMGR_DETACH_CLOSE));
            if (!result.has_value())
            {
                LogFatal(logger_, "QnxDispatchEngine: resmgr_detach failed: ", result.error().ToString());
                std::terminate();
            }
            server.resmgr_id_ = -1;
        }
    }

    // Native detach waits for open callouts, but outstanding I/O can defer OCB closure.
    std::unique_lock lock(server.connections_mutex_);
    server.connections_closed_.wait(lock, [&server]() {
        return server.connection_count_ == 0U;
    });
}

// Suppress "AUTOSAR C++14 A9-5-1", The rule states: "Unions shall not be used."
// QNX union.
std::int32_t QnxDispatchEngine::io_open(resmgr_context_t* const ctp,
                                        // coverity[autosar_cpp14_a9_5_1_violation]
                                        io_open_t* const msg,
                                        // coverity[autosar_cpp14_a8_4_10_violation]: see "Note 'C++14 A8-4-10'"
                                        RESMGR_HANDLE_T* const handle,
                                        void* const /*extra*/) noexcept
{
    ResourceManagerServer& server = ResmgrHandleToServer(handle);
    QnxDispatchEngine& self = *server.engine_;
    auto& iofunc = self.GetOsResources().iofunc;
    LogDebug(self.logger_, "QnxDispatchEngine io-open ", &self);

    score::cpp::ignore = iofunc->iofunc_attr_lock(&server.attr);
    const score::cpp::expected_blank<std::int32_t> status =
        iofunc->iofunc_open(ctp, msg, &server.attr, nullptr, nullptr);
    if (!status.has_value())
    {
        score::cpp::ignore = iofunc->iofunc_attr_unlock(&server.attr);
        return status.error();
    }

    const bool previous_connect_callback = std::exchange(t_in_connect_callback_, true);
    const auto result = server.ProcessConnect(ctp, msg);
    t_in_connect_callback_ = previous_connect_callback;
    score::cpp::ignore = iofunc->iofunc_attr_unlock(&server.attr);
    return result;
}

// Suppress "AUTOSAR C++14 A9-5-1" rule finding: "Unions shall not be used.".
score::cpp::expected_blank<std::int32_t> QnxDispatchEngine::AttachConnection(
    resmgr_context_t* const ctp,
    // coverity[autosar_cpp14_a9_5_1_violation] 'io_open_t' type is defined by the QNX API.
    io_open_t* const msg,
    ResourceManagerServer& server,
    ResourceManagerConnection& connection) noexcept
{
    QnxDispatchEngine& self = *server.engine_;
    auto& os_resources = self.GetOsResources();
    auto& iofunc = os_resources.iofunc;
    {
        std::lock_guard lock(server.connections_mutex_);
        ++server.connection_count_;
    }
    const auto result = iofunc->iofunc_ocb_attach(ctp, msg, &connection, &server.attr, nullptr);
    if (!result.has_value())
    {
        std::lock_guard lock(server.connections_mutex_);
        --server.connection_count_;
        server.connections_closed_.notify_all();
    }
    return result;
}

// coverity[autosar_cpp14_a8_4_10_violation]: see "Note 'C++14 A8-4-10'"
std::int32_t QnxDispatchEngine::io_write(resmgr_context_t* const ctp,
                                         // coverity[autosar_cpp14_a9_5_1_violation]
                                         // coverity[autosar_cpp14_a8_4_10_violation]: see "Note 'C++14 A8-4-10'"
                                         io_write_t* const msg,
                                         RESMGR_OCB_T* const ocb) noexcept
{
    QnxDispatchEngine& self = *OcbToServer(ocb).engine_;
    auto& iofunc = self.GetOsResources().iofunc;

    // check if the write operation is allowed
    auto result = iofunc->iofunc_write_verify(ctp, msg, ocb, nullptr);
    if (!result.has_value())
    {
        return result.error();
    }

    // check if we are requested to do just a plain write
    if ((msg->i.xtype & static_cast<std::uint32_t>(_IO_XTYPE_MASK)) != static_cast<std::uint32_t>(_IO_XTYPE_NONE))
    {
        return ENOSYS;
    }

    // get the number of bytes we were asked to write, check that there are enough bytes in the message

    // Suppress following rule findings:
    // - "AUTOSAR C++14 A4-7-1": "An integer expression shall not lead to data loss.".
    // - "AUTOSAR C++14 A5-2-2": "Traditional C-style casts shall not be used.".
    // - "AUTOSAR C++14 A5-16-1": "The ternary conditional operator shall not be used as a sub-expression.".
    // - "AUTOSAR C++14 M5-0-4": "An implicit integral conversion shall not change the signedness of the underlying
    // type.".
    // - "AUTOSAR C++14 M5-0-21": "Bitwise operators shall only be applied to operands of unsigned underlying type.".
    // The findings relate to _IO_WRITE_GET_NBYTES macro which is a part of QNX API and cannot be modified.
    // coverity[autosar_cpp14_a4_7_1_violation]
    // coverity[autosar_cpp14_a5_2_2_violation]
    // coverity[autosar_cpp14_a5_16_1_violation]
    // coverity[autosar_cpp14_m5_0_4_violation]
    // coverity[autosar_cpp14_m5_0_21_violation]
    const std::size_t nbytes = _IO_WRITE_GET_NBYTES(msg);
    if (nbytes < 1U)
    {
        return EBADMSG;
    }

    // check that the message doesn't ask us to access beyond the valid part of the message
    // this may happen either if we have not received the whole message (ctp->info.msglen < ctp->info.srcmsglen)
    // or if the sent message is malformed (nbytes field contains incorrect information)
    const auto nbytes_max = static_cast<std::int64_t>(ctp->info.msglen) - static_cast<std::int64_t>(ctp->offset) -
                            static_cast<std::int64_t>(sizeof(io_write_t));
    if (nbytes > static_cast<std::size_t>(nbytes_max))
    {
        return EMSGSIZE;
    }

    // the message payload starts right after the io_write_t message header

    // Suppress "AUTOSAR C++14 M5-0-15" rule findings: "Array indexing shall be the only form of pointer arithmetic.".
    // Rationale: Pointer arithmetic used to access payload after io_write_t header, layout is guaranteed by QNX API.

    // NOLINTBEGIN(cppcoreguidelines-pro-bounds-pointer-arithmetic) C API
    // coverity[autosar_cpp14_m5_0_15_violation] see Rationale above
    // coverity[autosar_cpp14_m5_2_8_violation] handling raw data from C-style API payload
    const auto buffer = const_cast<const std::uint8_t*>(static_cast<std::uint8_t*>(static_cast<void*>(&msg[1])));
    const std::uint8_t code = buffer[0];
    // coverity[autosar_cpp14_m5_0_15_violation] see Rationale above
    const score::cpp::span<const std::uint8_t> message = {
        &buffer[1], static_cast<score::cpp::span<std::uint8_t>::size_type>(nbytes - 1U)};
    // NOLINTEND(cppcoreguidelines-pro-bounds-pointer-arithmetic) C API

    // TODO: close connection on false (once this functionality is demanded)
    // A single worker also serializes detach-triggered disconnect callbacks through this attribute lock.
    const bool concurrent_callbacks = self.server_runners_.size() > 1U;
    if (concurrent_callbacks)
    {
        score::cpp::ignore = iofunc->iofunc_attr_unlock(&ocb->attr->attr);
    }
    score::cpp::ignore = OcbToConnection(ocb).ProcessInput(code, message);
    if (concurrent_callbacks)
    {
        score::cpp::ignore = iofunc->iofunc_attr_lock(&ocb->attr->attr);
    }

    _IO_SET_WRITE_NBYTES(ctp, static_cast<std::int64_t>(nbytes));
    return EOK;
}

// coverity[autosar_cpp14_a8_4_10_violation]: see "Note 'C++14 A8-4-10'"
std::int32_t QnxDispatchEngine::io_read(resmgr_context_t* const ctp,
                                        // coverity[autosar_cpp14_a9_5_1_violation]
                                        // coverity[autosar_cpp14_a8_4_10_violation]: see "Note 'C++14 A8-4-10'"
                                        io_read_t* const msg,
                                        RESMGR_OCB_T* const ocb) noexcept
{
    QnxDispatchEngine& self = *OcbToServer(ocb).engine_;
    auto& iofunc = self.GetOsResources().iofunc;

    auto result = iofunc->iofunc_read_verify(ctp, msg, ocb, nullptr);
    if (!result.has_value())
    {
        return result.error();
    }

    if ((msg->i.xtype & static_cast<std::uint32_t>(_IO_XTYPE_MASK)) != static_cast<std::uint32_t>(_IO_XTYPE_NONE))
    {
        return ENOSYS;
    }

    // Suppress following rule findings:
    // - "AUTOSAR C++14 A4-7-1": "An integer expression shall not lead to data loss.".
    // - "AUTOSAR C++14 A5-2-2": "Traditional C-style casts shall not be used.".
    // - "AUTOSAR C++14 A5-16-1": "The ternary conditional operator shall not be used as a sub-expression.".
    // - "AUTOSAR C++14 M5-0-4": "An implicit integral conversion shall not change the signedness of the underlying
    //    type.".
    // - "AUTOSAR C++14 M5-0-21": "Bitwise operators shall only be applied to operands of unsigned underlying type.".
    // The findings relate to _IO_READ_GET_NBYTES macro which is a part of QNX API and cannot be modified.
    // coverity[autosar_cpp14_a4_7_1_violation]
    // coverity[autosar_cpp14_a5_2_2_violation]
    // coverity[autosar_cpp14_a5_16_1_violation]
    // coverity[autosar_cpp14_m5_0_4_violation]
    // coverity[autosar_cpp14_m5_0_21_violation]
    const size_t nbytes = _IO_READ_GET_NBYTES(msg);
    if (nbytes == 0U)
    {
        _IO_SET_READ_NBYTES(ctp, 0);
        return _RESMGR_NPARTS(0);
    }

    ResourceManagerConnection& connection = OcbToConnection(ocb);
    return connection.ProcessReadRequest(ctp);
}

std::int32_t QnxDispatchEngine::io_msg(resmgr_context_t* const ctp,
                                       // coverity[autosar_cpp14_a9_5_1_violation]
                                       io_msg_t* const msg,
                                       // coverity[autosar_cpp14_a8_4_10_violation]: see "Note 'C++14 A8-4-10'"
                                       RESMGR_OCB_T* const ocb) noexcept
{
    if (static_cast<std::uint32_t>(msg->i.mgrid) != static_cast<std::uint32_t>(kIomgrStickySelect))
    {
        return ENOSYS;
    }

    QnxDispatchEngine& self = *OcbToServer(ocb).engine_;
    auto& dispatch = self.GetOsResources().dispatch;
    auto& channel = self.GetOsResources().channel;

    LogDebug(self.logger_, "QnxDispatchEngine::io_msg ", &self);
    ResourceManagerConnection& connection = OcbToConnection(ocb);

    select_msg_t select_msg{};
    const auto read_expected = dispatch->resmgr_msgget(ctp, &select_msg, sizeof(select_msg), 0UL);
    if (!read_expected.has_value())
    {
        LogError(self.logger_,
                 "QnxDispatchEngine::io_msg ",
                 &self,
                 " resmgr_msgget error ",
                 read_expected.error().ToString());
        return read_expected.error().GetOsDependentErrorCode();
    }
    if (read_expected.value() < sizeof(select_msg))
    {
        LogError(self.logger_, "QnxDispatchEngine::io_msg ", &self, " message size too small");
        return EBADMSG;
    }

    {
        std::lock_guard lock(connection.events_mutex_);
        connection.rcvid_ = ctp->rcvid;
        connection.select_event_ = select_msg.select_event;
        connection.ping_event_ = select_msg.ping_event;
    }
    // Publish first so producers either deliver through the new events or are seen by this FIFO check.
    // Do not hold the event mutex while HasSomethingToRead takes the concrete connection's send mutex.
    if (connection.HasSomethingToRead())
    {
        std::lock_guard lock(connection.events_mutex_);
        score::cpp::ignore = channel->MsgDeliverEvent(connection.rcvid_, &connection.select_event_);
    }
    return EOK;
}

std::int32_t QnxDispatchEngine::io_close_ocb(resmgr_context_t* const ctp,
                                             void* const /*reserved*/,
                                             // coverity[autosar_cpp14_a8_4_10_violation]: see "Note 'C++14 A8-4-10'"
                                             RESMGR_OCB_T* const ocb) noexcept
{
    ResourceManagerServer& server = OcbToServer(ocb);
    QnxDispatchEngine& self = *server.engine_;
    auto& iofunc = self.GetOsResources().iofunc;
    auto& channel = self.GetOsResources().channel;

    ResourceManagerConnection& connection = OcbToConnection(ocb);

    {
        std::lock_guard lock(connection.events_mutex_);
        score::cpp::ignore = channel->MsgDeliverEvent(connection.rcvid_, &connection.select_event_);
    }

    score::cpp::ignore = iofunc->iofunc_attr_lock(&ocb->attr->attr);
    score::cpp::ignore = iofunc->iofunc_ocb_detach(ctp, ocb);
    score::cpp::ignore = iofunc->iofunc_attr_unlock(&ocb->attr->attr);

    connection.ProcessDisconnect();
    {
        // ProcessDisconnect can destroy the OCB; notify before releasing the last server use.
        std::lock_guard lock(server.connections_mutex_);
        SCORE_LANGUAGE_FUTURECPP_ASSERT_PRD(server.connection_count_ > 0U);
        --server.connection_count_;
        server.connections_closed_.notify_all();
    }
    return EOK;
}

}  // namespace score::message_passing
