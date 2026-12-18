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
#include <gtest/gtest.h>

#include "score/message_passing/qnx_dispatch/qnx_dispatch_server_factory.h"

#include "score/message_passing/client_server_communication.h"
#include "score/message_passing/i_server_connection.h"
#include "score/message_passing/qnx_dispatch/qnx_dispatch_engine.h"
#include "score/message_passing/qnx_dispatch/qnx_resource_path.h"
#include "score/os/mocklib/qnx/mock_channel.h"
#include "score/os/mocklib/qnx/mock_dispatch.h"

#include <fcntl.h>
#include <sys/neutrino.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <future>
#include <mutex>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace score::message_passing
{
namespace
{

using namespace ::testing;

TEST(QnxDispatchServerTest, NonRunningServers)
{
    QnxDispatchServerFactory factory{};
    {
        IServerFactory::ServerConfig server_config{};
        ServiceProtocolConfig protocol_config{};
        auto server = factory.Create(protocol_config, server_config);
        EXPECT_TRUE(server);
    }
    {
        IServerFactory::ServerConfig server_config{};
        ServiceProtocolConfig protocol_config{};
        auto server = factory.Create(protocol_config, server_config);
        EXPECT_TRUE(server);
        server->StopListening();
    }
}

TEST(QnxDispatchServerTest, RunningServersWithNoConnections)
{
    QnxDispatchServerFactory factory{};
    IServerFactory::ServerConfig server_config{};
    std::string test_prefix{"test_prefix_"};
    test_prefix += std::to_string(::getpid()) + "_";
    std::string id1{test_prefix + "1"};
    std::string id2{test_prefix + "2"};

    ServiceProtocolConfig protocol_config1{id1, 0U, 0U, 0U};
    ServiceProtocolConfig protocol_config2{id2, 0U, 0U, 0U};
    auto server1 = factory.Create(protocol_config1, server_config);
    auto server2 = factory.Create(protocol_config2, server_config);
    EXPECT_TRUE(server1);
    EXPECT_TRUE(server2);
    auto connect_callback = [](IServerConnection&) {
        return score::cpp::make_unexpected(score::os::Error::createUnspecifiedError());
    };
    EXPECT_TRUE(server1->StartListening(connect_callback).has_value());
    EXPECT_TRUE(server2->StartListening(connect_callback).has_value());
    server2->StopListening();
}

TEST(QnxDispatchServerTest, RunningServerWithConnection)
{
    QnxDispatchServerFactory factory{};
    IServerFactory::ServerConfig server_config{};
    std::string test_prefix{"test_prefix_"};
    test_prefix += std::to_string(::getpid()) + "_";
    std::string id{test_prefix + "1"};

    ServiceProtocolConfig protocol_config{id, 6U, 6U, 6U};
    auto server = factory.Create(protocol_config, server_config);
    EXPECT_TRUE(server);
    auto connect_callback = [this](IServerConnection& connection) -> std::uintptr_t {
        std::cout << "EchoConnectCallback " << &connection << std::endl;
        const pid_t client_pid = connection.GetClientIdentity().pid;
        return static_cast<std::uintptr_t>(client_pid);
    };
    auto disconnect_callback = [this](IServerConnection& connection) {
        const auto client_pid = static_cast<pid_t>(std::get<std::uintptr_t>(connection.GetUserData()));
        std::cout << "EchoDisconnectCallback " << &connection << " " << client_pid << std::endl;
    };
    auto sent_callback = [](IServerConnection& connection,
                            score::cpp::span<const std::uint8_t> message) -> score::cpp::blank {
        std::cout << "EchoSentCallback " << &connection << std::endl;
        connection.Notify(message);
        return {};
    };
    auto sent_with_reply_callback = [](IServerConnection& connection,
                                       score::cpp::span<const std::uint8_t> message) -> score::cpp::blank {
        std::cout << "EchoSentWithReplyCallback " << &connection << std::endl;
        connection.Reply(message);
        return {};
    };
    ASSERT_TRUE(server->StartListening(connect_callback, disconnect_callback, sent_callback, sent_with_reply_callback)
                    .has_value());

    const detail::QnxResourcePath path{id};
    std::int32_t fd = ::open(path.c_str(), O_RDWR | O_CLOEXEC);
    EXPECT_TRUE(fd != -1);

    // send invalid code: at the moment, we just ignore the message
    std::array<std::uint8_t, 1U> invalid_code{255U};
    EXPECT_EQ(::write(fd, invalid_code.data(), invalid_code.size()), invalid_code.size());

    // read without ready message: receive EAGAIN
    std::array<std::uint8_t, 7U> read_buffer{};
    EXPECT_EQ(::read(fd, read_buffer.data(), read_buffer.size()), -1);
    EXPECT_EQ(errno, EAGAIN);

    ::close(fd);

    server->StopListening();
}

class QnxDispatchNativeTestFixture : public Test
{
  protected:
    static constexpr std::chrono::seconds kTimeout{5};
    static constexpr std::chrono::milliseconds kObservationWindow{100};

    void WithNativeEngine(const std::uint32_t server_thread_count)
    {
        WithNativeEngine(server_thread_count,
                         QnxDispatchEngine::GetDefaultOsResources(score::cpp::pmr::get_default_resource()));
    }

    void WithNativeEngine(const std::uint32_t server_thread_count, QnxDispatchEngine::OsResources resources)
    {
        auto* const memory_resource = score::cpp::pmr::get_default_resource();
        native_dispatch_ = std::move(resources.dispatch);
        auto dispatch = score::cpp::pmr::make_unique<NiceMock<score::os::MockDispatch>>(memory_resource);
        dispatch_ = dispatch.get();

        ON_CALL(*dispatch_, dispatch_create_channel)
            .WillByDefault(Invoke(native_dispatch_.get(), &score::os::Dispatch::dispatch_create_channel));
        ON_CALL(*dispatch_, message_connect)
            .WillByDefault(Invoke(native_dispatch_.get(), &score::os::Dispatch::message_connect));
        ON_CALL(*dispatch_, pulse_attach)
            .WillByDefault(Invoke(native_dispatch_.get(), &score::os::Dispatch::pulse_attach));
        ON_CALL(*dispatch_, resmgr_attach)
            .WillByDefault(Invoke(native_dispatch_.get(), &score::os::Dispatch::resmgr_attach));
        ON_CALL(*dispatch_, dispatch_context_alloc)
            .WillByDefault(Invoke(native_dispatch_.get(), &score::os::Dispatch::dispatch_context_alloc));
        ON_CALL(*dispatch_, dispatch_block)
            .WillByDefault(Invoke(native_dispatch_.get(), &score::os::Dispatch::dispatch_block));
        ON_CALL(*dispatch_, dispatch_handler)
            .WillByDefault(Invoke(native_dispatch_.get(), &score::os::Dispatch::dispatch_handler));
        ON_CALL(*dispatch_, resmgr_msgget)
            .WillByDefault(Invoke(native_dispatch_.get(), &score::os::Dispatch::resmgr_msgget));
        ON_CALL(*dispatch_, dispatch_context_free)
            .WillByDefault(Invoke(native_dispatch_.get(), &score::os::Dispatch::dispatch_context_free));
        ON_CALL(*dispatch_, dispatch_destroy)
            .WillByDefault(Invoke(native_dispatch_.get(), &score::os::Dispatch::dispatch_destroy));
        EXPECT_CALL(*dispatch_, resmgr_detach)
            .Times(AnyNumber())
            .WillRepeatedly(Invoke(native_dispatch_.get(), &score::os::Dispatch::resmgr_detach));
        resources.dispatch = std::move(dispatch);

        EngineConfig config{};
        config.server_thread_count = server_thread_count;
        engine_ =
            score::cpp::pmr::make_shared<QnxDispatchEngine>(memory_resource, std::move(config), std::move(resources));
    }

    void TearDown() override
    {
        engine_.reset();
    }

    std::string MakeIdentifier()
    {
        static std::atomic<std::uint32_t> counter{0U};
        return "test_shutdown_" + std::to_string(::getpid()) + "_" + std::to_string(++counter);
    }

    score::cpp::pmr::unique_ptr<score::os::Dispatch> native_dispatch_;
    score::os::MockDispatch* dispatch_{nullptr};
    std::shared_ptr<QnxDispatchEngine> engine_;
};

class QnxDispatchServerShutdownTest : public QnxDispatchNativeTestFixture,
                                      public WithParamInterface<std::tuple<std::uint32_t, bool>>
{
  protected:
    void SetUp() override
    {
        WithNativeEngine(std::get<0>(GetParam()));
    }

    void ObserveDetach()
    {
        EXPECT_CALL(*dispatch_, resmgr_detach(_, _, static_cast<std::uint32_t>(_RESMGR_DETACH_CLOSE)))
            .WillOnce([this](dispatch_t* const dpp, const std::int32_t id, const std::uint32_t flags) {
                detach_entered_.set_value();
                const auto result = native_dispatch_->resmgr_detach(dpp, id, flags);
                EXPECT_TRUE(result.has_value());
                return result;
            })
            .RetiresOnSaturation();
    }

    void ExpectStopBlocked(std::future<void>& stopped)
    {
        EXPECT_EQ(detach_entered_.get_future().wait_for(kTimeout), std::future_status::ready);
        EXPECT_EQ(stopped.wait_for(kObservationWindow), std::future_status::timeout);
    }

    void StopOrDestroy(score::cpp::pmr::unique_ptr<IServer>& server)
    {
        if (std::get<1>(GetParam()))
        {
            server.reset();
        }
        else
        {
            server->StopListening();
        }
    }

    std::promise<void> callbacks_entered_;
    std::promise<void> release_callbacks_;
    std::shared_future<void> callback_release_{release_callbacks_.get_future()};
    std::atomic<std::uint32_t> callbacks_started_{0U};
    std::atomic<std::uint32_t> callbacks_finished_{0U};
    std::atomic<std::uint32_t> disconnects_finished_{0U};
    std::array<std::atomic<bool>, 2U> input_finished_{};
    std::array<std::atomic<std::uint32_t>, 2U> disconnect_counts_{};
    std::promise<void> detach_entered_;
};

TEST_P(QnxDispatchServerShutdownTest, StopWaitsForInFlightConnect)
{
    // Given a native open callout retained before its OCB is attached.
    QnxDispatchServerFactory factory{engine_};
    const auto identifier = MakeIdentifier();
    const ServiceProtocolConfig protocol_config{identifier, 1U, 1U, 1U};
    auto server = factory.Create(protocol_config, IServerFactory::ServerConfig{});
    ASSERT_TRUE(server);
    ASSERT_TRUE(server
                    ->StartListening(
                        [this](IServerConnection&) -> std::uintptr_t {
                            callbacks_entered_.set_value();
                            EXPECT_EQ(callback_release_.wait_for(kTimeout), std::future_status::ready);
                            ++callbacks_finished_;
                            return 0U;
                        },
                        [](IServerConnection&) {})
                    .has_value());

    const detail::QnxResourcePath path{identifier};
    auto open_result = std::async(std::launch::async, [&path]() {
        const auto fd = ::open(path.c_str(), O_RDWR | O_CLOEXEC);
        return std::make_pair(fd, errno);
    });
    EXPECT_EQ(callbacks_entered_.get_future().wait_for(kTimeout), std::future_status::ready);

    // When stopping enters the real detach call while the open callout is blocked.
    ObserveDetach();
    auto stopped = std::async(std::launch::async, [&server, this]() {
        StopOrDestroy(server);
        EXPECT_EQ(callbacks_finished_.load(), 1U);
    });
    ExpectStopBlocked(stopped);
    release_callbacks_.set_value();

    // Then detach and stop finish only after the callout, without joining the engine.
    EXPECT_EQ(stopped.wait_for(kTimeout), std::future_status::ready);
    stopped.get();
    const auto [fd, error] = open_result.get();
    EXPECT_TRUE(fd != -1 || error == ENOENT);
    if (fd != -1)
    {
        EXPECT_EQ(::close(fd), 0);
    }
    if (server)
    {
        server->StopListening();
    }
}

TEST_P(QnxDispatchServerShutdownTest, StopWaitsForUnlockedInputAcrossWorkers)
{
    // Given one or two active native write callouts.
    const std::uint32_t callback_count = std::get<0>(GetParam()) == 1U ? 1U : 2U;
    QnxDispatchServerFactory factory{engine_};
    const auto identifier = MakeIdentifier();
    const ServiceProtocolConfig protocol_config{identifier, 1U, 1U, 1U};
    auto server = factory.Create(protocol_config, IServerFactory::ServerConfig{});
    ASSERT_TRUE(server);
    std::atomic<std::uintptr_t> connection_index{0U};
    ASSERT_TRUE(server
                    ->StartListening(
                        [&connection_index](IServerConnection&) -> std::uintptr_t {
                            return connection_index++;
                        },
                        [this](IServerConnection& connection) {
                            const auto index = std::get<std::uintptr_t>(connection.GetUserData());
                            EXPECT_TRUE(input_finished_[index].load());
                            EXPECT_EQ(++disconnect_counts_[index], 1U);
                            ++disconnects_finished_;
                        },
                        [this, callback_count](IServerConnection& connection,
                                               score::cpp::span<const std::uint8_t>) -> score::cpp::blank {
                            const auto index = std::get<std::uintptr_t>(connection.GetUserData());
                            if (++callbacks_started_ == callback_count)
                            {
                                callbacks_entered_.set_value();
                            }
                            EXPECT_EQ(callback_release_.wait_for(kTimeout), std::future_status::ready);
                            input_finished_[index] = true;
                            ++callbacks_finished_;
                            return {};
                        })
                    .has_value());

    const auto other_identifier = MakeIdentifier();
    const ServiceProtocolConfig other_config{other_identifier, 1U, 1U, 1U};
    auto other_server = factory.Create(other_config, IServerFactory::ServerConfig{});
    ASSERT_TRUE(other_server);
    ASSERT_TRUE(other_server
                    ->StartListening(
                        [](IServerConnection&) -> std::uintptr_t {
                            return 0U;
                        },
                        [](IServerConnection&) {},
                        [](IServerConnection&, score::cpp::span<const std::uint8_t>) -> score::cpp::blank {
                            return {};
                        })
                    .has_value());
    const detail::QnxResourcePath other_path{other_identifier};
    const auto other_fd = ::open(other_path.c_str(), O_RDWR | O_CLOEXEC);
    ASSERT_NE(other_fd, -1);

    const detail::QnxResourcePath path{identifier};
    std::vector<std::int32_t> fds;
    for (std::uint32_t i = 0U; i < callback_count; ++i)
    {
        const auto fd = ::open(path.c_str(), O_RDWR | O_CLOEXEC);
        ASSERT_NE(fd, -1);
        fds.push_back(fd);
    }
    const std::array<std::uint8_t, 2U> message{score::cpp::to_underlying(detail::ClientToServer::SEND), 1U};
    std::vector<std::future<ssize_t>> writes;
    for (const auto fd : fds)
    {
        writes.push_back(std::async(std::launch::async, [fd, &message]() {
            return ::write(fd, message.data(), message.size());
        }));
    }
    EXPECT_EQ(callbacks_entered_.get_future().wait_for(kTimeout), std::future_status::ready);

    // When detaching this listener, other listeners must retain dispatch progress.
    ObserveDetach();
    auto stopped = std::async(std::launch::async, [&server, this, callback_count]() {
        StopOrDestroy(server);
        EXPECT_EQ(callbacks_finished_.load(), callback_count);
        EXPECT_EQ(disconnects_finished_.load(), callback_count);
    });
    ExpectStopBlocked(stopped);
    if (std::get<0>(GetParam()) > 1U)
    {
        auto other_write = std::async(std::launch::async, [other_fd, &message]() {
            return ::write(other_fd, message.data(), message.size());
        });
        EXPECT_EQ(other_write.wait_for(kTimeout), std::future_status::ready);
        EXPECT_EQ(other_write.get(), static_cast<ssize_t>(message.size()));
    }
    release_callbacks_.set_value();

    // Then native closure cannot destroy either connection before its input finishes.
    EXPECT_EQ(stopped.wait_for(kTimeout), std::future_status::ready);
    stopped.get();
    for (auto& write : writes)
    {
        EXPECT_EQ(write.get(), static_cast<ssize_t>(message.size()));
    }
    for (const auto fd : fds)
    {
        EXPECT_EQ(::write(fd, message.data(), message.size()), -1);
        EXPECT_EQ(errno, EBADF);
        EXPECT_EQ(::close(fd), -1);
        EXPECT_EQ(errno, EBADF);
    }
    EXPECT_EQ(::close(other_fd), 0);
}

INSTANTIATE_TEST_SUITE_P(ServerWorkers, QnxDispatchServerShutdownTest, Combine(Values(1U, 3U), Bool()));

enum class NativeIoOperation
{
    Read,
    Write,
    Message
};

enum class NativeIoGate
{
    Entry,
    Tail,
    Callback
};

class QnxDispatchCalloutTestFixture : public QnxDispatchNativeTestFixture
{
  protected:
    void WithObservedEngine(const std::uint32_t server_thread_count)
    {
        WithObservedEngine(server_thread_count,
                           QnxDispatchEngine::GetDefaultOsResources(score::cpp::pmr::get_default_resource()));
    }

    void WithObservedEngine(const std::uint32_t server_thread_count, QnxDispatchEngine::OsResources resources)
    {
        WithNativeEngine(server_thread_count, std::move(resources));
        ON_CALL(*dispatch_, resmgr_attach)
            .WillByDefault([this](dispatch_t* const dpp,
                                  resmgr_attr_t* const attr,
                                  const char* const path,
                                  const enum _file_type file_type,
                                  const std::uint32_t flags,
                                  const resmgr_connect_funcs_t* const connect_funcs,
                                  const resmgr_io_funcs_t* const io_funcs,
                                  RESMGR_HANDLE_T* const handle) {
                if (io_funcs == nullptr)
                {
                    return native_dispatch_->resmgr_attach(
                        dpp, attr, path, file_type, flags, connect_funcs, io_funcs, handle);
                }
                if (!tables_initialized_)
                {
                    original_io_funcs_ = *io_funcs;
                    observed_io_funcs_ = *io_funcs;
                    observed_io_funcs_.lock_ocb = &LockOcb;
                    observed_io_funcs_.unlock_ocb = &UnlockOcb;
                    observed_io_funcs_.close_ocb = &CloseOcb;
                    tables_initialized_ = true;
                    current_.store(this);
                }
                return native_dispatch_->resmgr_attach(
                    dpp, attr, path, file_type, flags, connect_funcs, &observed_io_funcs_, handle);
            });
    }

    void TearDown() override
    {
        QnxDispatchNativeTestFixture::TearDown();
        current_.store(nullptr);
    }

    void PauseIo()
    {
        entered_.set_value();
        EXPECT_EQ(release_future_.wait_for(kTimeout), std::future_status::ready);
    }

    void ObserveDetach()
    {
        EXPECT_CALL(*dispatch_, resmgr_detach)
            .WillOnce([this](dispatch_t* const dpp, const std::int32_t id, const std::uint32_t flags) {
                detach_entered_.set_value();
                const auto result = native_dispatch_->resmgr_detach(dpp, id, flags);
                EXPECT_TRUE(result.has_value());
                detach_completed_.set_value();
                return result;
            })
            .RetiresOnSaturation();
    }

    void ExpectFocusedCloseCount(const std::uint32_t expected)
    {
        std::lock_guard lock(observation_mutex_);
        ASSERT_NE(focused_ocb_, nullptr);
        EXPECT_EQ(observations_.at(focused_ocb_).close_entries, expected);
    }

    static bool Matches(const std::uint16_t type, const NativeIoOperation operation)
    {
        switch (operation)
        {
            case NativeIoOperation::Read:
                return type == _IO_READ || type == _IO_READ64;
            case NativeIoOperation::Write:
                return type == _IO_WRITE || type == _IO_WRITE64;
            case NativeIoOperation::Message:
                return type == _IO_MSG;
        }
        std::terminate();
    }

    static std::int32_t LockOcb(resmgr_context_t* const ctp, void* const reserved, RESMGR_OCB_T* const ocb) noexcept
    {
        auto& self = *current_.load();
        bool pause{false};
        {
            std::lock_guard lock(self.observation_mutex_);
            auto& observation = self.observations_[ocb];
            EXPECT_EQ(observation.close_entries, 0U);
            ++observation.active_groups;
            observation.max_active_groups = std::max(observation.max_active_groups, observation.active_groups);
            if (self.focused_context_ == nullptr && Matches(ctp->msg->type, self.operation_))
            {
                self.focused_context_ = ctp;
                self.focused_ocb_ = ocb;
                pause = self.gate_ == NativeIoGate::Entry;
            }
        }
        if (pause)
        {
            self.PauseIo();
        }
        const auto result = self.original_io_funcs_.lock_ocb(ctp, reserved, ocb);
        if (result != EOK)
        {
            std::lock_guard lock(self.observation_mutex_);
            --self.observations_.at(ocb).active_groups;
        }
        return result;
    }

    static std::int32_t UnlockOcb(resmgr_context_t* const ctp, void* const reserved, RESMGR_OCB_T* const ocb) noexcept
    {
        auto& self = *current_.load();
        const auto result = self.original_io_funcs_.unlock_ocb(ctp, reserved, ocb);
        bool pause{false};
        {
            std::lock_guard lock(self.observation_mutex_);
            pause = ctp == self.focused_context_ && self.gate_ == NativeIoGate::Tail;
        }
        if (pause)
        {
            self.PauseIo();
        }
        {
            std::lock_guard lock(self.observation_mutex_);
            auto& observation = self.observations_.at(ocb);
            EXPECT_GT(observation.active_groups, 0U);
            --observation.active_groups;
        }
        return result;
    }

    static std::int32_t CloseOcb(resmgr_context_t* const ctp, void* const reserved, RESMGR_OCB_T* const ocb) noexcept
    {
        auto& self = *current_.load();
        {
            std::lock_guard lock(self.observation_mutex_);
            auto& observation = self.observations_[ocb];
            EXPECT_EQ(observation.active_groups, 0U);
            EXPECT_EQ(observation.close_entries++, 0U);
            observation.close_thread = std::this_thread::get_id();
        }
        return self.original_io_funcs_.close_ocb(ctp, reserved, ocb);
    }

    struct SelectRegistration
    {
        _io_msg hdr{};
        sigevent select_event{};
        sigevent ping_event{};
    };

    static ssize_t RegisterEvents(const std::int32_t fd)
    {
        SelectRegistration registration{};
        registration.hdr.type = _IO_MSG;
        registration.hdr.combine_len = sizeof(registration.hdr);
        registration.hdr.mgrid = _IOMGR_PRIVATE_BASE;
        return ::MsgSend(fd, &registration, sizeof(registration), nullptr, 0);
    }

    static std::pair<ssize_t, std::int32_t> Request(const std::int32_t fd, const NativeIoOperation operation)
    {
        ssize_t result{-1};
        if (operation == NativeIoOperation::Read)
        {
            std::array<std::uint8_t, 2U> reply{};
            result = ::read(fd, reply.data(), reply.size());
            if (result == static_cast<ssize_t>(reply.size()))
            {
                EXPECT_EQ(reply[0], score::cpp::to_underlying(detail::ServerToClient::NOTIFY));
                EXPECT_EQ(reply[1], 1U);
            }
        }
        else if (operation == NativeIoOperation::Write)
        {
            const std::array<std::uint8_t, 2U> message{score::cpp::to_underlying(detail::ClientToServer::SEND), 1U};
            result = ::write(fd, message.data(), message.size());
        }
        else
        {
            result = RegisterEvents(fd);
        }
        return {result, errno};
    }

    struct Observation
    {
        std::uint32_t active_groups{0U};
        std::uint32_t max_active_groups{0U};
        std::uint32_t close_entries{0U};
        std::thread::id close_thread{};
    };

    // Published before native attachment; cleared only after all engine workers join.
    inline static std::atomic<QnxDispatchCalloutTestFixture*> current_{nullptr};
    resmgr_io_funcs_t original_io_funcs_{};
    resmgr_io_funcs_t observed_io_funcs_{};
    bool tables_initialized_{false};
    std::mutex observation_mutex_;
    std::unordered_map<RESMGR_OCB_T*, Observation> observations_;
    resmgr_context_t* focused_context_{nullptr};
    RESMGR_OCB_T* focused_ocb_{nullptr};
    NativeIoOperation operation_{NativeIoOperation::Write};
    NativeIoGate gate_{NativeIoGate::Callback};
    std::promise<void> entered_;
    std::promise<void> release_;
    std::shared_future<void> release_future_{release_.get_future()};
    std::promise<void> detach_entered_;
    std::promise<void> detach_completed_;
};

class QnxDispatchCalloutLifetimeTest : public QnxDispatchCalloutTestFixture,
                                       public WithParamInterface<std::tuple<NativeIoOperation, NativeIoGate>>
{
  protected:
    void SetUp() override
    {
        std::tie(operation_, gate_) = GetParam();
        WithObservedEngine(3U);
    }
};

TEST_P(QnxDispatchCalloutLifetimeTest, NativeCloseWaitsForIoEntryAndTail)
{
    // Given a real I/O group paused before attribute locking or after attribute unlocking.
    QnxDispatchServerFactory factory{engine_};
    const auto identifier = MakeIdentifier();
    const ServiceProtocolConfig protocol_config{identifier, 1U, 1U, 1U};
    auto server = factory.Create(protocol_config, IServerFactory::ServerConfig{0U, 0U, 1U});
    ASSERT_TRUE(server);
    std::atomic<std::uint32_t> disconnects{0U};
    ASSERT_TRUE(server
                    ->StartListening(
                        [this](IServerConnection& connection) -> std::uintptr_t {
                            if (operation_ == NativeIoOperation::Read)
                            {
                                const std::array<std::uint8_t, 1U> message{1U};
                                EXPECT_TRUE(connection.Notify(message).has_value());
                            }
                            return 0U;
                        },
                        [&disconnects](IServerConnection&) {
                            ++disconnects;
                        },
                        [](IServerConnection&, score::cpp::span<const std::uint8_t>) -> score::cpp::blank {
                            return {};
                        })
                    .has_value());
    const detail::QnxResourcePath path{identifier};
    const auto fd = ::open(path.c_str(), O_RDWR | O_CLOEXEC);
    ASSERT_NE(fd, -1);
    auto request = std::async(std::launch::async, [fd, this]() {
        return Request(fd, operation_);
    });
    EXPECT_EQ(entered_.get_future().wait_for(kTimeout), std::future_status::ready);

    // When native detach invalidates the binding, the same OCB cannot begin closing.
    ObserveDetach();
    auto stopped = std::async(std::launch::async, [&server]() {
        server->StopListening();
    });
    EXPECT_EQ(detach_entered_.get_future().wait_for(kTimeout), std::future_status::ready);
    EXPECT_EQ(detach_completed_.get_future().wait_for(kTimeout), std::future_status::ready);
    ExpectFocusedCloseCount(0U);
    EXPECT_EQ(disconnects.load(), 0U);
    EXPECT_EQ(stopped.wait_for(kObservationWindow), std::future_status::timeout);
    release_.set_value();

    // Then closure begins only after the complete native I/O group retires.
    EXPECT_EQ(stopped.wait_for(kTimeout), std::future_status::ready);
    stopped.get();
    const auto [result, error] = request.get();
    EXPECT_EQ(result, operation_ == NativeIoOperation::Message ? 0 : 2) << "native error: " << error;
    EXPECT_EQ(disconnects.load(), 1U);
    ExpectFocusedCloseCount(1U);
    EXPECT_EQ(::close(fd), -1);
    EXPECT_EQ(errno, EBADF);
}

INSTANTIATE_TEST_SUITE_P(IoEntryAndTail,
                         QnxDispatchCalloutLifetimeTest,
                         Combine(Values(NativeIoOperation::Read, NativeIoOperation::Write, NativeIoOperation::Message),
                                 Values(NativeIoGate::Entry, NativeIoGate::Tail)));

class QnxDispatchCrossConnectionCloseTest : public QnxDispatchCalloutTestFixture,
                                            public WithParamInterface<std::uint32_t>
{
  protected:
    void SetUp() override
    {
        WithObservedEngine(GetParam());
    }
};

TEST_P(QnxDispatchCrossConnectionCloseTest, DisconnectOverlapHonorsWorkerCount)
{
    // Given one active write and an idle connection to the same listener.
    QnxDispatchServerFactory factory{engine_};
    const auto identifier = MakeIdentifier();
    const ServiceProtocolConfig protocol_config{identifier, 1U, 1U, 1U};
    auto server = factory.Create(protocol_config, IServerFactory::ServerConfig{});
    ASSERT_TRUE(server);
    std::atomic<std::uintptr_t> next_connection{0U};
    std::atomic<bool> input_finished{false};
    std::promise<void> idle_disconnected;
    ASSERT_TRUE(
        server
            ->StartListening(
                [&next_connection](IServerConnection&) -> std::uintptr_t {
                    return next_connection++;
                },
                [&idle_disconnected, &input_finished, this](IServerConnection& connection) {
                    const auto index = std::get<std::uintptr_t>(connection.GetUserData());
                    if (index == 1U)
                    {
                        if (GetParam() == 1U)
                        {
                            EXPECT_TRUE(input_finished.load());
                        }
                        idle_disconnected.set_value();
                    }
                },
                [&input_finished, this](IServerConnection&, score::cpp::span<const std::uint8_t>) -> score::cpp::blank {
                    PauseIo();
                    input_finished = true;
                    return {};
                })
            .has_value());
    const detail::QnxResourcePath path{identifier};
    const auto active_fd = ::open(path.c_str(), O_RDWR | O_CLOEXEC);
    ASSERT_NE(active_fd, -1);
    const auto idle_fd = ::open(path.c_str(), O_RDWR | O_CLOEXEC);
    ASSERT_NE(idle_fd, -1);
    auto request = std::async(std::launch::async, [active_fd]() {
        return Request(active_fd, NativeIoOperation::Write);
    });
    EXPECT_EQ(entered_.get_future().wait_for(kTimeout), std::future_status::ready);

    // When detaching, other connections may close concurrently only in multiworker mode.
    ObserveDetach();
    std::thread::id stop_thread;
    auto stopped = std::async(std::launch::async, [&server, &stop_thread]() {
        stop_thread = std::this_thread::get_id();
        server->StopListening();
    });
    EXPECT_EQ(detach_entered_.get_future().wait_for(kTimeout), std::future_status::ready);
    auto idle_closed = idle_disconnected.get_future();
    if (GetParam() == 1U)
    {
        EXPECT_EQ(idle_closed.wait_for(kObservationWindow), std::future_status::timeout);
    }
    else
    {
        EXPECT_EQ(idle_closed.wait_for(kTimeout), std::future_status::ready);
        EXPECT_FALSE(input_finished.load());
    }
    ExpectFocusedCloseCount(0U);
    release_.set_value();
    stopped.get();
    EXPECT_EQ(idle_closed.wait_for(kTimeout), std::future_status::ready);
    EXPECT_EQ(request.get().first, 2);
    ExpectFocusedCloseCount(1U);
    EXPECT_EQ(::close(active_fd), -1);
    EXPECT_EQ(errno, EBADF);
    EXPECT_EQ(::close(idle_fd), -1);
    EXPECT_EQ(errno, EBADF);
    {
        std::lock_guard lock(observation_mutex_);
        for (const auto& [ocb, observation] : observations_)
        {
            if (ocb != focused_ocb_)
            {
                EXPECT_EQ(observation.close_thread, stop_thread);
            }
        }
    }
}

INSTANTIATE_TEST_SUITE_P(ServerWorkers, QnxDispatchCrossConnectionCloseTest, Values(1U, 3U));

TEST_F(QnxDispatchCalloutTestFixture, LastClientCloseWaitsForReadTail)
{
    // Given a completed client read whose native I/O group has not yet retired.
    operation_ = NativeIoOperation::Read;
    gate_ = NativeIoGate::Tail;
    WithObservedEngine(3U);
    QnxDispatchServerFactory factory{engine_};
    const auto identifier = MakeIdentifier();
    const ServiceProtocolConfig protocol_config{identifier, 1U, 1U, 1U};
    auto server = factory.Create(protocol_config, IServerFactory::ServerConfig{0U, 0U, 1U});
    ASSERT_TRUE(server);
    std::atomic<std::uint32_t> disconnects{0U};
    ASSERT_TRUE(server
                    ->StartListening(
                        [](IServerConnection& connection) -> std::uintptr_t {
                            const std::array<std::uint8_t, 1U> message{1U};
                            EXPECT_TRUE(connection.Notify(message).has_value());
                            return 0U;
                        },
                        [&disconnects](IServerConnection&) {
                            ++disconnects;
                        })
                    .has_value());
    const detail::QnxResourcePath path{identifier};
    const auto fd = ::open(path.c_str(), O_RDWR | O_CLOEXEC);
    ASSERT_NE(fd, -1);
    auto request = std::async(std::launch::async, [fd]() {
        return Request(fd, NativeIoOperation::Read);
    });
    EXPECT_EQ(entered_.get_future().wait_for(kTimeout), std::future_status::ready);
    EXPECT_EQ(request.wait_for(kTimeout), std::future_status::ready);
    EXPECT_EQ(request.get().first, 2);

    // When the client closes its last descriptor, the live I/O group still protects its OCB.
    auto closed = std::async(std::launch::async, [fd]() {
        return ::close(fd);
    });
    EXPECT_EQ(closed.wait_for(kTimeout), std::future_status::ready);
    EXPECT_EQ(closed.get(), 0);
    ExpectFocusedCloseCount(0U);
    EXPECT_EQ(disconnects.load(), 0U);
    ObserveDetach();
    auto stopped = std::async(std::launch::async, [&server]() {
        server->StopListening();
    });
    EXPECT_EQ(detach_completed_.get_future().wait_for(kTimeout), std::future_status::ready);
    EXPECT_EQ(stopped.wait_for(kObservationWindow), std::future_status::timeout);
    release_.set_value();

    // Then stopping waits for the deferred close even though the client descriptor is gone.
    stopped.get();
    EXPECT_EQ(disconnects.load(), 1U);
    ExpectFocusedCloseCount(1U);
}

TEST_F(QnxDispatchCalloutTestFixture, MessageRegistrationCanOverlapWriteOnSameOcb)
{
    // Given a multiworker input callback running with its native attribute lock released.
    WithObservedEngine(3U);
    QnxDispatchServerFactory factory{engine_};
    const auto identifier = MakeIdentifier();
    const ServiceProtocolConfig protocol_config{identifier, 1U, 1U, 1U};
    auto server = factory.Create(protocol_config, IServerFactory::ServerConfig{});
    ASSERT_TRUE(server);
    ASSERT_TRUE(server
                    ->StartListening(
                        [](IServerConnection&) -> std::uintptr_t {
                            return 0U;
                        },
                        [](IServerConnection&) {},
                        [this](IServerConnection&, score::cpp::span<const std::uint8_t>) -> score::cpp::blank {
                            PauseIo();
                            return {};
                        })
                    .has_value());
    const detail::QnxResourcePath path{identifier};
    const auto fd = ::open(path.c_str(), O_RDWR | O_CLOEXEC);
    ASSERT_NE(fd, -1);
    auto request = std::async(std::launch::async, [fd]() {
        return Request(fd, NativeIoOperation::Write);
    });
    EXPECT_EQ(entered_.get_future().wait_for(kTimeout), std::future_status::ready);

    // When another thread registers events, native lifetime does not serialize the I/O groups.
    auto registered = std::async(std::launch::async, [fd]() {
        return RegisterEvents(fd);
    });
    EXPECT_EQ(registered.wait_for(kTimeout), std::future_status::ready);
    EXPECT_EQ(registered.get(), 0);
    {
        std::lock_guard lock(observation_mutex_);
        const auto& observation = observations_.at(focused_ocb_);
        EXPECT_GE(observation.max_active_groups, 2U);
        EXPECT_EQ(observation.close_entries, 0U);
    }
    release_.set_value();

    // Then close is still deferred until all uses of the shared OCB have retired.
    EXPECT_EQ(request.get().first, 2);
    EXPECT_EQ(::close(fd), 0);
    ExpectFocusedCloseCount(1U);
}

class QnxDispatchEventPublicationTest : public QnxDispatchCalloutTestFixture
{
  protected:
    void SetUp() override
    {
        auto* const memory_resource = score::cpp::pmr::get_default_resource();
        auto resources = QnxDispatchEngine::GetDefaultOsResources(memory_resource);
        native_channel_ = std::move(resources.channel);
        auto channel = score::cpp::pmr::make_unique<NiceMock<score::os::MockChannel>>(memory_resource);
        channel_ = channel.get();
        ON_CALL(*channel_, MsgSendPulse)
            .WillByDefault(Invoke(native_channel_.get(), &score::os::Channel::MsgSendPulse));
        ON_CALL(*channel_, ConnectDetach)
            .WillByDefault(Invoke(native_channel_.get(), &score::os::Channel::ConnectDetach));
        ON_CALL(*channel_, ConnectClientInfo)
            .WillByDefault(Invoke(native_channel_.get(), &score::os::Channel::ConnectClientInfo));
        ON_CALL(*channel_, ConnectServerInfo)
            .WillByDefault(Invoke(native_channel_.get(), &score::os::Channel::ConnectServerInfo));
        ON_CALL(*channel_, MsgRegisterEvent)
            .WillByDefault(Invoke(native_channel_.get(), &score::os::Channel::MsgRegisterEvent));
        ON_CALL(*channel_, MsgUnregisterEvent)
            .WillByDefault(Invoke(native_channel_.get(), &score::os::Channel::MsgUnregisterEvent));
        ON_CALL(*channel_, MsgSend).WillByDefault(Invoke(native_channel_.get(), &score::os::Channel::MsgSend));
        ON_CALL(*channel_, MsgReplyv).WillByDefault(Invoke(native_channel_.get(), &score::os::Channel::MsgReplyv));
        EXPECT_CALL(*channel_, MsgDeliverEvent)
            .Times(AnyNumber())
            .WillRepeatedly(Invoke(native_channel_.get(), &score::os::Channel::MsgDeliverEvent));
        resources.channel = std::move(channel);
        WithObservedEngine(3U, std::move(resources));
    }

    void RegisterEndpoint(const std::size_t index, const std::int32_t fd)
    {
        auto& endpoint = endpoints_[index];
        endpoint.fd = fd;
        endpoint.max_receive_size = 1U;
        endpoint.input = []() {};
        endpoint.ping = []() {};
        endpoint.disconnect = []() {};
        engine_->EnqueueCommand(
            registration_entries_[index],
            ISharedResourceEngine::TimePoint{},
            [this, index](auto) {
                engine_->RegisterPosixEndpoint(endpoints_[index]);
                registered_[index] = true;
                registration_done_[index].set_value();
            },
            this);
    }

    void CleanUpEndpoints()
    {
        if (engine_ && !cleanup_scheduled_)
        {
            cleanup_scheduled_ = true;
            engine_->EnqueueCommand(
                cleanup_entry_,
                ISharedResourceEngine::TimePoint{},
                [this](auto) {
                    for (std::size_t i = 0U; i < endpoints_.size(); ++i)
                    {
                        if (registered_[i])
                        {
                            engine_->UnregisterPosixEndpoint(endpoints_[i]);
                            registered_[i] = false;
                        }
                    }
                    cleanup_done_.set_value();
                },
                this);
            EXPECT_EQ(cleanup_done_.get_future().wait_for(kTimeout), std::future_status::ready);
        }
    }

    void TearDown() override
    {
        CleanUpEndpoints();
        QnxDispatchCalloutTestFixture::TearDown();
    }

    score::cpp::pmr::unique_ptr<score::os::Channel> native_channel_;
    score::os::MockChannel* channel_{nullptr};
    std::array<ISharedResourceEngine::PosixEndpointEntry, 2U> endpoints_;
    std::array<ISharedResourceEngine::CommandQueueEntry, 2U> registration_entries_;
    std::array<std::promise<void>, 2U> registration_done_;
    std::array<bool, 2U> registered_{};
    ISharedResourceEngine::CommandQueueEntry cleanup_entry_;
    std::promise<void> cleanup_done_;
    bool cleanup_scheduled_{false};
    std::promise<void> delivery_entered_;
    std::promise<void> release_delivery_;
    std::shared_future<void> delivery_release_{release_delivery_.get_future()};
    std::promise<void> registration_read_;
};

TEST_F(QnxDispatchEventPublicationTest, RegistrationCannotMutateAnEventDuringDelivery)
{
    // Given a real registered ping event being delivered by an active write callback.
    QnxDispatchServerFactory factory{engine_};
    const auto identifier = MakeIdentifier();
    const ServiceProtocolConfig protocol_config{identifier, 1U, 1U, 1U};
    auto server = factory.Create(protocol_config, IServerFactory::ServerConfig{});
    ASSERT_TRUE(server);
    ASSERT_TRUE(server
                    ->StartListening(
                        [](IServerConnection&) -> std::uintptr_t {
                            return 0U;
                        },
                        [](IServerConnection&) {},
                        [](IServerConnection& connection, score::cpp::span<const std::uint8_t>) {
                            return connection.Notify({});
                        })
                    .has_value());
    const detail::QnxResourcePath path{identifier};
    const auto fd = ::open(path.c_str(), O_RDWR | O_CLOEXEC);
    ASSERT_NE(fd, -1);
    RegisterEndpoint(0U, fd);
    EXPECT_EQ(registration_done_[0U].get_future().wait_for(kTimeout), std::future_status::ready);

    EXPECT_CALL(*channel_, MsgDeliverEvent)
        .WillOnce([this](const rcvid_t rcvid, const sigevent* const event) {
            std::array<std::uint8_t, sizeof(sigevent)> before{};
            std::memcpy(before.data(), event, before.size());
            delivery_entered_.set_value();
            EXPECT_EQ(delivery_release_.wait_for(kTimeout), std::future_status::ready);
            std::array<std::uint8_t, sizeof(sigevent)> after{};
            std::memcpy(after.data(), event, after.size());
            EXPECT_EQ(before, after);
            const auto result = native_channel_->MsgDeliverEvent(rcvid, event);
            EXPECT_TRUE(result.has_value());
            return result;
        })
        .RetiresOnSaturation();
    auto request = std::async(std::launch::async, [fd]() {
        return Request(fd, NativeIoOperation::Write);
    });
    EXPECT_EQ(delivery_entered_.get_future().wait_for(kTimeout), std::future_status::ready);

    // When another native I/O group reads a replacement registration, the borrowed event stays immutable.
    EXPECT_CALL(*dispatch_, resmgr_msgget)
        .WillOnce(
            [this](resmgr_context_t* const ctp, void* const buffer, const std::size_t size, const std::size_t offset) {
                const auto result = native_dispatch_->resmgr_msgget(ctp, buffer, size, offset);
                EXPECT_TRUE(result.has_value());
                registration_read_.set_value();
                return result;
            })
        .RetiresOnSaturation();
    RegisterEndpoint(1U, fd);
    EXPECT_EQ(registration_read_.get_future().wait_for(kTimeout), std::future_status::ready);
    auto registered = registration_done_[1U].get_future();
    EXPECT_EQ(registered.wait_for(kObservationWindow), std::future_status::timeout);
    release_delivery_.set_value();

    // Then delivery completes with its original event, and registration makes progress without lock inversion.
    EXPECT_EQ(request.get().first, 2);
    EXPECT_EQ(registered.wait_for(kTimeout), std::future_status::ready);
    CleanUpEndpoints();
    server->StopListening();
    EXPECT_EQ(::close(fd), -1);
    EXPECT_EQ(errno, EBADF);
}

}  // namespace
}  // namespace score::message_passing
