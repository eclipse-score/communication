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
#include "score/someip/sd_daemon/sd_facade/sd_facade.h"

#include "score/someip/sd_daemon/service_manager/service_manager_mock.h"

#include "score/message_passing/mock/server_connection_mock.h"
#include "score/message_passing/mock/server_factory_mock.h"
#include "score/message_passing/mock/server_mock.h"

#include "message/MessageBuilder.h"
#include "message/MessageComposer.h"
#include "message/MessageConstant.h"
#include "runtime/ApplicationConstant.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <cerrno>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace score::someip::sd_daemon
{
namespace
{

using score::message_passing::ClientIdentity;
using score::message_passing::ConnectCallback;
using score::message_passing::DisconnectCallback;
using score::message_passing::MessageCallback;
using score::message_passing::ServerConnectionMock;
using score::message_passing::ServerFactoryMock;
using score::message_passing::ServerMock;
using score::message_passing::UserData;
using sd_control_protocol::Message;
using sd_control_protocol::Opcode;
using ::testing::_;
using ::testing::Field;
using ::testing::NiceMock;
using ::testing::Return;

constexpr std::uint16_t kService{0x1234U};
constexpr std::uint16_t kInstance{0x5678U};
constexpr std::uint16_t kEventgroup{0x4465U};
constexpr std::uint16_t kFirstClientId{0x0101U};

void Trace(const char* const requirements, const char* const given, const char* const when, const char* const then)
{
    ::testing::Test::RecordProperty("lobster-tracing", requirements);
    ::testing::Test::RecordProperty("given", given);
    ::testing::Test::RecordProperty("when", when);
    ::testing::Test::RecordProperty("then", then);
}

/// Message loop that runs posted tasks only when the test asks for it.
class FakeMessageLoop final : public IMessageLoop
{
  public:
    void Post(Task task) noexcept override
    {
        tasks_.push_back(std::move(task));
    }

    void SetInternalMessageHandler(InternalMessageHandler handler) noexcept override
    {
        handler_ = std::move(handler);
    }

    void RunAll()
    {
        while (!tasks_.empty())
        {
            auto tasks = std::move(tasks_);
            tasks_.clear();
            for (auto& task : tasks)
            {
                task();
            }
        }
    }

    std::size_t PendingTasks() const
    {
        return tasks_.size();
    }

    InternalMessageHandler handler_{};

  private:
    std::vector<Task> tasks_{};
};

/// A SOME/IP-SD entry as seen by the state machine.
struct SdEntry
{
    std::uint16_t client_id;
    std::uint8_t type;
    std::uint16_t service;
    std::uint16_t instance;
    std::uint16_t eventgroup;
    std::uint8_t major;
    std::uint32_t minor;
    std::uint32_t ttl;
};

Message Request(const Opcode opcode)
{
    Message message{};
    message.opcode = opcode;
    message.service = kService;
    message.instance = kInstance;
    message.major = 1U;
    message.minor = 3U;
    message.eventgroup = ((opcode == Opcode::kSubscribe) || (opcode == Opcode::kUnsubscribe)) ? kEventgroup : 0U;
    return message;
}

std::vector<std::uint8_t> EncodeToVector(const Message& message)
{
    const auto buffer = sd_control_protocol::Encode(message);
    EXPECT_TRUE(buffer.has_value());
    return std::vector<std::uint8_t>(buffer.value().cbegin(), buffer.value().cend());
}

/// Serialized SOME/IP-SD message with one entry, as the state machine sends it to a client.
std::vector<std::uint8_t> StateMachineMessage(const std::uint8_t type,
                                              const std::uint32_t ttl,
                                              const std::uint16_t instance = kInstance)
{
    auto message = lgsomeip::MessageBuilder::create<lgsomeip::SOMEIPSD>();
    lgsomeip::SDEntry entry{type};
    entry.set_service_id(kService);
    entry.set_instance_id(instance);
    entry.set_major_version(1U);
    if ((type == lgsomeip::SOMEIP_SD_ENTRY::SUBSCRIBE::TYPEID) ||
        (type == lgsomeip::SOMEIP_SD_ENTRY::SUBSCRIBEACK::TYPEID))
    {
        entry.set_event_group_id(kEventgroup);
    }
    else
    {
        entry.set_minor_version(3U);
    }
    entry.set_ttl(ttl);
    static_cast<void>(lgsomeip::MessageComposer::add_entry(message, &entry, nullptr));
    std::vector<std::uint8_t> bytes(message->get_serialized_size());
    static_cast<void>(message->serialize(bytes.data()));
    return bytes;
}

class SdFacadeTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        ON_CALL(*server_, StartListening(_, _, _, _))
            .WillByDefault([this](ConnectCallback connect,
                                  DisconnectCallback disconnect,
                                  MessageCallback message,
                                  MessageCallback request) -> score::cpp::expected_blank<score::os::Error> {
                connect_ = std::move(connect);
                disconnect_ = std::move(disconnect);
                message_ = std::move(message);
                request_ = std::move(request);
                return {};
            });
        server_mock_ = server_.get();
        ON_CALL(server_factory_, Create(_, _)).WillByDefault(Return(::testing::ByMove(std::move(server_))));
        ON_CALL(service_manager_, OnInternalMessage(_))
            .WillByDefault([this](const std::shared_ptr<lgsomeip::MessageSD>& message) {
                for (auto& entry : message->entries())
                {
                    entries_.push_back(SdEntry{static_cast<std::uint16_t>(message->get_request_id() >> 16U),
                                               entry.get_type(),
                                               entry.get_service_id(),
                                               entry.get_instance_id(),
                                               entry.get_event_group_id(),
                                               entry.get_major_version(),
                                               entry.get_minor_version(),
                                               entry.get_ttl()});
                }
                return true;
            });
        for (auto* const client : {&client_, &other_client_})
        {
            ON_CALL(*client, GetClientIdentity()).WillByDefault(::testing::ReturnRef(identity_));
            ON_CALL(*client, Notify(_)).WillByDefault([this](score::cpp::span<const std::uint8_t> data) {
                const auto decoded = sd_control_protocol::Decode(data);
                EXPECT_TRUE(decoded.has_value());
                notifications_.push_back(decoded.value());
                return score::cpp::expected_blank<score::os::Error>{};
            });
        }
        ON_CALL(client_, GetUserData()).WillByDefault(::testing::ReturnRef(client_user_data_));
        ON_CALL(other_client_, GetUserData()).WillByDefault(::testing::ReturnRef(other_user_data_));
    }

    void StartAndConnect()
    {
        ASSERT_TRUE(facade_.Start().has_value());
        auto user_data = connect_(client_);
        ASSERT_TRUE(user_data.has_value());
        client_user_data_ = std::move(user_data).value();
    }

    void Send(const Message& message)
    {
        const auto bytes = EncodeToVector(message);
        EXPECT_TRUE(message_(client_, score::cpp::span<const std::uint8_t>{bytes.data(), bytes.size()}).has_value());
        loop_.RunAll();
    }

    void FromStateMachine(const std::uint8_t type, const std::uint32_t ttl, const std::uint16_t instance = kInstance)
    {
        ASSERT_TRUE(static_cast<bool>(loop_.handler_));
        loop_.handler_(kFirstClientId, StateMachineMessage(type, ttl, instance));
        loop_.RunAll();
    }

    void MakeAvailable()
    {
        Send(Request(Opcode::kRequestService));
        FromStateMachine(lgsomeip::SOMEIP_SD_ENTRY::OFFERSERVICE::TYPEID, lgsomeip::SOMEIP_DEFAULT_TTL_ON);
    }

    NiceMock<ServerFactoryMock> server_factory_{};
    score::cpp::pmr::unique_ptr<NiceMock<ServerMock>> server_{
        score::cpp::pmr::make_unique<NiceMock<ServerMock>>(score::cpp::pmr::get_default_resource())};
    NiceMock<ServerMock>* server_mock_{nullptr};
    NiceMock<ServiceManagerMock> service_manager_{};
    FakeMessageLoop loop_{};
    NiceMock<ServerConnectionMock> client_{};
    NiceMock<ServerConnectionMock> other_client_{};
    ClientIdentity identity_{100, 1000U, 1000U};
    UserData client_user_data_{};
    UserData other_user_data_{};

    ConnectCallback connect_{};
    DisconnectCallback disconnect_{};
    MessageCallback message_{};
    MessageCallback request_{};

    std::vector<SdEntry> entries_{};
    std::vector<Message> notifications_{};

    SdFacade facade_{server_factory_, service_manager_, loop_};
};

