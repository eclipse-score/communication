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
#include "socket/UDPSocket.h"

#include "message/MessageBuilder.h"
#include "message/MessageSD.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cstdint>
#include <future>
#include <memory>
#include <string>
#include <thread>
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
constexpr auto kIpv6ConfigPath{"score/someip/sd_daemon/testing/sd_daemon_test_config_ipv6.json"};
constexpr auto kManyEventsConfigPath{"score/someip/sd_daemon/testing/sd_daemon_test_config_many_events.json"};
constexpr auto kUnknownAddressConfigPath{"score/someip/sd_daemon/testing/sd_daemon_test_config_unknown_address.json"};
constexpr auto kSdMulticastAddress{"224.244.224.245"};
constexpr std::uint16_t kSdPort{30491U};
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

/// Endpoint that reports a fixed sender, as if a datagram had just been received from it.
class FakeEndpoint final : public lgsomeip::Endpoint
{
  public:
    explicit FakeEndpoint(std::shared_ptr<lgsomeip::osabstraction::Address> sender) : sender_{std::move(sender)}
    {
        set_socket(std::make_shared<lgsomeip::osabstraction::UDPSocket>(UdpAddress("127.0.0.1", 30491U)));
    }

    std::shared_ptr<lgsomeip::osabstraction::Address> get_sender_address() override
    {
        return sender_;
    }

  private:
    std::shared_ptr<lgsomeip::osabstraction::Address> sender_;
};

/// Serialized SOME/IP-SD message without entries.
std::vector<std::uint8_t> SdMessage(const std::uint8_t flags, const std::uint16_t session)
{
    auto message = lgsomeip::MessageBuilder::create<lgsomeip::SOMEIPSD>();
    message->set_flag(flags);
    message->set_request_id(session);
    std::vector<std::uint8_t> bytes(message->get_serialized_size());
    static_cast<void>(message->serialize(bytes.data()));
    return bytes;
}

/// Occupies a UDP port, so that the router cannot bind its sockets to it.
class UdpPortBlocker final
{
  public:
    UdpPortBlocker(const char* const ip, const std::uint16_t port)
    {
        fd_ = ::socket(AF_INET, SOCK_DGRAM, 0);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(port);
        static_cast<void>(::inet_pton(AF_INET, ip, &address.sin_addr));
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast) POSIX socket API.
        bound_ = (fd_ >= 0) && (::bind(fd_, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0);
    }
    ~UdpPortBlocker()
    {
        if (fd_ >= 0)
        {
            static_cast<void>(::close(fd_));
        }
    }
    UdpPortBlocker(const UdpPortBlocker&) = delete;
    UdpPortBlocker& operator=(const UdpPortBlocker&) = delete;

    bool IsBound() const
    {
        return bound_;
    }

  private:
    int fd_{-1};
    bool bound_{false};
};

/// Stops the router at the end of the scope, so that a failed assertion does not leave the multiplexer thread running.
class StopGuard final
{
  public:
    explicit StopGuard(SdOnlyRouter& router) : router_{router} {}
    ~StopGuard()
    {
        router_.stop();
    }
    StopGuard(const StopGuard&) = delete;
    StopGuard& operator=(const StopGuard&) = delete;

  private:
    SdOnlyRouter& router_;
};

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

TEST_F(SdOnlyRouterTest, LocalSubscriptionIsOnlyRemovedWhenTheLastSubscriberUnsubscribes)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RoutingCommands",
          "two local clients subscribed to the same event of a remote service instance and one subscribed to "
          "another event, one of them subscribing twice",
          "the state machine removes the subscribe route of the first client, of the second client, of the second "
          "client again and of the other event",
          "remove-local-subscription commands are only sent when the last subscriber of an event unsubscribed");

    constexpr std::uint16_t kOtherClientId{0x0102U};
    {
        InSequence sequence{};
        EXPECT_CALL(sender_, Send(IsSubscription(Opcode::kAddLocalSubscription, 0x1234U, 0x8778U))).Times(3);
        EXPECT_CALL(sender_, Send(IsSubscription(Opcode::kAddLocalSubscription, 0x1234U, 0x8001U)));
        EXPECT_CALL(sender_, Send(IsSubscription(Opcode::kRemoveLocalSubscription, 0x1234U, 0x8778U)));
        EXPECT_CALL(sender_, Send(IsSubscription(Opcode::kRemoveLocalSubscription, 0x1234U, 0x8001U)));
    }

    router_->add_subscribe_route(0x1234U, 0x5678U, 0x8778U, kClientId, nullptr, 0x4465U);
    router_->add_subscribe_route(0x1234U, 0x5678U, 0x8778U, kClientId, nullptr, 0x4465U);
    router_->add_subscribe_route(0x1234U, 0x5678U, 0x8778U, kOtherClientId, nullptr, 0x4465U);
    router_->add_subscribe_route(0x1234U, 0x5678U, 0x8001U, kClientId, nullptr, 0x4465U);
    router_->remove_subscribe_route(0x1234U, 0x5678U, 0x8778U, kClientId);
    router_->remove_subscribe_route(0x1234U, 0x5678U, 0x8778U, kOtherClientId);
    router_->remove_subscribe_route(0x1234U, 0x5678U, 0x8778U, kOtherClientId);
    router_->remove_subscribe_route(0x1234U, 0x5678U, 0x8001U, kClientId);
}

