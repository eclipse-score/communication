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
#include "score/someip/sd_daemon/sd_only_router/routing_control_client.h"

#include "score/message_passing/mock/client_connection_mock.h"
#include "score/message_passing/mock/client_factory_mock.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <utility>
#include <vector>

namespace score::someip::sd_daemon
{
namespace
{

using routing_control_protocol::Message;
using routing_control_protocol::Opcode;
using score::message_passing::ClientConnectionMock;
using score::message_passing::ClientConnectionMockFacade;
using score::message_passing::ClientFactoryMock;
using score::message_passing::IClientConnection;
using score::message_passing::IClientFactory;
using score::message_passing::ServiceProtocolConfig;
using ::testing::_;
using ::testing::AllOf;
using ::testing::Field;
using ::testing::NiceMock;
using ::testing::Return;

constexpr std::chrono::milliseconds kTimeout{100};

void Trace(const char* const requirements, const char* const given, const char* const when, const char* const then)
{
    ::testing::Test::RecordProperty("lobster-tracing", requirements);
    ::testing::Test::RecordProperty("given", given);
    ::testing::Test::RecordProperty("when", when);
    ::testing::Test::RecordProperty("then", then);
}

Message RemoveRemoteService()
{
    Message command{};
    command.opcode = Opcode::kRemoveRemoteService;
    command.service = 0x1234U;
    command.instance = 0x5678U;
    return command;
}

class RoutingControlClientTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        ON_CALL(factory_, Create(_, _))
            .WillByDefault([this](const ServiceProtocolConfig&, const IClientFactory::ClientConfig&) {
                return score::cpp::pmr::make_unique<ClientConnectionMockFacade>(score::cpp::pmr::get_default_resource(),
                                                                                connection_);
            });
        ON_CALL(connection_, Start(_, _))
            .WillByDefault([this](IClientConnection::StateCallback state_callback, IClientConnection::NotifyCallback) {
                state_callback_ = std::move(state_callback);
                if (state_on_start_ != IClientConnection::State::kStarting)
                {
                    state_callback_(state_on_start_);
                }
            });
        ON_CALL(connection_, Send(_)).WillByDefault([this](score::cpp::span<const std::uint8_t> message) {
            sent_.emplace_back(message.begin(), message.end());
            return score::cpp::expected_blank<score::os::Error>{};
        });
    }

    NiceMock<ClientFactoryMock> factory_{};
    NiceMock<ClientConnectionMock> connection_{};
    IClientConnection::State state_on_start_{IClientConnection::State::kReady};
    IClientConnection::StateCallback state_callback_{};
    std::vector<std::vector<std::uint8_t>> sent_{};
    RoutingControlClient client_{factory_};
};

TEST_F(RoutingControlClientTest, ConnectsToTheRoutingModule)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RoutingCommands",
          "a routing module that accepts the connection",
          "the routing control client connects",
          "it connects to the routing control protocol service identifier and reports success");

    EXPECT_CALL(factory_,
                Create(AllOf(Field(&ServiceProtocolConfig::identifier, routing_control_protocol::kServiceIdentifier),
                             Field(&ServiceProtocolConfig::max_send_size, routing_control_protocol::kMaxMessageSize)),
                       Field(&IClientFactory::ClientConfig::fully_ordered, true)));

    EXPECT_TRUE(client_.Connect(kTimeout));
}

TEST_F(RoutingControlClientTest, ConnectTimesOutWhileTheRoutingModuleIsNotReachable)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RoutingModuleUnavailable",
          "a routing module that does not accept the connection",
          "the routing control client connects and sends a routing command",
          "connecting reports a failure after the timeout and the command is dropped");

    state_on_start_ = IClientConnection::State::kStarting;
    EXPECT_CALL(connection_, Send(_)).Times(0);

    EXPECT_FALSE(client_.Connect(kTimeout));
    EXPECT_FALSE(client_.Send(RemoveRemoteService()));
}

TEST_F(RoutingControlClientTest, ConnectFailsWhenTheConnectionStopsWhileConnecting)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RoutingModuleUnavailable",
          "a routing module that stops the connection while it is being established",
          "the routing control client connects",
          "connecting reports a failure without waiting for the timeout");

    state_on_start_ = IClientConnection::State::kStopped;

    EXPECT_FALSE(client_.Connect(std::chrono::seconds{5}));
}

