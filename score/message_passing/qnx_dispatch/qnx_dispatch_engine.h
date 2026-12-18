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
#ifndef SCORE_LIB_MESSAGE_PASSING_QNX_DISPATCH_QNX_DISPATCH_ENGINE_H
#define SCORE_LIB_MESSAGE_PASSING_QNX_DISPATCH_QNX_DISPATCH_ENGINE_H

#include <score/callback.hpp>
#include <score/memory.hpp>
#include <score/span.hpp>
#include <score/vector.hpp>
#include <array>

#include "score/message_passing/blocking_call_limiter.h"
#include "score/message_passing/i_shared_resource_engine.h"
#include "score/message_passing/qnx_dispatch/dispatch_thread_runner.h"
#include "score/message_passing/qnx_dispatch/qnx_resource_path.h"
#include "score/message_passing/timed_command_queue_driver.h"
#include "score/os/fcntl.h"
#include "score/os/qnx/channel.h"
#include "score/os/qnx/dispatch.h"
#include "score/os/qnx/iofunc.h"
#include "score/os/qnx/timer_impl.h"
#include "score/os/sys_uio.h"
#include "score/os/unistd.h"
#include "score/os/utils/signal_impl.h"

#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <thread>

namespace score::message_passing
{

/// \brief Class encapsulating resources needed for QNX Dispatch Client/Server implementation
/// \details The class provides access to OSAL resources, a memory resource, an optional client dispatch worker,
///          a configurable pool of server dispatch workers, and a timed command queue. It implements the message
///          exchange transport over QNX resource-manager connections.
///          The class is supposed to be shared via std::shared_ptr between its consumers (client and server factories,
///          server objects, client and server connections).
///          One or more instances of this class, with separate background threads and potentially separate memory
///          resources, can co-exist in the same process, if needed.
class QnxDispatchEngine final : public ISharedResourceEngine
{
  public:
    struct OsResources
    {
        // Suppress "AUTOSAR C++14 M11-0-1" rule findings. This rule states: "Member data in non-POD class types shall
        // be private.". We need these data elements to be organized into a coherent organized data structure.
        // Suppress "AUTOSAR C++14 A9-6-1" rule findings. This rule states: "Data types used for interfacing with
        // hardware or conforming to communication protocols shall be trivial, standard-layout and only contain members
        // of types with defined sizes." False-positive: structure is not meant to be serialized
        // coverity[autosar_cpp14_m11_0_1_violation]
        // coverity[autosar_cpp14_a9_6_1_violation]
        score::cpp::pmr::unique_ptr<score::os::Channel> channel{};
        // coverity[autosar_cpp14_m11_0_1_violation]
        // coverity[autosar_cpp14_a9_6_1_violation]
        score::cpp::pmr::unique_ptr<score::os::Dispatch> dispatch{};
        // coverity[autosar_cpp14_m11_0_1_violation]
        // coverity[autosar_cpp14_a9_6_1_violation]
        score::cpp::pmr::unique_ptr<score::os::Fcntl> fcntl{};
        // coverity[autosar_cpp14_m11_0_1_violation]
        // coverity[autosar_cpp14_a9_6_1_violation]
        score::cpp::pmr::unique_ptr<score::os::IoFunc> iofunc{};
        // coverity[autosar_cpp14_m11_0_1_violation]
        // coverity[autosar_cpp14_a9_6_1_violation]
        score::cpp::pmr::unique_ptr<score::os::Signal> signal{};
        // coverity[autosar_cpp14_m11_0_1_violation]
        // coverity[autosar_cpp14_a9_6_1_violation]
        score::cpp::pmr::unique_ptr<score::os::qnx::Timer> timer{};
        // coverity[autosar_cpp14_m11_0_1_violation]
        // coverity[autosar_cpp14_a9_6_1_violation]
        score::cpp::pmr::unique_ptr<score::os::SysUio> uio{};
        // coverity[autosar_cpp14_m11_0_1_violation]
        // coverity[autosar_cpp14_a9_6_1_violation]
        score::cpp::pmr::unique_ptr<score::os::Unistd> unistd{};
    };

    using QnxResourcePath = detail::QnxResourcePath;

    // we don't need "extended" attributes for us, but the OSAL is written in such a way...
    // NOLINTNEXTLINE(score-struct-usage-compliance): controlled downcasting from a reference to plain C API datatype
    class ResourceManagerServer : private extended_dev_attr_t
    {
      public:
        explicit ResourceManagerServer(std::shared_ptr<QnxDispatchEngine> engine) noexcept
            : extended_dev_attr_t{}, engine_{std::move(engine)}, resmgr_id_{-1}
        {
        }