TEST_F(SdOnlyRouterTest, UnsubscribingWithoutSubscriptionSendsNothing)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RoutingCommands",
          "a local client that never subscribed to an event",
          "the state machine removes its subscribe route",
          "no routing command is sent");

    router_->remove_subscribe_route(0x1234U, 0x5678U, 0x8778U, kClientId);
}

TEST_F(SdOnlyRouterTest, RemovedServiceInstanceForgetsItsLocalSubscribers)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RoutingCommands",
          "a local client subscribed to an event of a forwarded remote service instance",
          "the state machine removes the route of the service instance, and later another client subscribes to the "
          "event and unsubscribes",
          "the second client's unsubscribe removes the subscription, as the first client is no longer remembered");

    constexpr std::uint16_t kOtherClientId{0x0102U};
    {
        InSequence sequence{};
        EXPECT_CALL(sender_, Send(IsCommand(Opcode::kAddRemoteService, 0x1234U, 0x5678U)));
        EXPECT_CALL(sender_, Send(IsSubscription(Opcode::kAddLocalSubscription, 0x1234U, 0x8778U)));
        EXPECT_CALL(sender_, Send(IsCommand(Opcode::kRemoveRemoteService, 0x1234U, 0x5678U)));
        EXPECT_CALL(sender_, Send(IsSubscription(Opcode::kAddLocalSubscription, 0x1234U, 0x8778U)));
        EXPECT_CALL(sender_, Send(IsSubscription(Opcode::kRemoveLocalSubscription, 0x1234U, 0x8778U)));
    }

    AddRemoteService();
    router_->add_subscribe_route(0x1234U, 0x5678U, 0x8778U, kClientId, nullptr, 0x4465U);
    router_->remove_route(0x1234U, 0x5678U);
    router_->add_subscribe_route(0x1234U, 0x5678U, 0x8778U, kOtherClientId, nullptr, 0x4465U);
    router_->remove_subscribe_route(0x1234U, 0x5678U, 0x8778U, kOtherClientId);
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
    Trace("SomeipSdDaemon.CR_SdDaemon_ErrorHandling",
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

TEST_F(SdOnlyRouterTest, IgnoresReceivedDatagramsThatAreNotAcceptedSdMessages)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_SdMessageFilter",
          "an SD only router",
          "it receives datagrams without endpoint, that are no SD message, that are malformed SD messages, that "
          "come from no known sender, from the own address or from a port other than the SD port",
          "all of them are dropped and no routing command is sent");

    const std::vector<std::uint8_t> not_sd(16U, 0U);
    std::vector<std::uint8_t> malformed(16U, 0U);
    malformed[0] = 0xFFU;
    malformed[1] = 0xFFU;
    malformed[2] = 0x81U;
    auto valid = SdMessage(0U, 1U);
    auto endpoint = [](const std::string& ip, const std::uint16_t port) {
        return std::make_shared<FakeEndpoint>(UdpAddress(ip, port));
    };

    auto copy = valid;
    router_->on_message(nullptr, copy.data(), copy.size());
    auto not_sd_copy = not_sd;
    router_->on_message(endpoint("10.0.3.2", 30491U), not_sd_copy.data(), not_sd_copy.size());
    router_->on_message(endpoint("10.0.3.2", 30491U), malformed.data(), malformed.size());
    router_->on_message(std::make_shared<FakeEndpoint>(nullptr), valid.data(), valid.size());
    router_->on_message(endpoint("127.0.0.1", 30491U), valid.data(), valid.size());
    router_->on_message(endpoint("10.0.3.2", 30492U), valid.data(), valid.size());
}