TEST_F(RoutingControlClientTest, ConnectsLaterOnTheExistingConnection)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RoutingCommands,SomeipSdDaemon.CR_SdDaemon_RoutingModuleUnavailable",
          "a routing module that accepts the connection only after the first connect timed out",
          "the routing control client connects again and the connection reports that it is ready twice",
          "no second connection is created, connecting succeeds and commands are sent");

    state_on_start_ = IClientConnection::State::kStarting;
    EXPECT_CALL(factory_, Create(_, _)).Times(1);

    EXPECT_FALSE(client_.Connect(kTimeout));
    state_callback_(IClientConnection::State::kReady);
    EXPECT_TRUE(client_.Connect(kTimeout));
    state_callback_(IClientConnection::State::kReady);

    EXPECT_TRUE(client_.Send(RemoveRemoteService()));
    EXPECT_EQ(sent_.size(), 1U);
}

TEST_F(RoutingControlClientTest, SendsEncodedRoutingCommands)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RoutingCommands",
          "a connected routing control client",
          "a remove-remote-service command is sent",
          "the routing module receives the command encoded in the routing control protocol");

    ASSERT_TRUE(client_.Connect(kTimeout));

    EXPECT_TRUE(client_.Send(RemoveRemoteService()));

    ASSERT_EQ(sent_.size(), 1U);
    const auto decoded =
        routing_control_protocol::Decode(score::cpp::span<const std::uint8_t>{sent_[0].data(), sent_[0].size()});
    ASSERT_TRUE(decoded.has_value());
    EXPECT_EQ(decoded.value().opcode, Opcode::kRemoveRemoteService);
    EXPECT_EQ(decoded.value().service, 0x1234U);
    EXPECT_EQ(decoded.value().instance, 0x5678U);
}

TEST_F(RoutingControlClientTest, DropsCommandsBeforeConnectingAndAfterTheConnectionIsLost)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RoutingModuleUnavailable",
          "a routing control client that is not connected yet, and later one whose connection was lost",
          "a routing command is sent in both states",
          "both commands are dropped without being handed to the connection");

    EXPECT_FALSE(client_.Send(RemoveRemoteService()));
    ASSERT_TRUE(client_.Connect(kTimeout));
    state_callback_(IClientConnection::State::kStopped);

    EXPECT_FALSE(client_.Send(RemoveRemoteService()));
    EXPECT_TRUE(sent_.empty());
}

TEST_F(RoutingControlClientTest, DropsInvalidCommands)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RoutingModuleUnavailable",
          "a connected routing control client",
          "a remove-remote-service command with an event, which that opcode does not use, is sent",
          "the command is dropped without being handed to the connection");

    ASSERT_TRUE(client_.Connect(kTimeout));
    Message invalid = RemoveRemoteService();
    invalid.event = 0x8001U;

    EXPECT_FALSE(client_.Send(invalid));
    EXPECT_TRUE(sent_.empty());
}

TEST_F(RoutingControlClientTest, ReportsTransportFailures)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RoutingModuleUnavailable",
          "a connected routing control client whose connection fails to send",
          "a routing command is sent",
          "sending reports a failure");

    ASSERT_TRUE(client_.Connect(kTimeout));
    EXPECT_CALL(connection_, Send(_))
        .WillOnce(Return(score::cpp::make_unexpected(score::os::Error::createFromErrno(EAGAIN))));

    EXPECT_FALSE(client_.Send(RemoveRemoteService()));
}

TEST_F(RoutingControlClientTest, ReportsFailureWhenNoConnectionCanBeCreated)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RoutingModuleUnavailable",
          "a client factory that cannot create a connection",
          "the routing control client connects and sends a routing command",
          "connecting reports a failure and the command is dropped");

    EXPECT_CALL(factory_, Create(_, _)).WillOnce([](const ServiceProtocolConfig&, const IClientFactory::ClientConfig&) {
        return score::cpp::pmr::unique_ptr<IClientConnection>{};
    });

    EXPECT_FALSE(client_.Connect(kTimeout));
    EXPECT_FALSE(client_.Send(RemoveRemoteService()));
}

}  // namespace
}  // namespace score::someip::sd_daemon