        virtual ~ResourceManagerServer() = default;

        ResourceManagerServer(const ResourceManagerServer&) = delete;
        ResourceManagerServer(ResourceManagerServer&&) = delete;
        ResourceManagerServer& operator=(const ResourceManagerServer&) = delete;
        ResourceManagerServer& operator=(ResourceManagerServer&&) = delete;

        score::cpp::expected_blank<score::os::Error> Start(const QnxResourcePath& path) noexcept
        {
            return engine_->StartServer(*this, path);
        }

        void Stop() noexcept
        {
            engine_->StopServer(*this);
        }

      protected:
        // Suppress "AUTOSAR C++14 A11-3-1" rule finding: "Friend declarations shall not be used."
        // QnxDispatchEngine acts like a module scope
        // coverity[autosar_cpp14_a11_3_1_violation]
        friend QnxDispatchEngine;

        // TODO: isolate resmgr stuff
        virtual std::int32_t ProcessConnect(resmgr_context_t* const ctp, io_open_t* const msg) noexcept = 0;

        // coverity[autosar_cpp14_m11_0_1_violation] QnxDispatchServer requires access to engine
        std::shared_ptr<QnxDispatchEngine> engine_;

      private:
        // all server_runners_ share the same dispatch_pointer_, so a single attach id suffices
        std::int32_t resmgr_id_;
        std::mutex connections_mutex_;
        std::condition_variable connections_closed_;
        std::size_t connection_count_{0U};
    };

    // NOLINTNEXTLINE(score-struct-usage-compliance): controlled downcasting from a reference to plain C API datatype
    class ResourceManagerConnection : private iofunc_ocb_t
    {
      public:
        ResourceManagerConnection() noexcept : iofunc_ocb_t{}, rcvid_{}, select_event_{}, ping_event_{}, events_mutex_{}
        {
        }

        virtual ~ResourceManagerConnection() = default;

        ResourceManagerConnection(const ResourceManagerConnection&) = delete;
        ResourceManagerConnection(ResourceManagerConnection&&) = delete;
        ResourceManagerConnection& operator=(const ResourceManagerConnection&) = delete;
        ResourceManagerConnection& operator=(ResourceManagerConnection&&) = delete;

        ResourceManagerServer& GetServer()
        {
            return QnxDispatchEngine::OcbToServer(this);
        }

      protected:
        rcvid_t rcvid_;
        sigevent select_event_;
        sigevent ping_event_;
        std::mutex events_mutex_;

      private:
        // Suppress "AUTOSAR C++14 A11-3-1" rule finding: "Friend declarations shall not be used."
        // Only QnxDispatchEngine is allowed to trigger these callbacks
        // coverity[autosar_cpp14_a11_3_1_violation]
        friend QnxDispatchEngine;

        virtual bool ProcessInput(const std::uint8_t code,
                                  const score::cpp::span<const std::uint8_t> message) noexcept = 0;
        virtual void ProcessDisconnect() noexcept = 0;
        virtual bool HasSomethingToRead() noexcept = 0;

        // TODO: isolate resmgr stuff
        virtual std::int32_t ProcessReadRequest(resmgr_context_t* const ctp) noexcept = 0;
    };

    QnxDispatchEngine(EngineConfig config, OsResources os_resources) noexcept;
    explicit QnxDispatchEngine(EngineConfig config = {}) noexcept
        : QnxDispatchEngine(config.memory_resource, std::move(config))
    {
    }
    QnxDispatchEngine(score::cpp::pmr::memory_resource* memory_resource,
                      OsResources os_resources,
                      LoggingCallback logger = GetCerrLogger()) noexcept
        : QnxDispatchEngine(EngineConfig{memory_resource, std::move(logger)}, std::move(os_resources))
    {
    }
    explicit QnxDispatchEngine(score::cpp::pmr::memory_resource* memory_resource,
                               LoggingCallback logger = GetCerrLogger()) noexcept
        : QnxDispatchEngine(EngineConfig{memory_resource, std::move(logger)})
    {
    }
    ~QnxDispatchEngine() noexcept override;

