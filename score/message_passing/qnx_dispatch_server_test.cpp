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

#include <score/utility.hpp>

#include <fcntl.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <future>
#include <utility>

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

    void WithNativeEngine()
    {
        WithNativeEngine(QnxDispatchEngine::GetDefaultOsResources(score::cpp::pmr::get_default_resource()));
    }

    void WithNativeEngine(QnxDispatchEngine::OsResources resources)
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
        engine_ =
            score::cpp::pmr::make_shared<QnxDispatchEngine>(memory_resource, EngineConfig{}, std::move(resources));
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

class QnxDispatchServerShutdownTest : public QnxDispatchNativeTestFixture, public WithParamInterface<bool>
{
  protected:
    void SetUp() override
    {
        WithNativeEngine();
    }

    void ObserveDetach()
    {
        EXPECT_CALL(*dispatch_, resmgr_detach(_, _, static_cast<std::uint32_t>(_RESMGR_DETACH_CLOSE)))
            .WillOnce([this](dispatch_t* const dpp, const std::int32_t id, const std::uint32_t flags) {
                detach_entered_.set_value();
                const auto result = native_dispatch_->resmgr_detach(dpp, id, flags);
                EXPECT_TRUE(result.has_value());
                detach_finished_.set_value();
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
        if (GetParam())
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
    std::atomic<std::uint32_t> callbacks_finished_{0U};
    std::atomic<std::uint32_t> disconnects_finished_{0U};
    std::atomic<bool> input_finished_{false};
    std::promise<void> detach_entered_;
    std::promise<void> detach_finished_;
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

    // When stopping enters real detachment while the connection callback is blocked.
    ObserveDetach();
    auto stopped = std::async(std::launch::async, [&server, this]() {
        StopOrDestroy(server);
        EXPECT_EQ(callbacks_finished_.load(), 1U);
    });
    ExpectStopBlocked(stopped);
    release_callbacks_.set_value();

    // Then stopping waits for the callback without joining the shared engine.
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

TEST_P(QnxDispatchServerShutdownTest, StopWaitsForInFlightInputAndDisconnect)
{
    // Given an active native write on the unchanged single server worker.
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
                        [this](IServerConnection&) {
                            EXPECT_TRUE(input_finished_.load());
                            EXPECT_EQ(++disconnects_finished_, 1U);
                        },
                        [this](IServerConnection&, score::cpp::span<const std::uint8_t>) -> score::cpp::blank {
                            callbacks_entered_.set_value();
                            EXPECT_EQ(callback_release_.wait_for(kTimeout), std::future_status::ready);
                            input_finished_ = true;
                            ++callbacks_finished_;
                            return {};
                        })
                    .has_value());
    const detail::QnxResourcePath path{identifier};
    const auto fd = ::open(path.c_str(), O_RDWR | O_CLOEXEC);
    ASSERT_NE(fd, -1);
    const std::array<std::uint8_t, 2U> message{score::cpp::to_underlying(detail::ClientToServer::SEND), 1U};
    auto write = std::async(std::launch::async, [fd, &message]() {
        return ::write(fd, message.data(), message.size());
    });
    EXPECT_EQ(callbacks_entered_.get_future().wait_for(kTimeout), std::future_status::ready);

    // When native detach returns, stopping still fences the live connection.
    ObserveDetach();
    auto stopped = std::async(std::launch::async, [&server, this]() {
        StopOrDestroy(server);
        EXPECT_EQ(callbacks_finished_.load(), 1U);
        EXPECT_EQ(disconnects_finished_.load(), 1U);
    });
    ExpectStopBlocked(stopped);
    EXPECT_EQ(detach_finished_.get_future().wait_for(kTimeout), std::future_status::ready);

    const auto other_identifier = MakeIdentifier();
    const ServiceProtocolConfig other_config{other_identifier, 1U, 1U, 1U};
    auto other_server = factory.Create(other_config, IServerFactory::ServerConfig{});
    ASSERT_TRUE(other_server);
    auto other_lifecycle = std::async(std::launch::async, [&other_server]() {
        EXPECT_TRUE(other_server
                        ->StartListening([](IServerConnection&) -> std::uintptr_t {
                            return 0U;
                        })
                        .has_value());
        other_server->StopListening();
    });
    EXPECT_EQ(other_lifecycle.wait_for(kTimeout), std::future_status::ready);
    release_callbacks_.set_value();

    // Then both disconnect and input finish before stop/destruction returns.
    EXPECT_EQ(stopped.wait_for(kTimeout), std::future_status::ready);
    stopped.get();
    other_lifecycle.get();
    EXPECT_EQ(write.get(), static_cast<ssize_t>(message.size()));
    EXPECT_EQ(::write(fd, message.data(), message.size()), -1);
    EXPECT_EQ(errno, EBADF);
    EXPECT_EQ(::close(fd), -1);
    EXPECT_EQ(errno, EBADF);
}

INSTANTIATE_TEST_SUITE_P(StopOrDestruction, QnxDispatchServerShutdownTest, Bool());

class QnxDispatchEventPublicationTest : public QnxDispatchNativeTestFixture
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
        WithNativeEngine(std::move(resources));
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
        QnxDispatchNativeTestFixture::TearDown();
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

TEST_F(QnxDispatchEventPublicationTest, RegistrationCannotMutateAnEventDuringExternalReply)
{
    // Given a real registered reply event delivered outside the single server worker.
    std::atomic<IServerConnection*> connected{nullptr};
    QnxDispatchServerFactory factory{engine_};
    const auto identifier = MakeIdentifier();
    const ServiceProtocolConfig protocol_config{identifier, 1U, 1U, 1U};
    auto server = factory.Create(protocol_config, IServerFactory::ServerConfig{});
    ASSERT_TRUE(server);
    ASSERT_TRUE(server
                    ->StartListening(
                        [&connected](IServerConnection& connection) -> std::uintptr_t {
                            connected = &connection;
                            return 0U;
                        },
                        [](IServerConnection&) {},
                        {},
                        [](IServerConnection&, score::cpp::span<const std::uint8_t>) -> score::cpp::blank {
                            return {};
                        })
                    .has_value());
    const detail::QnxResourcePath path{identifier};
    const auto fd = ::open(path.c_str(), O_RDWR | O_CLOEXEC);
    ASSERT_NE(fd, -1);
    auto* const connection = connected.load();
    ASSERT_NE(connection, nullptr);
    RegisterEndpoint(0U, fd);
    EXPECT_EQ(registration_done_[0U].get_future().wait_for(kTimeout), std::future_status::ready);
    const std::array<std::uint8_t, 2U> request{score::cpp::to_underlying(detail::ClientToServer::REQUEST), 1U};
    ASSERT_EQ(::write(fd, request.data(), request.size()), static_cast<ssize_t>(request.size()));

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
    auto reply = std::async(std::launch::async, [connection]() {
        const auto result = connection->Reply({});
        EXPECT_TRUE(result.has_value()) << "OS error: "
                                        << (result.has_value() ? 0 : result.error().GetOsDependentErrorCode());
    });
    EXPECT_EQ(delivery_entered_.get_future().wait_for(kTimeout), std::future_status::ready);

    // When the server reads replacement events, the borrowed delivery buffer stays immutable.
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

    // Then delivery and re-registration finish without extending external pointer lifetime.
    reply.get();
    EXPECT_EQ(registered.wait_for(kTimeout), std::future_status::ready);
    CleanUpEndpoints();
    server->StopListening();
    EXPECT_EQ(::close(fd), -1);
    EXPECT_EQ(errno, EBADF);
}

}  // namespace
}  // namespace score::message_passing
