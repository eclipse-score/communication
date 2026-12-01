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
#include "score/someip/sd_daemon/sd_only_router/sd_only_router.h"

#include "score/someip/sd_daemon/sd_only_router/routing_command_sender_mock.h"

#include "socket/IP4Address.h"
#include "socket/IP6Address.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace score::someip::sd_daemon
{
namespace
{

using routing_control_protocol::EventIds;
using routing_control_protocol::Ipv4Address;
using routing_control_protocol::Message;
using routing_control_protocol::Opcode;
using ::testing::_;
using ::testing::AllOf;
using ::testing::Field;
using ::testing::InSequence;
using ::testing::Return;
using ::testing::StrictMock;

constexpr auto kConfigPath{"score/someip/sd_daemon/testing/sd_daemon_test_config.json"};
constexpr std::uint16_t kClientId{0x0101U};

void Trace(const char* const requirements, const char* const given, const char* const when, const char* const then)
{
    ::testing::Test::RecordProperty("lobster-tracing", requirements);
    ::testing::Test::RecordProperty("given", given);
    ::testing::Test::RecordProperty("when", when);
    ::testing::Test::RecordProperty("then", then);
}

std::shared_ptr<lgsomeip::osabstraction::Address> UdpAddress(const std::string& ip, const std::uint16_t port)
{
    auto address = std::make_shared<lgsomeip::osabstraction::IP4Address>();
    address->set_reliable(false);
    address->set_port_address(port);
    address->set_ip_address(ip);
    return address;
}

auto IsCommand(const Opcode opcode, const std::uint16_t service, const std::uint16_t instance)
{
    return AllOf(
        Field(&Message::opcode, opcode), Field(&Message::service, service), Field(&Message::instance, instance));
}

auto IsSubscription(const Opcode opcode, const std::uint16_t service, const std::uint16_t event)
{
    return AllOf(Field(&Message::opcode, opcode), Field(&Message::service, service), Field(&Message::event, event));
}

class SdOnlyRouterTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        router_->SetServiceManager(&service_manager_);
        ON_CALL(sender_, Send(_)).WillByDefault(Return(true));
    }

    void AddRemoteService()
    {
        static_cast<void>(
            router_->add_route(0x1234U, 0x5678U, 0U, nullptr, 0U, UdpAddress("10.0.3.2", 30509U), 30600U, 0U, nullptr));
    }

    void AddLocalService()
    {
        static_cast<void>(router_->add_route(0x2345U, 0x0001U, kClientId, nullptr, 0U, nullptr, 30620U, 0U, nullptr));
    }

    StrictMock<RoutingCommandSenderMock> sender_{};
    std::shared_ptr<SdOnlyRouter> router_{std::make_shared<SdOnlyRouter>(sender_)};
    lgsomeip::ServiceManager service_manager_{"sd_only_router_test", kConfigPath, router_};
};

TEST_F(SdOnlyRouterTest, RemoteOfferAddsRemoteServiceWithConfiguredEvents)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RoutingCommands,SomeipSdDaemon.CR_SdDaemon_RoutingConfiguration",
          "a configured consumed service instance",
          "the state machine adds the route of a remote offer from 10.0.3.2:30509 on local UDP port 30600",
          "an add-remote-service command with the remote endpoint, the local port and the configured events in "
          "ascending order is sent");

    Message sent{};
    EXPECT_CALL(sender_, Send(IsCommand(Opcode::kAddRemoteService, 0x1234U, 0x5678U)))
        .WillOnce([&sent](const Message& command) {
            sent = command;
            return true;
        });

    AddRemoteService();

    EXPECT_EQ(sent.local_port, 30600U);
    EXPECT_EQ(sent.remote_ip, (Ipv4Address{10U, 0U, 3U, 2U}));
    EXPECT_EQ(sent.remote_port, 30509U);
    EXPECT_EQ(sent.events, (EventIds{0x8001U, 0x8778U}));
    EXPECT_TRUE(sent.fields.empty());
    EXPECT_EQ(sent.major, 0U);
}

TEST_F(SdOnlyRouterTest, LocalOfferAddsLocalServiceWithConfiguredFieldsAndMajor)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RoutingCommands,SomeipSdDaemon.CR_SdDaemon_RoutingConfiguration",
          "a configured provided service instance with one field and major version 2",
          "the state machine adds the route of the offer of a local client on local UDP port 30620",
          "an add-local-service command with the local port, the major version, the events and the fields is sent");

    Message sent{};
    EXPECT_CALL(sender_, Send(IsCommand(Opcode::kAddLocalService, 0x2345U, 0x0001U)))
        .WillOnce([&sent](const Message& command) {
            sent = command;
            return true;
        });

    AddLocalService();

    EXPECT_EQ(sent.local_port, 30620U);
    EXPECT_EQ(sent.major, 2U);
    EXPECT_EQ(sent.events, (EventIds{0x8001U, 0x8002U}));
    EXPECT_EQ(sent.fields, (EventIds{0x8001U}));
    EXPECT_EQ(sent.remote_port, 0U);
}