    QnxDispatchEngine(const QnxDispatchEngine&) = delete;
    QnxDispatchEngine(QnxDispatchEngine&&) = delete;
    QnxDispatchEngine& operator=(const QnxDispatchEngine&) = delete;
    QnxDispatchEngine& operator=(QnxDispatchEngine&&) = delete;

    static OsResources GetDefaultOsResources(score::cpp::pmr::memory_resource* const memory_resource) noexcept
    {
        return {score::os::Channel::Default(memory_resource),
                score::os::Dispatch::Default(memory_resource),
                score::os::Fcntl::Default(memory_resource),
                score::os::IoFunc::Default(memory_resource),
                score::cpp::pmr::make_unique<score::os::SignalImpl>(memory_resource),
                score::cpp::pmr::make_unique<score::os::qnx::TimerImpl>(memory_resource),
                score::os::SysUio::Default(memory_resource),
                score::os::Unistd::Default(memory_resource)};
    }

    score::cpp::pmr::memory_resource* GetMemoryResource() noexcept override
    {
        return memory_resource_;
    }
    const OsResources& GetOsResources() & noexcept
    {
        return os_resources_;
    }
    const OsResources&& GetOsResources() && noexcept = delete;
    const LoggingCallback& GetLogger() & noexcept override
    {
        return logger_;
    }
    const LoggingCallback&& GetLogger() && noexcept = delete;

    using FinalizeOwnerCallback = score::cpp::callback<void() /* noexcept */>;

    score::cpp::expected<std::int32_t, score::os::Error> TryOpenClientConnection(
        std::string_view identifier) noexcept override;

    void CloseClientConnection(std::int32_t client_fd) noexcept override;

    void RegisterPosixEndpoint(PosixEndpointEntry& endpoint) noexcept override;
    void UnregisterPosixEndpoint(PosixEndpointEntry& endpoint) noexcept override;

    void EnqueueCommand(CommandQueueEntry& entry,
                        const TimePoint until,
                        CommandCallback callback,
                        const void* const owner) noexcept override;

    // this call is blocking
    void CleanUpOwner(const void* const owner) noexcept override;

    score::cpp::expected_blank<score::os::Error> SendProtocolMessage(
        const std::int32_t fd,
        std::uint8_t code,
        const score::cpp::span<const std::uint8_t> message) noexcept override;
    score::cpp::expected<score::cpp::span<const std::uint8_t>, score::os::Error> ReceiveProtocolMessage(
        const std::int32_t fd,
        std::uint8_t& code) noexcept override;

    static score::cpp::expected_blank<std::int32_t> AttachConnection(resmgr_context_t* const ctp,
                                                                     io_open_t* const msg,
                                                                     ResourceManagerServer& server,
                                                                     ResourceManagerConnection& connection) noexcept;

    bool IsOnClientCallbackThread() const noexcept override
    {
        return detail::DispatchThreadRunner::GetCurrent() == &client_runner_;
    }

    bool IsClientEnabled() const noexcept
    {
        return client_channel_.GetDispatchPointer() != nullptr;
    }

    score::cpp::expected_blank<score::os::Error> TryBeginBlockingCall() noexcept override;
    void EndBlockingCall() noexcept override;

    // public, used in testing
    constexpr static std::int32_t kTimerPulseCode = detail::DispatchThreadRunner::kQuitPulseCode + 1;
    constexpr static std::int32_t kSelectPulseCode = kTimerPulseCode + 1;

  private:
    // Takes the memory resource separately, so that it is read before the config is moved from.
    QnxDispatchEngine(score::cpp::pmr::memory_resource* memory_resource, EngineConfig&& config) noexcept
        : QnxDispatchEngine(std::move(config), GetDefaultOsResources(memory_resource))
    {
    }

    enum class PulseEvent : std::int32_t
    {
        QUIT,
        TIMER
    };

    void InitServerChannel() noexcept;
    void InitClientChannel() noexcept;

    static QnxDispatchEngine* GetOwnerOfCurrentThread() noexcept;
    static thread_local bool t_in_connect_callback_;

    void WakeUpCommandQueue() noexcept;
    void RemoveCommandsByOwner(const void* const owner) noexcept;

    static std::int32_t TimerPulseCallback(message_context_t* ctp,
                                           std::int32_t code,
                                           std::uint32_t flags,
                                           void* handle) noexcept;
    static std::int32_t SelectPulseCallback(message_context_t* ctp,
                                            std::int32_t code,
                                            std::uint32_t flags,
                                            void* handle) noexcept;
    static std::int32_t CoidDeathPulseCallback(message_context_t* ctp,
                                               std::int32_t code,
                                               std::uint32_t flags,
                                               void* handle) noexcept;