TEST_F(SdFacadeTest, ListensOnTheSdControlProtocolServiceIdentifier)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_ClientInterface",
          "an SD facade",
          "it is started",
          "it listens for clients on the SD control protocol service identifier with the protocol's message size");

    EXPECT_CALL(server_factory_,
                Create(::testing::AllOf(Field(&score::message_passing::ServiceProtocolConfig::identifier,
                                              sd_control_protocol::kServiceIdentifier),
                                        Field(&score::message_passing::ServiceProtocolConfig::max_send_size,
                                              sd_control_protocol::kMessageSize)),
                       _));
    EXPECT_CALL(*server_mock_, StartListening(_, _, _, _));

    EXPECT_TRUE(facade_.Start().has_value());
}

TEST_F(SdFacadeTest, StartFailsWhenListeningFails)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_ClientInterface",
          "a server that cannot listen",
          "the SD facade is started",
          "starting reports the error");

    EXPECT_CALL(*server_mock_, StartListening(_, _, _, _))
        .WillOnce(Return(score::cpp::make_unexpected(score::os::Error::createFromErrno(EACCES))));

    EXPECT_FALSE(facade_.Start().has_value());
}

TEST_F(SdFacadeTest, RegisterRepliesUniqueClientIds)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_ClientRegistration",
          "two connected clients",
          "both send a register request",
          "each reply carries a different client id");

    StartAndConnect();
    auto other = connect_(other_client_);
    ASSERT_TRUE(other.has_value());
    other_user_data_ = std::move(other).value();
    std::vector<std::uint16_t> client_ids{};
    for (auto* const client : {&client_, &other_client_})
    {
        EXPECT_CALL(*client, Reply(_)).WillOnce([&client_ids](score::cpp::span<const std::uint8_t> data) {
            const auto reply = sd_control_protocol::Decode(data);
            EXPECT_TRUE(reply.has_value());
            EXPECT_EQ(reply.value().opcode, Opcode::kRegister);
            client_ids.push_back(reply.value().client_id);
            return score::cpp::expected_blank<score::os::Error>{};
        });
    }
    const auto request = EncodeToVector(Message{});

    EXPECT_TRUE(request_(client_, score::cpp::span<const std::uint8_t>{request.data(), request.size()}).has_value());
    EXPECT_TRUE(
        request_(other_client_, score::cpp::span<const std::uint8_t>{request.data(), request.size()}).has_value());

    ASSERT_EQ(client_ids.size(), 2U);
    EXPECT_EQ(client_ids[0], kFirstClientId);
    EXPECT_NE(client_ids[0], client_ids[1]);
}