TEST_F(SdOnlyRouterTest, RemoveRouteRemovesTheServiceOfTheMatchingDirection)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RoutingCommands",
          "a forwarded remote service and a forwarded local service",
          "the state machine removes both routes and then the remote route again",
          "a remove-remote-service and a remove-local-service command are sent, the repeated removal sends nothing");

    {
        InSequence sequence{};
        EXPECT_CALL(sender_, Send(IsCommand(Opcode::kAddRemoteService, 0x1234U, 0x5678U)));
        EXPECT_CALL(sender_, Send(IsCommand(Opcode::kAddLocalService, 0x2345U, 0x0001U)));
        EXPECT_CALL(sender_, Send(IsCommand(Opcode::kRemoveRemoteService, 0x1234U, 0x5678U)));
        EXPECT_CALL(sender_, Send(IsCommand(Opcode::kRemoveLocalService, 0x2345U, 0x0001U)));
    }

    AddRemoteService();
    AddLocalService();
    router_->remove_route(0x1234U, 0x5678U);
    router_->remove_route(0x2345U, 0x0001U);
    router_->remove_route(0x1234U, 0x5678U);
}

TEST_F(SdOnlyRouterTest, RoutesWithoutIpv4UdpEndpointOrConfigurationAreNotForwarded)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RoutingIpv4Udp,SomeipSdDaemon.CR_SdDaemon_RoutingConfiguration",
          "remote offers with an IPv6 endpoint, with a TCP endpoint only, of an unconfigured service, and a local "
          "offer without UDP port",
          "the state machine adds their routes and removes the first one",
          "no routing command is sent and the routes are accepted");

    auto ipv6 = std::make_shared<lgsomeip::osabstraction::IP6Address>();
    ipv6->set_ip_address("fe80::1");
    ipv6->set_port_address(30509U);

    EXPECT_TRUE(router_->add_route(0x1234U, 0x5678U, 0U, nullptr, 0U, ipv6, 30600U, 0U, nullptr));
    EXPECT_TRUE(
        router_->add_route(0x1234U, 0x5678U, 0U, UdpAddress("10.0.3.2", 30509U), 30509U, nullptr, 30600U, 0U, nullptr));
    EXPECT_TRUE(
        router_->add_route(0x9999U, 0x0001U, 0U, nullptr, 0U, UdpAddress("10.0.3.2", 30509U), 30600U, 0U, nullptr));
    EXPECT_TRUE(router_->add_route(0x2345U, 0x0001U, kClientId, nullptr, 0U, nullptr, 0U, 0U, nullptr));
    router_->remove_route(0x1234U, 0x5678U);
}

TEST_F(SdOnlyRouterTest, LocalSubscriptionIsAddedAndRemoved)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RoutingCommands",
          "a local client whose subscription to a remote service instance was acknowledged",
          "the state machine adds and then removes the subscribe route of one event",
          "an add-local-subscription and a remove-local-subscription command for that event are sent");

    {
        InSequence sequence{};
        EXPECT_CALL(sender_, Send(IsSubscription(Opcode::kAddLocalSubscription, 0x1234U, 0x8778U)));
        EXPECT_CALL(sender_, Send(IsSubscription(Opcode::kRemoveLocalSubscription, 0x1234U, 0x8778U)));
    }

    router_->add_subscribe_route(0x1234U, 0x5678U, 0x8778U, kClientId, nullptr, 0x4465U);
    router_->remove_subscribe_route(0x1234U, 0x5678U, 0x8778U, kClientId);
}

TEST_F(SdOnlyRouterTest, RemoteSubscriptionIsAddedAndRemoved)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RoutingCommands",
          "a remote consumer 192.168.0.7:30721 subscribed to a local service instance",
          "the state machine adds and then removes the subscribe route of one event",
          "an add-remote-subscription and a remove-remote-subscription command with the remote endpoint are sent");

    std::vector<Message> sent{};
    EXPECT_CALL(sender_, Send(_)).Times(2).WillRepeatedly([&sent](const Message& command) {
        sent.push_back(command);
        return true;
    });

    router_->add_subscribe_route(0x2345U, 0x0001U, 0x8001U, 0U, UdpAddress("192.168.0.7", 30721U), 0x0010U);
    router_->remove_subscribe_route(0x2345U, 0x0001U, 0x8001U, 0U, UdpAddress("192.168.0.7", 30721U));

    ASSERT_EQ(sent.size(), 2U);
    EXPECT_EQ(sent[0].opcode, Opcode::kAddRemoteSubscription);
    EXPECT_EQ(sent[1].opcode, Opcode::kRemoveRemoteSubscription);
    for (const auto& command : sent)
    {
        EXPECT_EQ(command.event, 0x8001U);
        EXPECT_EQ(command.remote_ip, (Ipv4Address{192U, 168U, 0U, 7U}));
        EXPECT_EQ(command.remote_port, 30721U);
    }
}

