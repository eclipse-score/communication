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
// AI Disclosure: This file was largely AI-generated. The AI-generated
// portions are made available under CC0-1.0 and not subject to the
// project's license. The human contributor has reviewed and verified
// that the content is correct.
// SPDX-License-Identifier: Apache-2.0 AND CC0-1.0
// Assisted-by: Anthropic Claude Opus 5.5 (claude-opus-5-5)

#include "score/message_passing/unix_domain/unix_domain_engine.h"

#include "score/message_passing/unix_domain/unix_domain_client_factory.h"
#include "score/message_passing/unix_domain/unix_domain_socket_address.h"
#include "score/os/mocklib/socketmock.h"

#include <score/utility.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <fcntl.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace score::message_passing
{
namespace
{

using namespace ::testing;

// Only guards against a hang.
constexpr std::chrono::seconds kTimeout{5};

// A server process that is stopped or busy: its socket listens, but it accepts connections only when told to.
class StoppedServer
{
  public:
    explicit StoppedServer(const std::string& identifier) : address_{identifier, true}
    {
        listen_fd_ = ::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0);
        EXPECT_EQ(::bind(listen_fd_, address_.data(), static_cast<socklen_t>(address_.size())), 0);
        EXPECT_EQ(::listen(listen_fd_, 1), 0);
    }

    ~StoppedServer()
    {
        for (const auto fd : fds_)
        {
            score::cpp::ignore = ::close(fd);
        }
        score::cpp::ignore = ::close(listen_fd_);
    }

    StoppedServer(const StoppedServer&) = delete;
    StoppedServer& operator=(const StoppedServer&) = delete;

    // Connects until the listen queue takes no more connections.
    void FillListenQueue()
    {
        for (;;)
        {
            fds_.push_back(::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0));
            if (::connect(fds_.back(), address_.data(), static_cast<socklen_t>(address_.size())) != 0)
            {
                EXPECT_EQ(errno, EAGAIN);
                return;
            }
        }
    }

    void AcceptAll()
    {
        for (;;)
        {
            const auto fd = ::accept(listen_fd_, nullptr, nullptr);
            if (fd < 0)
            {
                EXPECT_EQ(errno, EAGAIN);
                return;
            }
            fds_.push_back(fd);
        }
    }

  private:
    const detail::UnixDomainSocketAddress address_;
    std::int32_t listen_fd_{-1};
    std::vector<std::int32_t> fds_{};
};

class UnixDomainEngineConnectTest : public ::testing::Test
{
  protected:
    // Makes the engine use socket_mock_, whose socket() returns client_fd_.
    void UseSocketMock()
    {
        client_fd_ = ::socket(AF_UNIX, SOCK_STREAM, 0);
        ASSERT_GE(client_fd_, 0);
        auto socket_mock =
            score::cpp::pmr::make_unique<StrictMock<score::os::SocketMock>>(score::cpp::pmr::get_default_resource());
        socket_mock_ = socket_mock.get();
        engine_->GetOsResources().socket = std::move(socket_mock);
        EXPECT_CALL(*socket_mock_, socket(_, _, _)).WillOnce(Return(client_fd_));
    }

    void ExpectClientFdIsClosed()
    {
        EXPECT_EQ(::fcntl(client_fd_, F_GETFD), -1);
        EXPECT_EQ(errno, EBADF);
    }

    const std::string identifier_{"unix_domain_engine_test_" + std::to_string(::getpid())};
    std::shared_ptr<UnixDomainEngine> engine_{
        score::cpp::pmr::make_shared<UnixDomainEngine>(score::cpp::pmr::get_default_resource())};
    StrictMock<score::os::SocketMock>* socket_mock_{nullptr};
    std::int32_t client_fd_{-1};
};