TEST_F(SdFacadeTest, RejectsRequestsOtherThanRegister)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_InvalidClientMessage",
          "a connected client",
          "it sends a subscribe message and a malformed message with reply request",
          "both requests are rejected without reply");

    StartAndConnect();
    EXPECT_CALL(client_, Reply(_)).Times(0);
    const auto subscribe = EncodeToVector(Request(Opcode::kSubscribe));
    const std::vector<std::uint8_t> malformed{1U, 2U, 3U};

    EXPECT_FALSE(
        request_(client_, score::cpp::span<const std::uint8_t>{subscribe.data(), subscribe.size()}).has_value());
    EXPECT_FALSE(
        request_(client_, score::cpp::span<const std::uint8_t>{malformed.data(), malformed.size()}).has_value());
}

TEST_F(SdFacadeTest, DropsInvalidClientMessagesAndKeepsTheConnection)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_InvalidClientMessage",
          "a connected client",
          "it sends a malformed message, a notification and a register message without reply request, then a valid "
          "request",
          "the invalid messages are dropped without disconnecting the client and the valid request is processed");

    StartAndConnect();
    const std::vector<std::uint8_t> malformed{1U, 2U, 3U};
    EXPECT_CALL(client_, RequestDisconnect()).Times(0);

    EXPECT_TRUE(
        message_(client_, score::cpp::span<const std::uint8_t>{malformed.data(), malformed.size()}).has_value());
    Send(Request(Opcode::kAvailability));
    Send(Message{});
    EXPECT_TRUE(entries_.empty());
    Send(Request(Opcode::kRequestService));

    EXPECT_EQ(entries_.size(), 1U);
}

TEST_F(SdFacadeTest, RequestServiceFindsTheInstanceAndNotifiesAvailability)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RequestService",
          "a connected client",
          "it requests a service instance and the state machine reports the instance as offered and later as stopped",
          "a find service with the client id is passed to the state machine and the client is notified of both "
          "availability changes");

    StartAndConnect();

    Send(Request(Opcode::kRequestService));
    FromStateMachine(lgsomeip::SOMEIP_SD_ENTRY::OFFERSERVICE::TYPEID, lgsomeip::SOMEIP_DEFAULT_TTL_ON);
    FromStateMachine(lgsomeip::SOMEIP_SD_ENTRY::OFFERSERVICE::TYPEID, lgsomeip::SOMEIP_DEFAULT_TTL_OFF);

    ASSERT_EQ(entries_.size(), 1U);
    EXPECT_EQ(entries_[0].type, lgsomeip::SOMEIP_SD_ENTRY::FINDSERVICE::TYPEID);
    EXPECT_EQ(entries_[0].client_id, kFirstClientId);
    EXPECT_EQ(entries_[0].service, kService);
    EXPECT_EQ(entries_[0].instance, kInstance);
    EXPECT_EQ(entries_[0].major, 1U);
    EXPECT_EQ(entries_[0].minor, 3U);
    EXPECT_EQ(entries_[0].ttl, lgsomeip::SOMEIP_DEFAULT_TTL_ON);
    ASSERT_EQ(notifications_.size(), 2U);
    EXPECT_EQ(notifications_[0].opcode, Opcode::kAvailability);
    EXPECT_EQ(notifications_[0].service, kService);
    EXPECT_EQ(notifications_[0].instance, kInstance);
    EXPECT_EQ(notifications_[0].flag, 1U);
    EXPECT_EQ(notifications_[1].opcode, Opcode::kAvailability);
    EXPECT_EQ(notifications_[1].flag, 0U);
}