TEST_F(SdOnlyRouterTest, MulticastAndNonUdpSubscriptionsAreNotForwarded)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RoutingIpv4Udp",
          "a multicast subscription of a local client and a remote subscription with a TCP endpoint",
          "the state machine adds their subscribe routes",
          "no routing command is sent");

    auto tcp = UdpAddress("192.168.0.7", 30721U);
    tcp->set_reliable(true);

    router_->add_subscribe_route(0x1234U, 0x5678U, 0x8778U, kClientId, UdpAddress("239.0.0.1", 30800U), 0x4465U);
    router_->add_subscribe_route(0x2345U, 0x0001U, 0x8001U, 0U, tcp, 0x0010U);
}

TEST_F(SdOnlyRouterTest, UndeliveredRoutingCommandDoesNotAffectServiceDiscovery)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RoutingModuleUnavailable",
          "a routing module that is not connected",
          "the state machine adds the route of a remote offer",
          "the routing command is dropped and the route is still accepted by the router");

    EXPECT_CALL(sender_, Send(_)).WillOnce(Return(false));

    EXPECT_TRUE(
        router_->add_route(0x1234U, 0x5678U, 0U, nullptr, 0U, UdpAddress("10.0.3.2", 30509U), 30600U, 0U, nullptr));
}

TEST_F(SdOnlyRouterTest, AnnouncesShutdownToTheRoutingModule)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_GracefulShutdown",
          "an SD only router",
          "the shutdown of the SD daemon is announced",
          "a shutdown command without parameters is sent to the routing module");

    EXPECT_CALL(sender_, Send(IsCommand(Opcode::kShutdown, 0U, 0U)));

    router_->AnnounceShutdown();
}

TEST_F(SdOnlyRouterTest, PassesStateMachineMessagesForClientsToTheHandler)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RequestService",
          "an SD only router with an internal message handler",
          "the state machine sends a message to client 0x0101, then the handler is removed and it sends another one",
          "the handler receives the first message with the client id, the second one is dropped");

    std::vector<std::pair<std::uint16_t, std::vector<std::uint8_t>>> received{};
    router_->SetInternalMessageHandler([&received](std::uint16_t client_id, std::vector<std::uint8_t> message) {
        received.emplace_back(client_id, std::move(message));
    });
    std::vector<std::uint8_t> message{1U, 2U, 3U};

    router_->send_internal_message(message.data(), message.size(), kClientId);
    router_->SetInternalMessageHandler(nullptr);
    router_->send_internal_message(message.data(), message.size(), kClientId);

    ASSERT_EQ(received.size(), 1U);
    EXPECT_EQ(received[0].first, kClientId);
    EXPECT_EQ(received[0].second, message);
}

TEST_F(SdOnlyRouterTest, InitWithoutStateMachineLeavesTheRouterUninitialized)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_ExceptionContainment",
          "an SD only router without service manager",
          "the router is initialized, started and stopped",
          "it reports that it is not initialized and nothing fails");

    SdOnlyRouter router{sender_};

    router.init();
    router.start();
    router.stop();

    EXPECT_FALSE(router.IsInitialized());
    EXPECT_EQ(router.get_multiplexer(), nullptr);
}

TEST(SdOnlyRouterHelperTest, ParsesOnlyDottedIpv4Addresses)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RoutingIpv4Udp",
          "dotted IPv4 addresses and other texts",
          "they are parsed",
          "IPv4 addresses yield their bytes in network byte order, IPv6 addresses and malformed texts yield nothing");

    EXPECT_EQ(ParseIpv4("10.0.3.2"), (Ipv4Address{10U, 0U, 3U, 2U}));
    EXPECT_EQ(ParseIpv4("255.255.255.255"), (Ipv4Address{255U, 255U, 255U, 255U}));
    EXPECT_FALSE(ParseIpv4("fe80::1").has_value());
    EXPECT_FALSE(ParseIpv4("10.0.3").has_value());
    EXPECT_FALSE(ParseIpv4("10.0.3.256").has_value());
    EXPECT_FALSE(ParseIpv4("").has_value());
}

TEST(SdOnlyRouterHelperTest, AcceptsOnlySdMessagesOfOtherNodesFromTheSdPort)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_SdMessageFilter",
          "an SD daemon with unicast address 10.0.3.1 and SD port 30491",
          "SD messages of 10.0.3.2 from port 30491, of 10.0.3.2 from port 30492 and of 10.0.3.1 from port 30491 are "
          "checked",
          "only the message of the other node from the SD port is accepted");

    EXPECT_TRUE(IsAcceptedSdSender("10.0.3.2", 30491U, "10.0.3.1", 30491U));
    EXPECT_FALSE(IsAcceptedSdSender("10.0.3.2", 30492U, "10.0.3.1", 30491U));
    EXPECT_FALSE(IsAcceptedSdSender("10.0.3.1", 30491U, "10.0.3.1", 30491U));
}

}  // namespace
}  // namespace score::someip::sd_daemon
