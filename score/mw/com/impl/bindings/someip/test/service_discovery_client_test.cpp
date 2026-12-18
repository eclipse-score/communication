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
#include "score/mw/com/impl/bindings/someip/service_discovery_client.h"

#include "score/mw/com/impl/com_error.h"
#include "score/mw/com/impl/configuration/quality_type.h"
#include "score/mw/com/impl/configuration/service_identifier_type.h"
#include "score/mw/com/impl/configuration/service_instance_deployment.h"
#include "score/mw/com/impl/configuration/service_instance_id.h"
#include "score/mw/com/impl/configuration/service_type_deployment.h"
#include "score/mw/com/impl/configuration/someip_service_instance_deployment.h"
#include "score/mw/com/impl/configuration/someip_service_instance_id.h"
#include "score/mw/com/impl/configuration/someip_service_type_deployment.h"
#include "score/mw/com/impl/enriched_instance_identifier.h"
#include "score/mw/com/impl/find_service_handle.h"
#include "score/mw/com/impl/find_service_handler.h"
#include "score/mw/com/impl/handle_type.h"
#include "score/mw/com/impl/i_service_discovery.h"
#include "score/mw/com/impl/instance_identifier.h"
#include "score/mw/com/impl/instance_specifier.h"

#include "score/message_passing/i_client_connection.h"
#include "score/message_passing/mock/client_connection_mock.h"
#include "score/message_passing/mock/client_factory_mock.h"
#include "score/os/errno.h"
#include "score/someip/sd_control_protocol/sd_control_protocol.h"