TEST_F(SdFacadeTest, ReleaseServiceUnsubscribesAndStopsFinding)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_ReleaseService",
          "a client subscribed to an eventgroup of an available service instance",
          "it releases the service instance",
          "the subscription is ended and the find service is stopped, both with TTL 0");

    StartAndConnect();
    MakeAvailable();
    Send(Request(Opcode::kSubscribe));
    entries_.clear();

    Send(Request(Opcode::kReleaseService));

    ASSERT_EQ(entries_.size(), 2U);
    EXPECT_EQ(entries_[0].type, lgsomeip::SOMEIP_SD_ENTRY::SUBSCRIBE::TYPEID);
    EXPECT_EQ(entries_[0].eventgroup, kEventgroup);
    EXPECT_EQ(entries_[0].ttl, lgsomeip::SOMEIP_DEFAULT_TTL_OFF);
    EXPECT_EQ(entries_[1].type, lgsomeip::SOMEIP_SD_ENTRY::FINDSERVICE::TYPEID);
    EXPECT_EQ(entries_[1].ttl, lgsomeip::SOMEIP_DEFAULT_TTL_OFF);
}

TEST_F(SdFacadeTest, SubscribeWaitsUntilTheInstanceIsAvailable)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_Subscribe",
          "a client that requested a service instance which is not available yet",
          "it subscribes an eventgroup and the instance becomes available afterwards",
          "the subscription is passed to the state machine only once the instance is available");

    StartAndConnect();
    Send(Request(Opcode::kRequestService));
    entries_.clear();

    Send(Request(Opcode::kSubscribe));
    EXPECT_TRUE(entries_.empty());
    FromStateMachine(lgsomeip::SOMEIP_SD_ENTRY::OFFERSERVICE::TYPEID, lgsomeip::SOMEIP_DEFAULT_TTL_ON);

    ASSERT_EQ(entries_.size(), 1U);
    EXPECT_EQ(entries_[0].type, lgsomeip::SOMEIP_SD_ENTRY::SUBSCRIBE::TYPEID);
    EXPECT_EQ(entries_[0].eventgroup, kEventgroup);
    EXPECT_EQ(entries_[0].major, 1U);
    EXPECT_EQ(entries_[0].ttl, lgsomeip::SOMEIP_DEFAULT_TTL_ON);
}

TEST_F(SdFacadeTest, LostSubscriptionIsNotifiedAndRenewedOnTheNextOffer)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_Subscribe,SomeipSdDaemon.CR_SdDaemon_SubscriptionState",
          "a client subscribed to an eventgroup of an available service instance",
          "the instance becomes unavailable and then available again",
          "the client is notified of the lost subscription and the subscription is passed to the state machine again");

    StartAndConnect();
    MakeAvailable();
    Send(Request(Opcode::kSubscribe));
    entries_.clear();
    notifications_.clear();

    FromStateMachine(lgsomeip::SOMEIP_SD_ENTRY::OFFERSERVICE::TYPEID, lgsomeip::SOMEIP_DEFAULT_TTL_OFF);
    FromStateMachine(lgsomeip::SOMEIP_SD_ENTRY::OFFERSERVICE::TYPEID, lgsomeip::SOMEIP_DEFAULT_TTL_ON);

    ASSERT_EQ(notifications_.size(), 3U);
    EXPECT_EQ(notifications_[1].opcode, Opcode::kSubscriptionState);
    EXPECT_EQ(notifications_[1].eventgroup, kEventgroup);
    EXPECT_EQ(notifications_[1].flag, 0U);
    ASSERT_EQ(entries_.size(), 1U);
    EXPECT_EQ(entries_[0].type, lgsomeip::SOMEIP_SD_ENTRY::SUBSCRIBE::TYPEID);
    EXPECT_EQ(entries_[0].ttl, lgsomeip::SOMEIP_DEFAULT_TTL_ON);
}

TEST_F(SdFacadeTest, SubscriptionAcknowledgementIsNotified)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_SubscriptionState",
          "a client subscribed to an eventgroup of an available service instance",
          "the state machine reports the acknowledgement of the subscription",
          "the client is notified that the subscription of the eventgroup is acknowledged");

    StartAndConnect();
    MakeAvailable();
    Send(Request(Opcode::kSubscribe));
    notifications_.clear();

    FromStateMachine(lgsomeip::SOMEIP_SD_ENTRY::SUBSCRIBEACK::TYPEID, lgsomeip::SOMEIP_DEFAULT_TTL_ON);

    ASSERT_EQ(notifications_.size(), 1U);
    EXPECT_EQ(notifications_[0].opcode, Opcode::kSubscriptionState);
    EXPECT_EQ(notifications_[0].service, kService);
    EXPECT_EQ(notifications_[0].instance, kInstance);
    EXPECT_EQ(notifications_[0].eventgroup, kEventgroup);
    EXPECT_EQ(notifications_[0].flag, 1U);
}