TEST_F(UnixDomainEngineConnectTest, ConnectToServerWithFullListenQueueEndsWithRetryError)
{
    ::testing::Test::RecordProperty("lobster-tracing",
                                    "MessagePassing.TransportMechanismOnLinux MessagePassing.OsIpcFaultHandling");
    ::testing::Test::RecordProperty("given", "a stopped server whose listen queue is full");
    ::testing::Test::RecordProperty("when", "a client connects to it");
    ::testing::Test::RecordProperty(
        "then", "the connect ends after the limit with ``EAGAIN``, so that ClientConnection tries again");

    // Given a stopped server with a full listen queue
    StoppedServer server{identifier_};
    server.FillListenQueue();

    // When connecting to it
    auto connecting = std::async(std::launch::async, [this]() {
        return engine_->TryOpenClientConnection(identifier_);
    });
    if (connecting.wait_for(kTimeout) != std::future_status::ready)
    {
        ADD_FAILURE() << "connect() waits for the server";
        server.AcceptAll();
    }
    const auto result = connecting.get();

    // Then the connect ends with an error that makes ClientConnection try again
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().GetOsDependentErrorCode(), EAGAIN);
}

TEST_F(UnixDomainEngineConnectTest, ServerWithFullListenQueueDoesNotBlockCallbackThreadAndIsConnectedLater)
{
    ::testing::Test::RecordProperty(
        "lobster-tracing", "MessagePassing.TransportMechanismOnLinux MessagePassing.IClientConnectionStartAPI");
    ::testing::Test::RecordProperty("given", "a client connection to a stopped server whose listen queue is full");
    ::testing::Test::RecordProperty("when", "another command is queued to the callback thread");
    ::testing::Test::RecordProperty("then",
                                    "the command runs, and the connection becomes ready once the server accepts");

    // Given a stopped server with a full listen queue
    StoppedServer server{identifier_};
    server.FillListenQueue();

    // and a client that connects to it on the callback thread
    UnixDomainClientFactory factory{engine_};
    auto client = factory.Create(ServiceProtocolConfig{identifier_, 8U, 8U, 8U}, IClientFactory::ClientConfig{});
    client->Start(IClientConnection::StateCallback{}, IClientConnection::NotifyCallback{});

    // When another command is queued to the callback thread
    std::promise<void> executed{};
    ISharedResourceEngine::CommandQueueEntry command{};
    engine_->EnqueueCommand(
        command,
        ISharedResourceEngine::TimePoint{},
        [&executed](auto) noexcept {
            executed.set_value();
        },
        &command);

    // Then it is executed although the server still accepts nothing
    auto command_executed = executed.get_future();
    EXPECT_EQ(command_executed.wait_for(kTimeout), std::future_status::ready);
    EXPECT_EQ(client->GetState(), IClientConnection::State::kStarting);

    // and the client connects once the server accepts connections
    server.AcceptAll();
    const auto deadline = std::chrono::steady_clock::now() + kTimeout;
    while ((client->GetState() != IClientConnection::State::kReady) && (std::chrono::steady_clock::now() < deadline))
    {
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    EXPECT_EQ(client->GetState(), IClientConnection::State::kReady);
    command_executed.wait();
}

TEST_F(UnixDomainEngineConnectTest, ConnectedSocketHasNoSendTimeout)
{
    ::testing::Test::RecordProperty("lobster-tracing", "MessagePassing.TransportMechanismOnLinux");
    ::testing::Test::RecordProperty("given", "a server with space in its listen queue");
    ::testing::Test::RecordProperty("when", "a client connects to it");
    ::testing::Test::RecordProperty("then", "sends on the connected socket have no timeout");

    // Given a server with space in its listen queue
    StoppedServer server{identifier_};

    // When connecting to it
    const auto result = engine_->TryOpenClientConnection(identifier_);
    ASSERT_TRUE(result.has_value());

    // Then sends on the connected socket have no timeout
    timeval timeout{1, 1};
    socklen_t length{sizeof(timeout)};
    EXPECT_EQ(::getsockopt(result.value(), SOL_SOCKET, SO_SNDTIMEO, &timeout, &length), 0);
    EXPECT_EQ(timeout.tv_sec, 0);
    EXPECT_EQ(timeout.tv_usec, 0);
    engine_->CloseClientConnection(result.value());
}

TEST_F(UnixDomainEngineConnectTest, SocketIsClosedIfConnectLimitCannotBeSet)
{
    ::testing::Test::RecordProperty("lobster-tracing", "MessagePassing.OsIpcFaultHandling");
    ::testing::Test::RecordProperty("given", "a socket whose send timeout cannot be set");
    ::testing::Test::RecordProperty("when", "a client connects");
    ::testing::Test::RecordProperty("then", "no connect is attempted, the error is returned and the socket is closed");

    // Given a socket whose send timeout cannot be set, expect that it is not connected
    UseSocketMock();
    EXPECT_CALL(*socket_mock_, setsockopt(client_fd_, SOL_SOCKET, SO_SNDTIMEO, _, _))
        .WillOnce(Return(score::cpp::make_unexpected(score::os::Error::createFromErrno(ENOMEM))));
    EXPECT_CALL(*socket_mock_, connect(_, _, _)).Times(0);

    // When connecting
    const auto result = engine_->TryOpenClientConnection(identifier_);

    // Then the error is returned and the socket is closed
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().GetOsDependentErrorCode(), ENOMEM);
    ExpectClientFdIsClosed();
}