#include <score/expected.hpp>
#include <score/memory.hpp>
#include <score/span.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace score::mw::com::impl::someip
{
namespace
{

using score::message_passing::ClientConnectionMock;
using score::message_passing::ClientConnectionMockFacade;
using score::message_passing::ClientFactoryMock;
using score::message_passing::IClientConnection;
using score::someip::sd_control_protocol::Message;
using score::someip::sd_control_protocol::Opcode;
using ::testing::_;
using ::testing::DoDefault;
using ::testing::Eq;
using ::testing::IsEmpty;
using ::testing::NiceMock;

constexpr SomeIpServiceId kServiceId{0x1234U};
constexpr SomeIpServiceInstanceId::InstanceId kInstanceId{3U};
constexpr SomeIpServiceInstanceId::InstanceId kOtherInstanceId{4U};
constexpr std::uint16_t kAnyInstance{0xFFFFU};
constexpr std::uint16_t kOtherServiceId{0x1235U};
constexpr std::uint32_t kMajor{2U};
constexpr std::uint32_t kMinor{0x00010002U};

/// \brief Owns the deployments an InstanceIdentifier refers to.
class Deployment final
{
  public:
    Deployment(ServiceTypeDeployment::BindingInformation type_binding,
               ServiceInstanceDeployment::BindingInformation instance_binding,
               const std::uint32_t major = kMajor)
        : type_deployment_{std::move(type_binding)},
          instance_deployment_{make_ServiceIdentifierType("SomeIpServiceDiscoveryClientTestService", major, kMinor),
                               std::move(instance_binding),
                               QualityType::kASIL_QM,
                               InstanceSpecifier::Create(std::string{"/someip_service_discovery_client_test"}).value()}
    {
    }

    explicit Deployment(const std::optional<SomeIpServiceInstanceId::InstanceId> instance_id,
                        const std::uint32_t major = kMajor)
        : Deployment{SomeIpServiceTypeDeployment{kServiceId},
                     SomeIpServiceInstanceDeployment{instance_id.has_value()
                                                         ? std::optional<SomeIpServiceInstanceId>{instance_id.value()}
                                                         : std::optional<SomeIpServiceInstanceId>{}},
                     major}
    {
    }

    InstanceIdentifier GetInstanceIdentifier() const
    {
        return make_InstanceIdentifier(instance_deployment_, type_deployment_);
    }

    EnrichedInstanceIdentifier GetEnrichedInstanceIdentifier() const
    {
        return EnrichedInstanceIdentifier{GetInstanceIdentifier()};
    }

  private:
    ServiceTypeDeployment type_deployment_;
    ServiceInstanceDeployment instance_deployment_;
};

class SomeIpServiceDiscoveryClientFixture : public ::testing::Test
{
  protected:
    SomeIpServiceDiscoveryClientFixture()
    {
        ON_CALL(client_factory_mock_, Create(_, _)).WillByDefault([this](auto&&...) {
            return MakeConnection();
        });
        ON_CALL(connection_mock_, Start(_, _))
            .WillByDefault([this](IClientConnection::StateCallback state_callback,
                                  IClientConnection::NotifyCallback notify_callback) {
                state_callback_ = std::move(state_callback);
                notify_callback_ = std::move(notify_callback);
                state_callback_(start_state_);
            });
        ON_CALL(connection_mock_, SendWaitReply(_, _))
            .WillByDefault([](score::cpp::span<const std::uint8_t>, score::cpp::span<std::uint8_t> reply) {
                Message message{};
                message.opcode = Opcode::kRegister;
                message.client_id = 7U;
                const auto buffer = score::someip::sd_control_protocol::Encode(message).value();
                std::copy(buffer.cbegin(), buffer.cend(), reply.begin());
                return score::cpp::expected<score::cpp::span<const std::uint8_t>, score::os::Error>{
                    score::cpp::span<const std::uint8_t>{reply.data(), buffer.size()}};
            });
        ON_CALL(connection_mock_, Stop()).WillByDefault([this]() noexcept {
            ++stop_calls_;
            auto state_callback = std::move(state_callback_);
            state_callback(IClientConnection::State::kStopping);
            state_callback(IClientConnection::State::kStopped);
        });
        ON_CALL(connection_mock_, Send(_)).WillByDefault([this](score::cpp::span<const std::uint8_t> data) {
            const auto message = score::someip::sd_control_protocol::Decode(data);
            EXPECT_TRUE(message.has_value());
            if (message.has_value())
            {
                sent_messages_.push_back(message.value());
            }
            return score::cpp::expected_blank<score::os::Error>{};
        });
    }

    score::cpp::pmr::unique_ptr<IClientConnection> MakeConnection()
    {
        return score::cpp::pmr::make_unique<ClientConnectionMockFacade>(score::cpp::pmr::new_delete_resource(),
                                                                        connection_mock_);
    }

    void FailSends()
    {
        ON_CALL(connection_mock_, Send(_)).WillByDefault([](auto&&) {
            return score::cpp::expected_blank<score::os::Error>{
                score::cpp::make_unexpected(score::os::Error::createFromErrno(EINVAL))};
        });
    }

    void NotifyAvailability(const std::uint16_t instance,
                            const bool available,
                            const std::uint16_t service = kServiceId)
    {
        Message message{};
        message.opcode = Opcode::kAvailability;
        message.service = service;
        message.instance = instance;
        message.flag = available ? 1U : 0U;
        const auto buffer = score::someip::sd_control_protocol::Encode(message).value();
        ASSERT_FALSE(notify_callback_.empty());
        notify_callback_(score::cpp::span<const std::uint8_t>{buffer.data(), buffer.size()});
    }

    FindServiceHandler<HandleType> RecordingHandler()
    {
        return [this](ServiceHandleContainer<HandleType> handles, FindServiceHandle) noexcept {
            handler_calls_.push_back(std::move(handles));
        };
    }

    NiceMock<ClientConnectionMock> connection_mock_{};
    NiceMock<ClientFactoryMock> client_factory_mock_{};
    IClientConnection::State start_state_{IClientConnection::State::kReady};
    IClientConnection::StateCallback state_callback_{};
    IClientConnection::NotifyCallback notify_callback_{};
    std::vector<Message> sent_messages_{};
    std::size_t stop_calls_{0U};
    std::vector<ServiceHandleContainer<HandleType>> handler_calls_{};

    Deployment specific_instance_{kInstanceId};
    Deployment any_instance_{std::nullopt};
    const FindServiceHandle first_handle_{make_FindServiceHandle(1U)};
    const FindServiceHandle second_handle_{make_FindServiceHandle(2U)};

    // Declared last, so that it is destroyed before the mocks it uses.
    ServiceDiscoveryClient unit_{client_factory_mock_};
};

// Verifies: REQ-SOMEIP-SD-TBD
TEST_F(SomeIpServiceDiscoveryClientFixture, OfferAndStopOfferAreForwardedToTheDaemon)
{
    // GIVEN a SOME/IP deployment with a specific instance and configured version.
    // WHEN offering and stop offering a SOME/IP instance
    ASSERT_TRUE(unit_.OfferService(specific_instance_.GetInstanceIdentifier()).has_value());
    ASSERT_TRUE(
        unit_
            .StopOfferService(specific_instance_.GetInstanceIdentifier(), IServiceDiscovery::QualityTypeSelector::kBoth)
            .has_value());

    // THEN OfferService and StopOfferService are sent with the configured ids and version
    ASSERT_EQ(sent_messages_.size(), 2U);
    EXPECT_THAT(sent_messages_[0].opcode, Eq(Opcode::kOfferService));
    EXPECT_THAT(sent_messages_[0].service, Eq(kServiceId));
    EXPECT_THAT(sent_messages_[0].instance, Eq(kInstanceId));
    EXPECT_THAT(sent_messages_[0].major, Eq(kMajor));
    EXPECT_THAT(sent_messages_[0].minor, Eq(kMinor));
    EXPECT_THAT(sent_messages_[1].opcode, Eq(Opcode::kStopOfferService));
    EXPECT_THAT(sent_messages_[1].service, Eq(kServiceId));
    EXPECT_THAT(sent_messages_[1].instance, Eq(kInstanceId));
}

// Verifies: REQ-SOMEIP-SD-TBD
TEST_F(SomeIpServiceDiscoveryClientFixture, OfferServiceWithoutInstanceIdIsRejected)
{
    // GIVEN a deployment with no specific instance id.
    // WHEN the instance is offered.
    const auto result = unit_.OfferService(any_instance_.GetInstanceIdentifier());

    // THEN configuration validation rejects it without sending a command.
    ASSERT_FALSE(result.has_value());
    EXPECT_THAT(result.error(), Eq(ComErrc::kInvalidConfiguration));
    EXPECT_TRUE(sent_messages_.empty());
}

// Verifies: REQ-SOMEIP-SD-TBD
TEST_F(SomeIpServiceDiscoveryClientFixture, MajorVersionMustFitIntoEightBit)
{
    // GIVEN deployments at the eight-bit major-version limit and one above it.
    const Deployment max_major{kInstanceId, 255U};
    const Deployment too_large_major{kInstanceId, 256U};

    // WHEN offering both versions and searching for the oversized version.
    ASSERT_TRUE(unit_.OfferService(max_major.GetInstanceIdentifier()).has_value());
    const auto offer_result = unit_.OfferService(too_large_major.GetInstanceIdentifier());
    const auto find_result =
        unit_.StartFindService(first_handle_, RecordingHandler(), too_large_major.GetEnrichedInstanceIdentifier());

    // THEN 255 is sent unchanged, while 256 is rejected by both wrapper operations.
    ASSERT_EQ(sent_messages_.size(), 1U);
    EXPECT_THAT(sent_messages_[0].major, Eq(255U));
    ASSERT_FALSE(offer_result.has_value());
    EXPECT_THAT(offer_result.error(), Eq(ComErrc::kInvalidConfiguration));
    ASSERT_FALSE(find_result.has_value());
    EXPECT_THAT(find_result.error(), Eq(ComErrc::kInvalidConfiguration));
}

// Verifies: REQ-SOMEIP-SD-TBD
TEST_F(SomeIpServiceDiscoveryClientFixture, NonSomeIpDeploymentIsRejected)
{
    // GIVEN deployments without SOME/IP type or instance binding information.
    const Deployment blank{score::cpp::blank{}, score::cpp::blank{}};

    // WHEN offer, stop offer, asynchronous search, and snapshot operations use them.
    const auto offer_result = unit_.OfferService(blank.GetInstanceIdentifier());
    const auto stop_offer_result =
        unit_.StopOfferService(blank.GetInstanceIdentifier(), IServiceDiscovery::QualityTypeSelector::kBoth);
    const auto find_result =
        unit_.StartFindService(first_handle_,
                               RecordingHandler(),
                               EnrichedInstanceIdentifier{blank.GetInstanceIdentifier(),
                                                          ServiceInstanceId{SomeIpServiceInstanceId{kInstanceId}}});
    const auto snapshot_result = unit_.FindService(EnrichedInstanceIdentifier{
        blank.GetInstanceIdentifier(), ServiceInstanceId{SomeIpServiceInstanceId{kInstanceId}}});

    // THEN every operation reports invalid binding information.
    ASSERT_FALSE(offer_result.has_value());
    EXPECT_THAT(offer_result.error(), Eq(ComErrc::kInvalidBindingInformation));
    ASSERT_FALSE(stop_offer_result.has_value());
    EXPECT_THAT(stop_offer_result.error(), Eq(ComErrc::kInvalidBindingInformation));
    ASSERT_FALSE(find_result.has_value());
    EXPECT_THAT(find_result.error(), Eq(ComErrc::kInvalidBindingInformation));
    ASSERT_FALSE(snapshot_result.has_value());
    EXPECT_THAT(snapshot_result.error(), Eq(ComErrc::kInvalidBindingInformation));
}

// Verifies: REQ-SOMEIP-SD-TBD
TEST_F(SomeIpServiceDiscoveryClientFixture, FailedConnectIsReportedAndRetriedOnNextCall)
{
    // GIVEN the connection cannot be created on the first attempt
    EXPECT_CALL(client_factory_mock_, Create(_, _))
        .WillOnce([](auto&&...) {
            return score::cpp::pmr::unique_ptr<IClientConnection>{};
        })
        .WillOnce([this](auto&&...) {
            return MakeConnection();
        });

    // WHEN offering twice
    const auto first_result = unit_.OfferService(specific_instance_.GetInstanceIdentifier());
    const auto second_result = unit_.OfferService(specific_instance_.GetInstanceIdentifier());

    // THEN the first call fails and the second one connects and offers
    ASSERT_FALSE(first_result.has_value());
    EXPECT_THAT(first_result.error(), Eq(ComErrc::kBindingFailure));
    EXPECT_TRUE(second_result.has_value());
    ASSERT_EQ(sent_messages_.size(), 1U);
    EXPECT_THAT(sent_messages_[0].opcode, Eq(Opcode::kOfferService));
}

// Verifies: REQ-SOMEIP-SD-TBD
TEST_F(SomeIpServiceDiscoveryClientFixture, StoppedConnectionIsClosedAndRetriedOnNextCall)
{
    // GIVEN the connection is created exactly twice
    EXPECT_CALL(client_factory_mock_, Create(_, _)).Times(2);

    // WHEN the first connection attempt ends in the stopped state
    start_state_ = IClientConnection::State::kStopped;
    const auto first_result =
        unit_.StartFindService(first_handle_, RecordingHandler(), specific_instance_.GetEnrichedInstanceIdentifier());

    // THEN a binding failure is reported and the already-stopped connection is released
    ASSERT_FALSE(first_result.has_value());
    EXPECT_THAT(first_result.error(), Eq(ComErrc::kBindingFailure));
    EXPECT_THAT(stop_calls_, Eq(0U));
    EXPECT_TRUE(sent_messages_.empty());

    // WHEN the daemon becomes ready, THEN the retry connects and further calls reuse the connection
    start_state_ = IClientConnection::State::kReady;
    EXPECT_TRUE(
        unit_.StartFindService(first_handle_, RecordingHandler(), specific_instance_.GetEnrichedInstanceIdentifier())
            .has_value());
    EXPECT_TRUE(unit_.OfferService(specific_instance_.GetInstanceIdentifier()).has_value());
    ASSERT_EQ(sent_messages_.size(), 2U);
    EXPECT_THAT(sent_messages_[0].opcode, Eq(Opcode::kRequestService));
    EXPECT_THAT(sent_messages_[1].opcode, Eq(Opcode::kOfferService));
}

// Verifies: REQ-SOMEIP-SD-TBD, ASIL QM.
TEST_F(SomeIpServiceDiscoveryClientFixture, UnexpectedStoppedStateAllowsReconnectOnNextOperation)
{
    // GIVEN a successful offer on the first of exactly two connections.
    EXPECT_CALL(client_factory_mock_, Create(_, _)).Times(2);

    ASSERT_TRUE(unit_.OfferService(specific_instance_.GetInstanceIdentifier()).has_value());
    ASSERT_THAT(sent_messages_.size(), Eq(1U));
    EXPECT_THAT(sent_messages_[0].opcode, Eq(Opcode::kOfferService));

    // WHEN the established connection unexpectedly stops and another offer is made.
    state_callback_(IClientConnection::State::kStopped);
    EXPECT_TRUE(unit_.OfferService(specific_instance_.GetInstanceIdentifier()).has_value());

    // THEN the wrapper reconnects and sends the second offer.
    ASSERT_THAT(sent_messages_.size(), Eq(2U));
    EXPECT_THAT(sent_messages_[1].opcode, Eq(Opcode::kOfferService));
}

// Verifies: REQ-SOMEIP-SD-TBD
TEST_F(SomeIpServiceDiscoveryClientFixture, FailedRegistrationClosesTheConnectionAndIsRetried)
{
    // GIVEN the register round-trip fails first with an error and then with an unexpected reply
    EXPECT_CALL(client_factory_mock_, Create(_, _)).Times(3);
    EXPECT_CALL(connection_mock_, SendWaitReply(_, _))
        .WillOnce([](auto&&...) {
            return score::cpp::expected<score::cpp::span<const std::uint8_t>, score::os::Error>{
                score::cpp::make_unexpected(score::os::Error::createFromErrno(EPIPE))};
        })
        .WillOnce([](score::cpp::span<const std::uint8_t>, score::cpp::span<std::uint8_t> reply) {
            Message message{};
            message.opcode = Opcode::kAvailability;
            const auto buffer = score::someip::sd_control_protocol::Encode(message).value();
            std::copy(buffer.cbegin(), buffer.cend(), reply.begin());
            return score::cpp::expected<score::cpp::span<const std::uint8_t>, score::os::Error>{
                score::cpp::span<const std::uint8_t>{reply.data(), buffer.size()}};
        })
        .WillRepeatedly(DoDefault());

    // WHEN offering repeatedly
    const auto first_result = unit_.OfferService(specific_instance_.GetInstanceIdentifier());
    EXPECT_THAT(stop_calls_, Eq(1U));
    const auto second_result = unit_.OfferService(specific_instance_.GetInstanceIdentifier());
    EXPECT_THAT(stop_calls_, Eq(2U));
    const auto third_result = unit_.OfferService(specific_instance_.GetInstanceIdentifier());
    const auto fourth_result = unit_.OfferService(specific_instance_.GetInstanceIdentifier());

    // THEN both failed attempts are reported and closed, and the third attempt connects once for good
    ASSERT_FALSE(first_result.has_value());
    EXPECT_THAT(first_result.error(), Eq(ComErrc::kBindingFailure));
    ASSERT_FALSE(second_result.has_value());
    EXPECT_THAT(second_result.error(), Eq(ComErrc::kBindingFailure));
    EXPECT_TRUE(third_result.has_value());
    EXPECT_TRUE(fourth_result.has_value());
    EXPECT_THAT(stop_calls_, Eq(2U));
    EXPECT_THAT(sent_messages_.size(), Eq(2U));
}

// Verifies: REQ-SOMEIP-SD-TBD
TEST_F(SomeIpServiceDiscoveryClientFixture, SendFailureIsReportedAsBindingFailure)
{
    // GIVEN an active search followed by transport send failures.
    ASSERT_TRUE(
        unit_.StartFindService(first_handle_, RecordingHandler(), specific_instance_.GetEnrichedInstanceIdentifier())
            .has_value());
    FailSends();

    // WHEN offer, stop offer, a new search, and stop search attempt to send.
    const auto offer_result = unit_.OfferService(specific_instance_.GetInstanceIdentifier());
    const auto stop_offer_result = unit_.StopOfferService(specific_instance_.GetInstanceIdentifier(),
                                                          IServiceDiscovery::QualityTypeSelector::kBoth);
    const auto find_result =
        unit_.StartFindService(second_handle_, RecordingHandler(), any_instance_.GetEnrichedInstanceIdentifier());
    const auto stop_find_result = unit_.StopFindService(first_handle_);

    // THEN all four errors map to binding failure.
    ASSERT_FALSE(offer_result.has_value());
    EXPECT_THAT(offer_result.error(), Eq(ComErrc::kBindingFailure));
    ASSERT_FALSE(stop_offer_result.has_value());
    EXPECT_THAT(stop_offer_result.error(), Eq(ComErrc::kBindingFailure));
    ASSERT_FALSE(find_result.has_value());
    EXPECT_THAT(find_result.error(), Eq(ComErrc::kBindingFailure));
    ASSERT_FALSE(stop_find_result.has_value());
    EXPECT_THAT(stop_find_result.error(), Eq(ComErrc::kBindingFailure));

    // THEN neither removed nor failed searches receive later availability.
    NotifyAvailability(kInstanceId, true);
    EXPECT_TRUE(handler_calls_.empty());
}

// Verifies: REQ-SOMEIP-SD-TBD
TEST_F(SomeIpServiceDiscoveryClientFixture, AnyInstanceSearchReportsAvailabilityChanges)
{
    // GIVEN a deployment searching for any instance of the service.
    // WHEN searching for any instance
    ASSERT_TRUE(unit_.StartFindService(first_handle_, RecordingHandler(), any_instance_.GetEnrichedInstanceIdentifier())
                    .has_value());

    // THEN RequestService is sent with the any-instance wildcard and the version
    ASSERT_EQ(sent_messages_.size(), 1U);
    EXPECT_THAT(sent_messages_[0].opcode, Eq(Opcode::kRequestService));
    EXPECT_THAT(sent_messages_[0].service, Eq(kServiceId));
    EXPECT_THAT(sent_messages_[0].instance, Eq(kAnyInstance));
    EXPECT_THAT(sent_messages_[0].major, Eq(kMajor));
    EXPECT_THAT(sent_messages_[0].minor, Eq(kMinor));
    EXPECT_TRUE(handler_calls_.empty());

    // WHEN the daemon reports the instance available (twice) and then unavailable
    NotifyAvailability(kInstanceId, true);
    NotifyAvailability(kInstanceId, true);
    NotifyAvailability(kInstanceId, false);

    // THEN the handler is called once per change
    ASSERT_EQ(handler_calls_.size(), 2U);
    ASSERT_EQ(handler_calls_[0].size(), 1U);
    EXPECT_THAT(handler_calls_[0][0].GetInstanceId(), Eq(ServiceInstanceId{SomeIpServiceInstanceId{kInstanceId}}));
    EXPECT_TRUE(handler_calls_[1].empty());
}

// Verifies: REQ-SOMEIP-SD-TBD
TEST_F(SomeIpServiceDiscoveryClientFixture, SpecificSearchIgnoresOtherInstances)
{
    // GIVEN a search restricted to one specific instance.
    ASSERT_TRUE(
        unit_.StartFindService(first_handle_, RecordingHandler(), specific_instance_.GetEnrichedInstanceIdentifier())
            .has_value());
    ASSERT_EQ(sent_messages_.size(), 1U);
    EXPECT_THAT(sent_messages_[0].instance, Eq(kInstanceId));

    // WHEN another instance of the same service becomes available.
    NotifyAvailability(kOtherInstanceId, true);

    // THEN it reaches neither the handler nor the cache used by a later search and snapshot.
    EXPECT_TRUE(handler_calls_.empty());

    // And the unsearched instance is not cached for a later search
    const Deployment other_instance{kOtherInstanceId};
    ASSERT_TRUE(
        unit_.StartFindService(second_handle_, RecordingHandler(), other_instance.GetEnrichedInstanceIdentifier())
            .has_value());
    EXPECT_TRUE(handler_calls_.empty());
    const auto snapshot = unit_.FindService(other_instance.GetEnrichedInstanceIdentifier());
    ASSERT_TRUE(snapshot.has_value());
    EXPECT_TRUE(snapshot.value().empty());
}

// Verifies: REQ-SOMEIP-SD-TBD
TEST_F(SomeIpServiceDiscoveryClientFixture, OtherServiceIsIgnored)
{
    // GIVEN an any-instance search for one service.
    ASSERT_TRUE(unit_.StartFindService(first_handle_, RecordingHandler(), any_instance_.GetEnrichedInstanceIdentifier())
                    .has_value());

    // WHEN the same instance id is reported for another service.
    NotifyAvailability(kInstanceId, true, kOtherServiceId);

    // THEN neither the handler nor the searched service snapshot sees it.
    EXPECT_TRUE(handler_calls_.empty());
    const auto snapshot = unit_.FindService(any_instance_.GetEnrichedInstanceIdentifier());
    ASSERT_TRUE(snapshot.has_value());
    EXPECT_TRUE(snapshot.value().empty());
}

// Verifies: REQ-SOMEIP-SD-TBD
TEST_F(SomeIpServiceDiscoveryClientFixture, WildcardAvailabilityIsIgnored)
{
    // GIVEN an any-instance search.
    ASSERT_TRUE(unit_.StartFindService(first_handle_, RecordingHandler(), any_instance_.GetEnrichedInstanceIdentifier())
                    .has_value());

    // WHEN availability names the reserved wildcard rather than a concrete instance.
    NotifyAvailability(kAnyInstance, true);

    // THEN the handler and snapshot remain empty.
    EXPECT_TRUE(handler_calls_.empty());
    const auto snapshot = unit_.FindService(any_instance_.GetEnrichedInstanceIdentifier());
    ASSERT_TRUE(snapshot.has_value());
    EXPECT_TRUE(snapshot.value().empty());
}

// Verifies: REQ-SOMEIP-SD-TBD
TEST_F(SomeIpServiceDiscoveryClientFixture, WildcardInstanceIdIsRejected)
{
    // GIVEN a deployment explicitly containing the reserved wildcard instance id.
    const Deployment wildcard{kAnyInstance};

    // WHEN offer, stop offer, search, and snapshot validate that deployment.
    const auto offer_result = unit_.OfferService(wildcard.GetInstanceIdentifier());
    const auto stop_offer_result =
        unit_.StopOfferService(wildcard.GetInstanceIdentifier(), IServiceDiscovery::QualityTypeSelector::kBoth);
    const auto find_result =
        unit_.StartFindService(first_handle_, RecordingHandler(), wildcard.GetEnrichedInstanceIdentifier());
    const auto snapshot_result = unit_.FindService(wildcard.GetEnrichedInstanceIdentifier());

    // THEN all reject the invalid configuration without sending commands.
    ASSERT_FALSE(offer_result.has_value());
    EXPECT_THAT(offer_result.error(), Eq(ComErrc::kInvalidConfiguration));
    ASSERT_FALSE(stop_offer_result.has_value());
    EXPECT_THAT(stop_offer_result.error(), Eq(ComErrc::kInvalidConfiguration));
    ASSERT_FALSE(find_result.has_value());
    EXPECT_THAT(find_result.error(), Eq(ComErrc::kInvalidConfiguration));
    ASSERT_FALSE(snapshot_result.has_value());
    EXPECT_THAT(snapshot_result.error(), Eq(ComErrc::kInvalidConfiguration));
    EXPECT_TRUE(sent_messages_.empty());
}

// Verifies: REQ-SOMEIP-SD-TBD
TEST_F(SomeIpServiceDiscoveryClientFixture, NonSomeIpSearchedInstanceIdIsRejected)
{
    // GIVEN a SOME/IP deployment enriched with a non-SOME/IP searched instance id.
    const EnrichedInstanceIdentifier non_someip_instance{any_instance_.GetInstanceIdentifier(),
                                                         ServiceInstanceId{score::cpp::blank{}}};

    // WHEN asynchronous search and snapshot use that identifier.
    const auto find_result = unit_.StartFindService(first_handle_, RecordingHandler(), non_someip_instance);
    const auto snapshot_result = unit_.FindService(non_someip_instance);

    // THEN both report invalid binding information without sending commands.
    ASSERT_FALSE(find_result.has_value());
    EXPECT_THAT(find_result.error(), Eq(ComErrc::kInvalidBindingInformation));
    ASSERT_FALSE(snapshot_result.has_value());
    EXPECT_THAT(snapshot_result.error(), Eq(ComErrc::kInvalidBindingInformation));
    EXPECT_TRUE(sent_messages_.empty());
}

// Verifies: REQ-SOMEIP-SD-TBD
TEST_F(SomeIpServiceDiscoveryClientFixture, AlreadyAvailableInstanceIsReportedImmediatelyAndBySnapshot)
{
    // GIVEN no instance is available yet
    const auto empty_snapshot = unit_.FindService(specific_instance_.GetEnrichedInstanceIdentifier());
    ASSERT_TRUE(empty_snapshot.has_value());
    EXPECT_TRUE(empty_snapshot.value().empty());

    // GIVEN an instance became available for an ongoing search
    ASSERT_TRUE(unit_.StartFindService(first_handle_, RecordingHandler(), any_instance_.GetEnrichedInstanceIdentifier())
                    .has_value());
    NotifyAvailability(kInstanceId, true);
    handler_calls_.clear();

    // WHEN starting a second search for it
    ASSERT_TRUE(
        unit_.StartFindService(second_handle_, RecordingHandler(), specific_instance_.GetEnrichedInstanceIdentifier())
            .has_value());

    // THEN its handler is called immediately with the available instance
    ASSERT_EQ(handler_calls_.size(), 1U);
    ASSERT_EQ(handler_calls_[0].size(), 1U);
    EXPECT_THAT(handler_calls_[0][0].GetInstanceId(), Eq(ServiceInstanceId{SomeIpServiceInstanceId{kInstanceId}}));

    // And FindService returns the same snapshot
    const auto snapshot = unit_.FindService(specific_instance_.GetEnrichedInstanceIdentifier());
    ASSERT_TRUE(snapshot.has_value());
    ASSERT_EQ(snapshot.value().size(), 1U);
    EXPECT_THAT(snapshot.value()[0].GetInstanceId(), Eq(ServiceInstanceId{SomeIpServiceInstanceId{kInstanceId}}));
}

// Verifies: REQ-SOMEIP-SD-TBD
TEST_F(SomeIpServiceDiscoveryClientFixture, ServiceIsReleasedWhenTheLastSearchForItStops)
{
    // GIVEN two wrapper searches for the same service instance.
    // WHEN both searches start.
    ASSERT_TRUE(
        unit_.StartFindService(first_handle_, RecordingHandler(), specific_instance_.GetEnrichedInstanceIdentifier())
            .has_value());
    ASSERT_TRUE(
        unit_.StartFindService(second_handle_, RecordingHandler(), specific_instance_.GetEnrichedInstanceIdentifier())
            .has_value());

    // THEN the service instance is requested only once
    ASSERT_EQ(sent_messages_.size(), 1U);
    EXPECT_THAT(sent_messages_[0].opcode, Eq(Opcode::kRequestService));
    sent_messages_.clear();

    // WHEN stopping the first search, THEN nothing is released
    ASSERT_TRUE(unit_.StopFindService(first_handle_).has_value());
    EXPECT_TRUE(sent_messages_.empty());

    // WHEN stopping the second search, THEN the service instance is released
    ASSERT_TRUE(unit_.StopFindService(second_handle_).has_value());
    ASSERT_EQ(sent_messages_.size(), 1U);
    EXPECT_THAT(sent_messages_[0].opcode, Eq(Opcode::kReleaseService));
    EXPECT_THAT(sent_messages_[0].service, Eq(kServiceId));
    EXPECT_THAT(sent_messages_[0].instance, Eq(kInstanceId));
}

// Verifies: REQ-SOMEIP-SD-TBD
TEST_F(SomeIpServiceDiscoveryClientFixture, SpecificAndAnyInstanceSearchesAreReleasedSeparately)
{
    // GIVEN a specific and an any-instance search for the same service, which both see the instance
    ASSERT_TRUE(
        unit_.StartFindService(first_handle_, RecordingHandler(), specific_instance_.GetEnrichedInstanceIdentifier())
            .has_value());
    ASSERT_TRUE(
        unit_.StartFindService(second_handle_, RecordingHandler(), any_instance_.GetEnrichedInstanceIdentifier())
            .has_value());
    ASSERT_EQ(sent_messages_.size(), 2U);
    NotifyAvailability(kInstanceId, true);
    sent_messages_.clear();

    // WHEN stopping the specific search, THEN only the specific instance is released and still found by the other
    ASSERT_TRUE(unit_.StopFindService(first_handle_).has_value());
    ASSERT_EQ(sent_messages_.size(), 1U);
    EXPECT_THAT(sent_messages_[0].opcode, Eq(Opcode::kReleaseService));
    EXPECT_THAT(sent_messages_[0].service, Eq(kServiceId));
    EXPECT_THAT(sent_messages_[0].instance, Eq(kInstanceId));
    const auto snapshot = unit_.FindService(any_instance_.GetEnrichedInstanceIdentifier());
    ASSERT_TRUE(snapshot.has_value());
    EXPECT_THAT(snapshot.value().size(), Eq(1U));

    // WHEN stopping the any-instance search, THEN the wildcard is released
    ASSERT_TRUE(unit_.StopFindService(second_handle_).has_value());
    ASSERT_EQ(sent_messages_.size(), 2U);
    EXPECT_THAT(sent_messages_[1].opcode, Eq(Opcode::kReleaseService));
    EXPECT_THAT(sent_messages_[1].service, Eq(kServiceId));
    EXPECT_THAT(sent_messages_[1].instance, Eq(kAnyInstance));
}

// Verifies: REQ-SOMEIP-SD-TBD
TEST_F(SomeIpServiceDiscoveryClientFixture, AvailabilityIsForgottenWhenTheLastSearchStops)
{
    // GIVEN an active wildcard search with cached availability.
    ASSERT_TRUE(unit_.StartFindService(first_handle_, RecordingHandler(), any_instance_.GetEnrichedInstanceIdentifier())
                    .has_value());
    NotifyAvailability(kInstanceId, true);

    // WHEN the last search stops.
    ASSERT_TRUE(unit_.StopFindService(first_handle_).has_value());

    // THEN the snapshot no longer contains the previously cached instance.
    const auto snapshot = unit_.FindService(any_instance_.GetEnrichedInstanceIdentifier());
    ASSERT_TRUE(snapshot.has_value());
    EXPECT_TRUE(snapshot.value().empty());
}

// Verifies: REQ-SOMEIP-SD-TBD
TEST_F(SomeIpServiceDiscoveryClientFixture, AvailabilityStillInFlightAfterReleaseIsDropped)
{
    // GIVEN a search that has been stopped, i.e. its service instance has been released
    ASSERT_TRUE(unit_.StartFindService(first_handle_, RecordingHandler(), any_instance_.GetEnrichedInstanceIdentifier())
                    .has_value());
    ASSERT_TRUE(unit_.StopFindService(first_handle_).has_value());
    ASSERT_THAT(sent_messages_.back().opcode, Eq(Opcode::kReleaseService));

    // WHEN an availability notification sent by the daemon before processing the release arrives afterwards
    NotifyAvailability(kInstanceId, true);

    // THEN it is not cached, so a new search does not see the stale availability
    const auto snapshot = unit_.FindService(any_instance_.GetEnrichedInstanceIdentifier());
    ASSERT_TRUE(snapshot.has_value());
    EXPECT_THAT(snapshot.value(), IsEmpty());
    ASSERT_TRUE(
        unit_.StartFindService(second_handle_, RecordingHandler(), any_instance_.GetEnrichedInstanceIdentifier())
            .has_value());
    EXPECT_THAT(handler_calls_, IsEmpty());
}

// Verifies: REQ-SOMEIP-SD-TBD
TEST_F(SomeIpServiceDiscoveryClientFixture, SearchesForDifferentServicesWithTheSameInstanceAreRequestedSeparately)
{
    // GIVEN deployments for different services sharing one instance id.
    const Deployment other_service{SomeIpServiceTypeDeployment{kOtherServiceId},
                                   SomeIpServiceInstanceDeployment{SomeIpServiceInstanceId{kInstanceId}}};
    // WHEN both services are searched.
    ASSERT_TRUE(
        unit_.StartFindService(first_handle_, RecordingHandler(), specific_instance_.GetEnrichedInstanceIdentifier())
            .has_value());
    ASSERT_TRUE(
        unit_.StartFindService(second_handle_, RecordingHandler(), other_service.GetEnrichedInstanceIdentifier())
            .has_value());

    // THEN each service has its own request.
    ASSERT_EQ(sent_messages_.size(), 2U);
    EXPECT_THAT(sent_messages_[0].service, Eq(kServiceId));
    EXPECT_THAT(sent_messages_[1].opcode, Eq(Opcode::kRequestService));
    EXPECT_THAT(sent_messages_[1].service, Eq(kOtherServiceId));
    sent_messages_.clear();

    // WHEN the first service search stops, THEN only that service is released.
    ASSERT_TRUE(unit_.StopFindService(first_handle_).has_value());
    ASSERT_EQ(sent_messages_.size(), 1U);
    EXPECT_THAT(sent_messages_[0].opcode, Eq(Opcode::kReleaseService));
    EXPECT_THAT(sent_messages_[0].service, Eq(kServiceId));
}

// Verifies: REQ-SOMEIP-SD-TBD
TEST_F(SomeIpServiceDiscoveryClientFixture, SearchWithAnotherVersionSharesTheFirstRequest)
{
    // GIVEN a search, WHEN the same service instance is searched with another major version
    const Deployment other_major{kInstanceId, kMajor + 1U};
    ASSERT_TRUE(
        unit_.StartFindService(first_handle_, RecordingHandler(), specific_instance_.GetEnrichedInstanceIdentifier())
            .has_value());
    ASSERT_TRUE(unit_.StartFindService(second_handle_, RecordingHandler(), other_major.GetEnrichedInstanceIdentifier())
                    .has_value());

    // THEN only the first version is requested, as release and availability carry no version
    ASSERT_EQ(sent_messages_.size(), 1U);
    EXPECT_THAT(sent_messages_[0].opcode, Eq(Opcode::kRequestService));
    EXPECT_THAT(sent_messages_[0].major, Eq(kMajor));
    sent_messages_.clear();

    // And the service instance is released only when both searches stopped
    ASSERT_TRUE(unit_.StopFindService(first_handle_).has_value());
    EXPECT_THAT(sent_messages_, IsEmpty());
    ASSERT_TRUE(unit_.StopFindService(second_handle_).has_value());
    ASSERT_EQ(sent_messages_.size(), 1U);
    EXPECT_THAT(sent_messages_[0].opcode, Eq(Opcode::kReleaseService));
}

// Verifies: REQ-SOMEIP-SD-TBD
TEST_F(SomeIpServiceDiscoveryClientFixture, SearchStoppedByAnotherHandlerIsNotCalled)
{
    // GIVEN two searches for the same instance whose handlers each stop the other search
    std::size_t handler_call_count{0U};
    const auto stop_other = [this, &handler_call_count](const FindServiceHandle other) {
        return
            [this, &handler_call_count, other](const ServiceHandleContainer<HandleType>&, FindServiceHandle) noexcept {
                ++handler_call_count;
                EXPECT_TRUE(unit_.StopFindService(other).has_value());
            };
    };
    ASSERT_TRUE(unit_
                    .StartFindService(
                        first_handle_, stop_other(second_handle_), specific_instance_.GetEnrichedInstanceIdentifier())
                    .has_value());
    ASSERT_TRUE(unit_
                    .StartFindService(
                        second_handle_, stop_other(first_handle_), specific_instance_.GetEnrichedInstanceIdentifier())
                    .has_value());

    // WHEN the instance becomes available
    NotifyAvailability(kInstanceId, true);

    // THEN only the first called handler runs, as it stopped the other search
    EXPECT_THAT(handler_call_count, Eq(1U));
}

// Verifies: REQ-SOMEIP-SD-TBD
TEST_F(SomeIpServiceDiscoveryClientFixture, StopFindServiceWithUnknownHandleSucceedsWithoutRelease)
{
    // GIVEN no search has registered this handle.
    // WHEN stopping the unknown handle.
    EXPECT_TRUE(unit_.StopFindService(first_handle_).has_value());
    // THEN stopping is idempotent and sends no release.
    EXPECT_TRUE(sent_messages_.empty());
}

// Verifies: REQ-SOMEIP-SD-TBD
TEST_F(SomeIpServiceDiscoveryClientFixture, DuplicateFindServiceHandleIsRejected)
{
    // GIVEN a specific-instance search using the first handle.
    ASSERT_TRUE(
        unit_.StartFindService(first_handle_, RecordingHandler(), specific_instance_.GetEnrichedInstanceIdentifier())
            .has_value());

    // WHEN a wildcard search tries to reuse the active handle.
    const auto result =
        unit_.StartFindService(first_handle_, RecordingHandler(), any_instance_.GetEnrichedInstanceIdentifier());

    // THEN the wrapper reports binding failure and sends no second request.
    ASSERT_FALSE(result.has_value());
    EXPECT_THAT(result.error(), Eq(ComErrc::kBindingFailure));
    EXPECT_THAT(sent_messages_.size(), Eq(1U));
}

// Verifies: REQ-SOMEIP-SD-TBD
TEST_F(SomeIpServiceDiscoveryClientFixture, StopFindServiceFromWithinTheHandler)
{
    // GIVEN a handler which stops its own search
    std::size_t handler_call_count{0U};
    Result<void> stop_result{};
    ASSERT_TRUE(unit_
                    .StartFindService(
                        first_handle_,
                        [this, &handler_call_count, &stop_result](const ServiceHandleContainer<HandleType>&,
                                                                  FindServiceHandle handle) noexcept {
                            ++handler_call_count;
                            stop_result = unit_.StopFindService(handle);
                        },
                        specific_instance_.GetEnrichedInstanceIdentifier())
                    .has_value());

    // WHEN the availability changes twice
    NotifyAvailability(kInstanceId, true);
    NotifyAvailability(kInstanceId, false);

    // THEN the handler is called once, stops the search without deadlock and the service is released
    EXPECT_THAT(handler_call_count, Eq(1U));
    EXPECT_TRUE(stop_result.has_value());
    ASSERT_EQ(sent_messages_.size(), 2U);
    EXPECT_THAT(sent_messages_[1].opcode, Eq(Opcode::kReleaseService));
}

}  // namespace
}  // namespace score::mw::com::impl::someip