TEST_F(SdFacadeTest, UnsubscribeEndsOnlyAnExistingSubscription)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_Unsubscribe",
          "a client subscribed to an eventgroup of an available service instance",
          "it unsubscribes the eventgroup twice",
          "the subscription is ended once with TTL 0");

    StartAndConnect();
    MakeAvailable();
    Send(Request(Opcode::kSubscribe));
    entries_.clear();

    Send(Request(Opcode::kUnsubscribe));
    Send(Request(Opcode::kUnsubscribe));

    ASSERT_EQ(entries_.size(), 1U);
    EXPECT_EQ(entries_[0].type, lgsomeip::SOMEIP_SD_ENTRY::SUBSCRIBE::TYPEID);
    EXPECT_EQ(entries_[0].ttl, lgsomeip::SOMEIP_DEFAULT_TTL_OFF);
}

TEST_F(SdFacadeTest, OffersEachInstanceOnceAndStopsOnlyOwnOffers)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_OfferService",
          "a connected client",
          "it offers a service instance twice, stops the offer twice and stops an offer of another instance",
          "the instance is offered once and stopped once with the offered version, nothing else is passed on");

    StartAndConnect();
    Message other_instance = Request(Opcode::kStopOfferService);
    other_instance.instance = 0x0001U;

    Send(Request(Opcode::kOfferService));
    Send(Request(Opcode::kOfferService));
    Message stop = Request(Opcode::kStopOfferService);
    stop.major = 0U;
    stop.minor = 0U;
    Send(stop);
    Send(stop);
    Send(other_instance);

    ASSERT_EQ(entries_.size(), 2U);
    EXPECT_EQ(entries_[0].type, lgsomeip::SOMEIP_SD_ENTRY::OFFERSERVICE::TYPEID);
    EXPECT_EQ(entries_[0].ttl, lgsomeip::SOMEIP_DEFAULT_TTL_ON);
    EXPECT_EQ(entries_[1].type, lgsomeip::SOMEIP_SD_ENTRY::OFFERSERVICE::TYPEID);
    EXPECT_EQ(entries_[1].ttl, lgsomeip::SOMEIP_DEFAULT_TTL_OFF);
    EXPECT_EQ(entries_[1].major, 1U);
    EXPECT_EQ(entries_[1].minor, 3U);
}

TEST_F(SdFacadeTest, AcknowledgesRemoteSubscriptionsOfOfferedInstancesOnly)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RemoteSubscriptionAcceptance",
          "a client offering a service instance",
          "the state machine forwards a remote subscription to that instance and one to an instance not offered",
          "only the subscription to the offered instance is acknowledged on behalf of the client");

    StartAndConnect();
    Send(Request(Opcode::kOfferService));
    entries_.clear();

    FromStateMachine(lgsomeip::SOMEIP_SD_ENTRY::SUBSCRIBE::TYPEID, lgsomeip::SOMEIP_DEFAULT_TTL_ON);
    FromStateMachine(lgsomeip::SOMEIP_SD_ENTRY::SUBSCRIBE::TYPEID, lgsomeip::SOMEIP_DEFAULT_TTL_ON, 0x0001U);

    ASSERT_EQ(entries_.size(), 1U);
    EXPECT_EQ(entries_[0].type, lgsomeip::SOMEIP_SD_ENTRY::SUBSCRIBEACK::TYPEID);
    EXPECT_EQ(entries_[0].client_id, kFirstClientId);
    EXPECT_EQ(entries_[0].instance, kInstance);
    EXPECT_EQ(entries_[0].eventgroup, kEventgroup);
    EXPECT_EQ(entries_[0].ttl, lgsomeip::SOMEIP_DEFAULT_TTL_ON);
}

TEST_F(SdFacadeTest, DisconnectStopsOffersAndRemovesTheClientState)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_ClientDisconnect",
          "a client offering a service instance",
          "the client disconnects and the state machine then sends it a message",
          "the offer is stopped, the state machine removes the client's state and the late message is ignored");

    StartAndConnect();
    Send(Request(Opcode::kOfferService));
    entries_.clear();
    EXPECT_CALL(service_manager_, OnDisconnectedApplication(kFirstClientId));
    EXPECT_CALL(client_, Notify(_)).Times(0);

    disconnect_(client_);
    loop_.RunAll();
    FromStateMachine(lgsomeip::SOMEIP_SD_ENTRY::OFFERSERVICE::TYPEID, lgsomeip::SOMEIP_DEFAULT_TTL_ON);

    ASSERT_EQ(entries_.size(), 1U);
    EXPECT_EQ(entries_[0].type, lgsomeip::SOMEIP_SD_ENTRY::OFFERSERVICE::TYPEID);
    EXPECT_EQ(entries_[0].ttl, lgsomeip::SOMEIP_DEFAULT_TTL_OFF);
}