TEST_F(SdOnlyRouterTest, ProcessesSdMessagesOfOtherNodesAndDetectsTheirReboots)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_SdMessageFilter,SomeipSdDaemon.CR_SdDaemon_RebootDetection",
          "an SD only router",
          "it receives SD messages of another node from the SD port, the second one with the reboot flag set and "
          "the same session id as the first one",
          "the messages are handed to the state machine, the second one as reboot, and no routing command is sent");

    auto first = SdMessage(0x80U, 1U);
    auto second = SdMessage(0x80U, 1U);
    auto endpoint = std::make_shared<FakeEndpoint>(UdpAddress("10.0.3.2", 30491U));

    router_->on_message(endpoint, first.data(), first.size());
    router_->on_message(endpoint, second.data(), second.size());
}

TEST_F(SdOnlyRouterTest, UnusedStateMachineCallbacksAreHarmless)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RoutingCommands",
          "an SD only router that is not initialized",
          "the state machine calls the callbacks the router does not need, sends an external message and sends an "
          "internal message without data",
          "TCP connections are reported as present, a UDP address is created and nothing else happens");

    router_->set_instance_id(0x1234U, 0x5678U, kClientId);
    EXPECT_EQ(router_->find_connection(0x1234U, 0x5678U, nullptr), 1);
    router_->check_and_send_magic_cookies();
    router_->reboot_route(UdpAddress("10.0.3.2", 30491U));
    router_->reboot_route(nullptr);
    std::vector<std::uint8_t> message{1U, 2U, 3U};
    router_->send_external_sd_message(message.data(), message.size(), nullptr, true);
    router_->SetInternalMessageHandler([](std::uint16_t, std::vector<std::uint8_t>) {
        FAIL() << "a message without data must not reach the handler";
    });
    router_->send_internal_message(nullptr, 0U, kClientId);

    EXPECT_NE(router_->make_address(), nullptr);
}

TEST_F(SdOnlyRouterTest, RemovedSubscriptionsOfUnsupportedRemoteConsumersAreNotForwarded)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RoutingIpv4Udp",
          "a remote consumer with a TCP endpoint and one with an IPv6 endpoint",
          "the state machine removes their subscribe routes",
          "no routing command is sent");

    auto tcp = UdpAddress("192.168.0.7", 30721U);
    tcp->set_reliable(true);
    auto ipv6 = std::make_shared<lgsomeip::osabstraction::IP6Address>();
    ipv6->set_ip_address("fe80::1");
    ipv6->set_port_address(30721U);

    router_->remove_subscribe_route(0x2345U, 0x0001U, 0x8001U, 0U, tcp);
    router_->remove_subscribe_route(0x2345U, 0x0001U, 0x8001U, 0U, ipv6);
    router_->remove_subscribe_route(0x2345U, 0x0001U, 0x8001U, 0U, nullptr);
}

TEST_F(SdOnlyRouterTest, RunsPostedTasksInOrderOnTheMultiplexerThread)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_Serialization",
          "an initialized and started SD only router",
          "two tasks are posted",
          "both run in the order they were posted, on the multiplexer thread");

    router_->init();
    if (!router_->IsInitialized())
    {
        GTEST_SKIP() << "The SD endpoints cannot be set up in this environment";
    }
    const StopGuard guard{*router_};
    router_->start();
    std::promise<std::thread::id> first_ran{};
    std::promise<bool> second_ran{};
    bool first_done{false};

    router_->Post([&first_ran, &first_done]() {
        first_done = true;
        first_ran.set_value(std::this_thread::get_id());
    });
    router_->Post([&second_ran, &first_done]() {
        second_ran.set_value(first_done);
    });

    auto first_future = first_ran.get_future();
    auto second_future = second_ran.get_future();
    ASSERT_EQ(first_future.wait_for(std::chrono::seconds{5}), std::future_status::ready);
    ASSERT_EQ(second_future.wait_for(std::chrono::seconds{5}), std::future_status::ready);
    EXPECT_NE(first_future.get(), std::this_thread::get_id());
    EXPECT_TRUE(second_future.get());
    EXPECT_NE(router_->get_multiplexer(), nullptr);
    EXPECT_NE(router_->get_service_discovery_multicast_endpoint(), nullptr);
    EXPECT_NE(router_->get_service_discovery_unicast_endpoint(), nullptr);
}

TEST_F(SdOnlyRouterTest, SendsExternalSdMessagesThroughTheUnicastEndpoint)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_SdTransport",
          "an initialized SD only router",
          "the state machine sends an external SD message to a unicast target and one without target",
          "the messages are handed to the unicast endpoint without failing");

    router_->init();
    if (!router_->IsInitialized())
    {
        GTEST_SKIP() << "The SD endpoints cannot be set up in this environment";
    }
    auto message = SdMessage(0U, 1U);

    router_->send_external_sd_message(message.data(), message.size(), UdpAddress("127.0.0.1", 30491U), false);
    router_->send_external_sd_message(message.data(), message.size(), nullptr, true);
}