TEST_F(UnixDomainEngineConnectTest, SocketIsClosedIfConnectLimitCannotBeCleared)
{
    ::testing::Test::RecordProperty("lobster-tracing", "MessagePassing.OsIpcFaultHandling");
    ::testing::Test::RecordProperty("given", "a socket that connects but whose send timeout cannot be cleared");
    ::testing::Test::RecordProperty("when", "a client connects");
    ::testing::Test::RecordProperty("then", "the error is returned and the socket is closed");

    // Given a socket that connects, but whose send timeout cannot be cleared
    UseSocketMock();
    EXPECT_CALL(*socket_mock_, setsockopt(client_fd_, SOL_SOCKET, SO_SNDTIMEO, _, _))
        .WillOnce(Return(score::cpp::expected_blank<score::os::Error>{}))
        .WillOnce(Return(score::cpp::make_unexpected(score::os::Error::createFromErrno(ENOMEM))));
    EXPECT_CALL(*socket_mock_, connect(client_fd_, _, _))
        .WillOnce(Return(score::cpp::expected_blank<score::os::Error>{}));

    // When connecting
    const auto result = engine_->TryOpenClientConnection(identifier_);

    // Then the error is returned and the socket is closed
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().GetOsDependentErrorCode(), ENOMEM);
    ExpectClientFdIsClosed();
}

TEST_F(UnixDomainEngineConnectTest, InterruptedConnectEndsWithRetryError)
{
    ::testing::Test::RecordProperty("lobster-tracing", "MessagePassing.OsIpcFaultHandling");
    ::testing::Test::RecordProperty("given", "a socket whose connect is interrupted by a signal");
    ::testing::Test::RecordProperty("when", "a client connects");
    ::testing::Test::RecordProperty(
        "then", "``EAGAIN`` is returned, so that ClientConnection tries again, and the socket is closed");

    // Given a socket whose connect is interrupted by a signal
    UseSocketMock();
    EXPECT_CALL(*socket_mock_, setsockopt(client_fd_, SOL_SOCKET, SO_SNDTIMEO, _, _))
        .WillOnce(Return(score::cpp::expected_blank<score::os::Error>{}));
    EXPECT_CALL(*socket_mock_, connect(client_fd_, _, _))
        .WillOnce(Return(score::cpp::make_unexpected(score::os::Error::createFromErrno(EINTR))));

    // When connecting
    const auto result = engine_->TryOpenClientConnection(identifier_);

    // Then the error makes ClientConnection try again, and the socket is closed
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().GetOsDependentErrorCode(), EAGAIN);
    ExpectClientFdIsClosed();
}

}  // namespace
}  // namespace score::message_passing