TEST_F(SdFacadeTest, ProcessesClientAndStateMachineMessagesOnTheMessageLoop)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_Serialization",
          "a connected client",
          "it sends a request and the state machine sends it a message, before the message loop runs",
          "neither is processed until the message loop runs");

    StartAndConnect();
    const auto bytes = EncodeToVector(Request(Opcode::kRequestService));

    EXPECT_TRUE(message_(client_, score::cpp::span<const std::uint8_t>{bytes.data(), bytes.size()}).has_value());
    loop_.handler_(
        kFirstClientId,
        StateMachineMessage(lgsomeip::SOMEIP_SD_ENTRY::OFFERSERVICE::TYPEID, lgsomeip::SOMEIP_DEFAULT_TTL_ON));
    EXPECT_TRUE(entries_.empty());
    EXPECT_TRUE(notifications_.empty());
    EXPECT_EQ(loop_.PendingTasks(), 2U);
    loop_.RunAll();

    EXPECT_EQ(entries_.size(), 1U);
    EXPECT_EQ(notifications_.size(), 1U);
}

TEST_F(SdFacadeTest, ContinuesWhenTheStateMachineRejectsAMessage)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_ErrorHandling",
          "a state machine that rejects every client message",
          "a client requests a service instance and then offers one",
          "both requests are passed on and processing continues");

    StartAndConnect();
    EXPECT_CALL(service_manager_, OnInternalMessage(_)).Times(2).WillRepeatedly(Return(false));

    Send(Request(Opcode::kRequestService));
    Send(Request(Opcode::kOfferService));
}

TEST_F(SdFacadeTest, ContinuesWhenTheStateMachineRejectsSubscribeAndAcknowledgement)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_ErrorHandling",
          "a client that subscribed to an available service instance and offers another one",
          "the state machine rejects the subscribe of the client and the acknowledgement of a remote subscription",
          "both requests are passed on and processing continues");

    StartAndConnect();
    MakeAvailable();
    Send(Request(Opcode::kOfferService));
    EXPECT_CALL(service_manager_, OnInternalMessage(_)).Times(2).WillRepeatedly(Return(false));

    Send(Request(Opcode::kSubscribe));
    FromStateMachine(lgsomeip::SOMEIP_SD_ENTRY::SUBSCRIBE::TYPEID, lgsomeip::SOMEIP_DEFAULT_TTL_ON);
}

TEST_F(SdFacadeTest, ContinuesWhenANotificationCannotBeSent)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_ErrorHandling",
          "a client that requested a service instance and a connection that cannot notify",
          "the state machine reports the instance as offered",
          "the failed notification is contained and the facade keeps processing");

    StartAndConnect();
    Send(Request(Opcode::kRequestService));
    EXPECT_CALL(client_, Notify(_))
        .WillOnce(Return(score::cpp::make_unexpected(score::os::Error::createFromErrno(EPIPE))));

    FromStateMachine(lgsomeip::SOMEIP_SD_ENTRY::OFFERSERVICE::TYPEID, lgsomeip::SOMEIP_DEFAULT_TTL_ON);

    EXPECT_TRUE(notifications_.empty());
}

TEST_F(SdFacadeTest, StartFailsWhenTheServerCannotBeCreated)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_ClientInterface",
          "a server factory that cannot create a server",
          "the SD facade is started",
          "starting reports the error");

    EXPECT_CALL(server_factory_, Create(_, _))
        .WillOnce(Return(::testing::ByMove(score::cpp::pmr::unique_ptr<score::message_passing::IServer>{})));

    EXPECT_FALSE(facade_.Start().has_value());
}

TEST_F(SdFacadeTest, IgnoresConnectionsWithoutClientId)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_InvalidClientMessage",
          "a connection that did not get a client id assigned",
          "it sends a message and a register request and then disconnects",
          "the message is dropped, the request is rejected and the disconnect is not processed");

    StartAndConnect();
    EXPECT_CALL(other_client_, Reply(_)).Times(0);
    const auto message = EncodeToVector(Request(Opcode::kRequestService));
    const auto request = EncodeToVector(Message{});

    EXPECT_TRUE(
        message_(other_client_, score::cpp::span<const std::uint8_t>{message.data(), message.size()}).has_value());
    EXPECT_FALSE(
        request_(other_client_, score::cpp::span<const std::uint8_t>{request.data(), request.size()}).has_value());
    disconnect_(other_client_);

    EXPECT_EQ(loop_.PendingTasks(), 0U);
    EXPECT_TRUE(entries_.empty());
}