    void UnselectEndpoint(PosixEndpointEntry& endpoint) noexcept;
    void ProcessTimerQueue() noexcept;

    void SetupResourceManagerCallbacks() noexcept;
    score::cpp::expected_blank<score::os::Error> StartServer(ResourceManagerServer& server,
                                                             const QnxResourcePath& path) noexcept;
    void StopServer(ResourceManagerServer& server) noexcept;

    // coverity[autosar_cpp14_a0_1_3_violation] false-positive: used in multiple class methods
    static ResourceManagerConnection& OcbToConnection(RESMGR_OCB_T* const ocb)
    {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-static-cast-downcast) by API design
        return static_cast<ResourceManagerConnection&>(*ocb);
    }

    // coverity[autosar_cpp14_a0_1_3_violation] false-positive: used in multiple class methods
    static ResourceManagerServer& ResmgrHandleToServer(RESMGR_HANDLE_T* const handle)
    {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-static-cast-downcast) by API design
        return static_cast<ResourceManagerServer&>(*handle);
    }

    // Suppress AUTOSAR C++14 A8-4-10 rule findigs: "A parameter shall be passed by reference if it can't be NULL."
    // Justification: raw pointers are used in method signatures to maintain compatibility with the QNX API,
    // which provides parameters as raw pointers.
    // coverity[autosar_cpp14_a8_4_10_violation]
    static ResourceManagerServer& OcbToServer(RESMGR_OCB_T* const ocb)
    {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-static-cast-downcast) by API design
        return *static_cast<ResourceManagerServer*>(ocb->attr);
    }

    static std::int32_t io_open(resmgr_context_t* const ctp,
                                io_open_t* const msg,
                                RESMGR_HANDLE_T* const handle,
                                void* const extra) noexcept;

    static std::int32_t io_close_ocb(resmgr_context_t* const ctp,
                                     void* const reserved,
                                     RESMGR_OCB_T* const ocb) noexcept;

    static std::int32_t io_write(resmgr_context_t* const ctp, io_write_t* const msg, RESMGR_OCB_T* const ocb) noexcept;
    static std::int32_t io_read(resmgr_context_t* const ctp, io_read_t* const msg, RESMGR_OCB_T* const ocb) noexcept;

    static std::int32_t io_msg(resmgr_context_t* ctp, io_msg_t* msg, RESMGR_OCB_T* ocb) noexcept;

    score::cpp::pmr::memory_resource* const memory_resource_;
    OsResources os_resources_;
    LoggingCallback logger_;
    const std::uint32_t max_message_size_;

    detail::DispatchChannel client_channel_;
    detail::DispatchThreadRunner client_runner_;

    // dispatch channel shared by all configured server threads (see EngineConfig::server_thread_count); its
    // teardown is only triggered once every server_runners_ thread has already stopped (see the destructor)
    detail::DispatchChannel server_channel_;
    // one background dispatch thread per configured server thread, all referencing server_channel_; reserved to
    // its final size up-front since DispatchThreadRunner is not meant to be reallocated once started
    score::cpp::pmr::vector<detail::DispatchThreadRunner> server_runners_;
    detail::BlockingCallLimiter server_blocking_limiter_;

    detail::TimedCommandQueueDriver command_queue_;

    struct RegisteredEvent
    {
        // event as returned by MsgRegisterEvent(); MsgUnregisterEvent() needs this exact (handle-carrying) copy
        sigevent event;
        bool is_registered;
    };

    struct PollEndpoint
    {
        PosixEndpointEntry* endpoint;
        std::uint16_t nonce;  // incremented each time the endpoint slot is reused, to filter out stale events
        std::array<RegisteredEvent, 2U> registered_events;  // "new data" and "ping" events
    };

    score::cpp::pmr::vector<PollEndpoint> poll_endpoints_;

    score::containers::intrusive_list<PosixEndpointEntry> posix_endpoint_list_;
    score::cpp::pmr::vector<std::uint8_t> posix_receive_buffer_;

    timer_t timer_id_;

    resmgr_connect_funcs_t connect_funcs_;
    resmgr_io_funcs_t io_funcs_;
};

}  // namespace score::message_passing

#endif  // SCORE_LIB_MESSAGE_PASSING_QNX_DISPATCH_QNX_DISPATCH_ENGINE_H