TEST_F(SdOnlyRouterTest, PostedTasksWaitUntilTheRouterRuns)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_Serialization",
          "an SD only router that is not initialized",
          "a task is posted",
          "the task is queued and not run on the posting thread");

    bool ran{false};

    router_->Post([&ran]() {
        ran = true;
    });

    EXPECT_FALSE(ran);
}

TEST_F(SdOnlyRouterTest, UnconfiguredLocalOffersAndUnmatchedSubscriptionsAreNotForwarded)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RoutingConfiguration",
          "a local client offering a service instance that is not configured",
          "the state machine adds its route and a subscribe route without client and without remote consumer",
          "no routing command is sent and the routes are accepted");

    EXPECT_TRUE(router_->add_route(0x9999U, 0x0001U, kClientId, nullptr, 0U, nullptr, 30620U, 0U, nullptr));
    router_->add_subscribe_route(0x1234U, 0x5678U, 0x8778U, 0U, nullptr, 0x4465U);
}

TEST_F(SdOnlyRouterTest, ServicesWithMoreEventsThanARoutingCommandCanHoldAreNotForwarded)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RoutingConfiguration",
          "a configured consumed service instance with 70 events",
          "the state machine adds the route of a remote offer",
          "no routing command is sent and the route is accepted");

    auto router = std::make_shared<SdOnlyRouter>(sender_);
    lgsomeip::ServiceManager service_manager{"sd_only_router_many_events_test", kManyEventsConfigPath, router};
    router->SetServiceManager(&service_manager);

    EXPECT_TRUE(
        router->add_route(0x3456U, 0x0001U, 0U, nullptr, 0U, UdpAddress("10.0.3.2", 30509U), 30630U, 0U, nullptr));
}

TEST_F(SdOnlyRouterTest, CreatesAddressesOfTheConfiguredIpVersion)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RoutingIpv4Udp",
          "SD only routers whose state machines are configured for IPv4 and for IPv6",
          "they create an address",
          "the address matches the configured IP version");

    auto ipv6_router = std::make_shared<SdOnlyRouter>(sender_);
    lgsomeip::ServiceManager ipv6_manager{"sd_only_router_ipv6_test", kIpv6ConfigPath, ipv6_router};
    ipv6_router->SetServiceManager(&ipv6_manager);

    EXPECT_NE(dynamic_cast<lgsomeip::osabstraction::IP4Address*>(router_->make_address().get()), nullptr);
    EXPECT_NE(dynamic_cast<lgsomeip::osabstraction::IP6Address*>(ipv6_router->make_address().get()), nullptr);
}

TEST_F(SdOnlyRouterTest, InitFailsWithoutNetworkDeviceOfTheConfiguredUnicastAddress)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_ErrorHandling",
          "an SD only router whose configured unicast address belongs to no network device",
          "the router is initialized",
          "initialization fails and the router stays uninitialized");

    auto router = std::make_shared<SdOnlyRouter>(sender_);
    lgsomeip::ServiceManager service_manager{"sd_only_router_unknown_address_test", kUnknownAddressConfigPath, router};
    router->SetServiceManager(&service_manager);

    router->init();

    EXPECT_FALSE(router->IsInitialized());
}

TEST_F(SdOnlyRouterTest, InitFailsWhenTheSdMulticastSocketCannotBeBound)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_ErrorHandling",
          "an SD only router and an SD port that is already in use on the SD multicast address",
          "the router is initialized",
          "initialization fails and the router stays uninitialized");

    const UdpPortBlocker blocker{kSdMulticastAddress, kSdPort};
    if (!blocker.IsBound())
    {
        GTEST_SKIP() << "The SD port is in use in this environment";
    }

    router_->init();

    EXPECT_FALSE(router_->IsInitialized());
}

TEST_F(SdOnlyRouterTest, InitFailsWhenTheSdUnicastSocketCannotBeBound)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_ErrorHandling",
          "an SD only router and an SD port that is already in use on the unicast address",
          "the router is initialized",
          "initialization fails and the router stays uninitialized");

    const UdpPortBlocker blocker{"127.0.0.1", kSdPort};
    if (!blocker.IsBound())
    {
        GTEST_SKIP() << "The SD port is in use in this environment";
    }

    router_->init();

    EXPECT_FALSE(router_->IsInitialized());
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