TEST_F(SdFacadeTest, DropsMalformedStateMachineMessages)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_ErrorHandling",
          "a client that requested a service instance",
          "the state machine sends a message that is not a SOME/IP-SD message",
          "the message is dropped and the client is not notified");

    StartAndConnect();
    Send(Request(Opcode::kRequestService));
    ASSERT_TRUE(static_cast<bool>(loop_.handler_));

    loop_.handler_(kFirstClientId, std::vector<std::uint8_t>{1U, 2U, 3U});
    loop_.RunAll();

    EXPECT_TRUE(notifications_.empty());
}

TEST_F(SdFacadeTest, OfferOfAnotherInstanceDoesNotSubscribe)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_Subscribe",
          "a client that subscribed to an eventgroup of a service instance which is not available",
          "another instance of the service becomes available",
          "the subscription is not passed to the state machine");

    StartAndConnect();
    Send(Request(Opcode::kSubscribe));
    entries_.clear();

    FromStateMachine(lgsomeip::SOMEIP_SD_ENTRY::OFFERSERVICE::TYPEID, lgsomeip::SOMEIP_DEFAULT_TTL_ON, 0x0001U);

    EXPECT_TRUE(entries_.empty());
}

TEST_F(SdFacadeTest, RepeatedOffersLeaveUnchangedSubscriptionsAlone)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_Subscribe,SomeipSdDaemon.CR_SdDaemon_SubscriptionState",
          "a client subscribed to an eventgroup of an available service instance",
          "the instance is offered again, then stopped twice",
          "the subscription is neither passed on again nor reported as lost more than once");

    StartAndConnect();
    MakeAvailable();
    Send(Request(Opcode::kSubscribe));
    entries_.clear();
    notifications_.clear();

    FromStateMachine(lgsomeip::SOMEIP_SD_ENTRY::OFFERSERVICE::TYPEID, lgsomeip::SOMEIP_DEFAULT_TTL_ON);
    EXPECT_TRUE(entries_.empty());
    FromStateMachine(lgsomeip::SOMEIP_SD_ENTRY::OFFERSERVICE::TYPEID, lgsomeip::SOMEIP_DEFAULT_TTL_OFF);
    FromStateMachine(lgsomeip::SOMEIP_SD_ENTRY::OFFERSERVICE::TYPEID, lgsomeip::SOMEIP_DEFAULT_TTL_OFF);

    EXPECT_TRUE(entries_.empty());
    std::size_t lost_notifications{0U};
    for (const auto& notification : notifications_)
    {
        if (notification.opcode == Opcode::kSubscriptionState)
        {
            ++lost_notifications;
        }
    }
    EXPECT_EQ(lost_notifications, 1U);
}

TEST_F(SdFacadeTest, NotAcknowledgedSubscriptionIsNotified)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_SubscriptionState",
          "a client subscribed to an eventgroup of an available service instance",
          "the state machine reports that the subscription is not acknowledged",
          "the client is notified with flag 0");

    StartAndConnect();
    MakeAvailable();
    Send(Request(Opcode::kSubscribe));
    notifications_.clear();

    FromStateMachine(lgsomeip::SOMEIP_SD_ENTRY::SUBSCRIBEACK::TYPEID, lgsomeip::SOMEIP_DEFAULT_TTL_OFF);

    ASSERT_EQ(notifications_.size(), 1U);
    EXPECT_EQ(notifications_[0].opcode, Opcode::kSubscriptionState);
    EXPECT_EQ(notifications_[0].flag, 0U);
}

TEST_F(SdFacadeTest, StoppedRemoteSubscriptionsAndOtherEntriesAreNotAcknowledged)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RemoteSubscriptionAcceptance",
          "a client offering a service instance",
          "the state machine forwards a stopped remote subscription and an entry of another type",
          "nothing is acknowledged and the client is not notified");

    StartAndConnect();
    Send(Request(Opcode::kOfferService));
    entries_.clear();

    FromStateMachine(lgsomeip::SOMEIP_SD_ENTRY::SUBSCRIBE::TYPEID, lgsomeip::SOMEIP_DEFAULT_TTL_OFF);
    FromStateMachine(lgsomeip::SOMEIP_SD_ENTRY::FINDSERVICE::TYPEID, lgsomeip::SOMEIP_DEFAULT_TTL_ON);

    EXPECT_TRUE(entries_.empty());
    EXPECT_TRUE(notifications_.empty());
}

TEST_F(SdFacadeTest, ReleaseAndUnsubscribeOnlyAffectTheAddressedInstanceAndEventgroup)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_ReleaseService,SomeipSdDaemon.CR_SdDaemon_Unsubscribe",
          "a client with subscriptions to two eventgroups of an available instance and to other instances",
          "it unsubscribes one eventgroup and releases the instance",
          "only the addressed subscriptions are ended and the subscriptions to other instances are kept");

    StartAndConnect();
    MakeAvailable();
    Send(Request(Opcode::kSubscribe));
    Message other_eventgroup = Request(Opcode::kSubscribe);
    other_eventgroup.eventgroup = static_cast<std::uint16_t>(kEventgroup + 1U);
    Send(other_eventgroup);
    Message other_service = Request(Opcode::kSubscribe);
    other_service.service = static_cast<std::uint16_t>(kService + 1U);
    Send(other_service);
    Message other_instance = Request(Opcode::kSubscribe);
    other_instance.instance = 0x0001U;
    Send(other_instance);
    entries_.clear();

    Send(Request(Opcode::kUnsubscribe));
    Send(Request(Opcode::kReleaseService));

    ASSERT_EQ(entries_.size(), 3U);
    EXPECT_EQ(entries_[0].type, lgsomeip::SOMEIP_SD_ENTRY::SUBSCRIBE::TYPEID);
    EXPECT_EQ(entries_[0].eventgroup, kEventgroup);
    EXPECT_EQ(entries_[0].ttl, lgsomeip::SOMEIP_DEFAULT_TTL_OFF);
    EXPECT_EQ(entries_[1].type, lgsomeip::SOMEIP_SD_ENTRY::SUBSCRIBE::TYPEID);
    EXPECT_EQ(entries_[1].eventgroup, kEventgroup + 1U);
    EXPECT_EQ(entries_[1].ttl, lgsomeip::SOMEIP_DEFAULT_TTL_OFF);
    EXPECT_EQ(entries_[2].type, lgsomeip::SOMEIP_SD_ENTRY::FINDSERVICE::TYPEID);
    EXPECT_EQ(entries_[2].ttl, lgsomeip::SOMEIP_DEFAULT_TTL_OFF);

    entries_.clear();
    FromStateMachine(lgsomeip::SOMEIP_SD_ENTRY::OFFERSERVICE::TYPEID, lgsomeip::SOMEIP_DEFAULT_TTL_ON, 0x0001U);

    ASSERT_EQ(entries_.size(), 1U);
    EXPECT_EQ(entries_[0].type, lgsomeip::SOMEIP_SD_ENTRY::SUBSCRIBE::TYPEID);
    EXPECT_EQ(entries_[0].instance, 0x0001U);
    EXPECT_EQ(entries_[0].ttl, lgsomeip::SOMEIP_DEFAULT_TTL_ON);
}

TEST_F(SdFacadeTest, SubscriptionsOfUnavailableInstancesAreOnlyRecorded)
{
    Trace(
        "SomeipSdDaemon.CR_SdDaemon_Subscribe,SomeipSdDaemon.CR_SdDaemon_Unsubscribe,"
        "SomeipSdDaemon.CR_SdDaemon_ReleaseService",
        "a client that subscribes twice to an eventgroup of a service instance which is not available",
        "it unsubscribes, subscribes again and releases the instance",
        "nothing is passed to the state machine except the end of the find service");

    StartAndConnect();

    Send(Request(Opcode::kSubscribe));
    Send(Request(Opcode::kSubscribe));
    Send(Request(Opcode::kUnsubscribe));
    Send(Request(Opcode::kSubscribe));
    EXPECT_TRUE(entries_.empty());
    Send(Request(Opcode::kReleaseService));

    ASSERT_EQ(entries_.size(), 1U);
    EXPECT_EQ(entries_[0].type, lgsomeip::SOMEIP_SD_ENTRY::FINDSERVICE::TYPEID);
    EXPECT_EQ(entries_[0].ttl, lgsomeip::SOMEIP_DEFAULT_TTL_OFF);
}

TEST_F(SdFacadeTest, SubscribingTwiceToAnAvailableInstancePassesTheSubscriptionOnce)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_Subscribe",
          "a client subscribed to an eventgroup of an available service instance",
          "it subscribes to the same eventgroup again",
          "the subscription is not passed to the state machine again");

    StartAndConnect();
    MakeAvailable();
    Send(Request(Opcode::kSubscribe));
    entries_.clear();

    Send(Request(Opcode::kSubscribe));

    EXPECT_TRUE(entries_.empty());
}

TEST_F(SdFacadeTest, DropsNotificationsOfClientsThatDisconnectedMeanwhile)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_ClientDisconnect",
          "a client that requested a service instance, whose offer is queued on the message loop",
          "the client disconnects before the message loop processes the offer",
          "the client is not notified");

    StartAndConnect();
    Send(Request(Opcode::kRequestService));
    notifications_.clear();
    ASSERT_TRUE(static_cast<bool>(loop_.handler_));

    loop_.handler_(
        kFirstClientId,
        StateMachineMessage(lgsomeip::SOMEIP_SD_ENTRY::OFFERSERVICE::TYPEID, lgsomeip::SOMEIP_DEFAULT_TTL_ON));
    disconnect_(client_);
    EXPECT_CALL(client_, Notify(_)).Times(0);
    loop_.RunAll();

    EXPECT_TRUE(notifications_.empty());
}

}  // namespace
}  // namespace score::someip::sd_daemon
