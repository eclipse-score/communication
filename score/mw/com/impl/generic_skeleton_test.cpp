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
#include "score/mw/com/impl/generic_skeleton.h"

#include "score/mw/com/impl/bindings/mock_binding/skeleton.h"
#include "score/mw/com/impl/com_error.h"
#include "score/mw/com/impl/configuration/service_identifier_type.h"
#include "score/mw/com/impl/configuration/service_instance_deployment.h"
#include "score/mw/com/impl/configuration/service_type_deployment.h"
#if defined(SCORE_MW_COM_SOMEIP_BINDING_ENABLED)
#include "score/mw/com/impl/configuration/someip_service_instance_deployment.h"
#include "score/mw/com/impl/configuration/someip_service_type_deployment.h"
#endif
#include "score/mw/com/impl/i_binding_runtime.h"
#include "score/mw/com/impl/mocking/skeleton_base_mock.h"
#include "score/mw/com/impl/runtime_mock.h"
#include "score/mw/com/impl/service_discovery_client_mock.h"
#include "score/mw/com/impl/service_discovery_mock.h"
#include "score/mw/com/impl/test/binding_factory_resources.h"
#include "score/mw/com/impl/test/dummy_instance_identifier_builder.h"
#include "score/mw/com/impl/test/runtime_mock_guard.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace score::mw::com::impl
{
namespace
{

using ::testing::_;
using ::testing::AllOf;
using ::testing::ByMove;
using ::testing::Field;
using ::testing::Invoke;
using ::testing::Mock;
using ::testing::NiceMock;
using ::testing::Property;
using ::testing::Return;
using ::testing::ReturnRef;

// --- Helper Mocks ---
class IBindingRuntimeMock : public IBindingRuntime
{
  public:
    MOCK_METHOD(IServiceDiscoveryClient&, GetServiceDiscoveryClient, (), (ref(&), noexcept, override));
    MOCK_METHOD(BindingType, GetBindingType, (), (const, noexcept, override));
    MOCK_METHOD(tracing::IBindingTracingRuntime*, GetTracingRuntime, (), (noexcept, override));
};

class GenericSkeletonTest : public ::testing::Test
{
  public:
    GenericSkeletonTest()
    {
        SkeletonEventBindingFactory::InjectMockBinding(&skeleton_event_binding_factory_mock_);

        ON_CALL(runtime_mock_guard_.runtime_mock_, GetBindingRuntime(BindingType::kLoLa))
            .WillByDefault(Return(&binding_runtime_mock_));
        ON_CALL(runtime_mock_guard_.runtime_mock_, GetServiceDiscovery())
            .WillByDefault(ReturnRef(service_discovery_mock_));
        ON_CALL(binding_runtime_mock_, GetBindingType()).WillByDefault(Return(BindingType::kLoLa));
        ON_CALL(binding_runtime_mock_, GetServiceDiscoveryClient())
            .WillByDefault(ReturnRef(service_discovery_client_mock_));

        ON_CALL(skeleton_binding_factory_mock_guard_.factory_mock_, Create(_))
            .WillByDefault(Invoke([this](const auto&) {
                auto mock = std::make_unique<NiceMock<mock_binding::Skeleton>>();
                this->skeleton_binding_mock_ = mock.get();
                ON_CALL(*mock, PrepareOffer(_, _, _)).WillByDefault(Return(score::Result<void>{}));
                return mock;
            }));
    }

    ~GenericSkeletonTest() override
    {
        SkeletonEventBindingFactory::InjectMockBinding(nullptr);
    }

    RuntimeMockGuard runtime_mock_guard_{};
    SkeletonBindingFactoryMockGuard skeleton_binding_factory_mock_guard_{};
    NiceMock<SkeletonEventBindingFactoryMock> skeleton_event_binding_factory_mock_{};

    NiceMock<IBindingRuntimeMock> binding_runtime_mock_{};
    NiceMock<ServiceDiscoveryMock> service_discovery_mock_{};
    NiceMock<ServiceDiscoveryClientMock> service_discovery_client_mock_{};

    mock_binding::Skeleton* skeleton_binding_mock_{nullptr};

    DummyInstanceIdentifierBuilder dummy_instance_identifier_builder_{};
};

TEST_F(GenericSkeletonTest, CreateWithInstanceSpecifierResolvesIdentifier)
{
    RecordProperty("Description", "Checks that GenericSkeleton resolves the InstanceSpecifier.");
    RecordProperty("TestType", "Requirements-based test");

    // Given a valid string specifier
    auto instance_specifier = InstanceSpecifier::Create(std::string("path/to/my/service")).value();
    auto expected_identifier = dummy_instance_identifier_builder_.CreateValidLolaInstanceIdentifier();

    // Expect the Runtime to be asked to resolve it
    EXPECT_CALL(runtime_mock_guard_.runtime_mock_, resolve(instance_specifier))
        .WillOnce(Return(std::vector<InstanceIdentifier>{expected_identifier}));

    // When creating the skeleton
    GenericSkeletonServiceElementInfo params;
    auto result = GenericSkeleton::Create(instance_specifier, params);

    // Then creation succeeds
    ASSERT_TRUE(result.has_value());
}

TEST_F(GenericSkeletonTest, CreateWithUnresolvedInstanceSpecifierFails)
{
    RecordProperty(
        "Description",
        "Checks that GenericSkeleton returns kInstanceIDCouldNotBeResolved when InstanceSpecifier cannot be resolved.");
    RecordProperty("TestType", "Requirements-based test");

    // Given a valid string specifier
    auto instance_specifier = InstanceSpecifier::Create(std::string("path/to/unknown/service")).value();

    // Expect the Runtime to attempt to resolve it, but simulate failure by returning an empty vector
    EXPECT_CALL(runtime_mock_guard_.runtime_mock_, resolve(instance_specifier))
        .WillOnce(Return(std::vector<InstanceIdentifier>{}));

    // When creating the skeleton
    GenericSkeletonServiceElementInfo params;
    auto result = GenericSkeleton::Create(instance_specifier, params);

    // Then creation fails with the expected error
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ComErrc::kInstanceIDCouldNotBeResolved);
}

TEST_F(GenericSkeletonTest, CreateFailsIfEventBindingCannotBeCreated)
{
    RecordProperty("Description",
                   "Checks that creation fails if the SkeletonEventBindingFactory returns an error for any event.");
    RecordProperty("TestType", "Requirements-based test");

    // 1. Given an identifier and configuration with one valid event
    auto identifier = dummy_instance_identifier_builder_.CreateValidLolaInstanceIdentifierWithEvent();
    const std::string event_name = "test_event";

    std::vector<EventInfo> event_storage;
    event_storage.push_back({event_name, {16, 8}});

    GenericSkeletonServiceElementInfo params;
    params.events = event_storage;

    // 2. Expect the Event Binding Factory to be called, but force it to FAIL
    // We simulate an internal failure by returning a nullptr
    EXPECT_CALL(skeleton_event_binding_factory_mock_, Create(identifier, _, event_name, _))
        .WillOnce(Return(std::unique_ptr<SkeletonEventBinding>(nullptr)));

    // 3. When creating the skeleton
    auto result = GenericSkeleton::Create(identifier, params);

    // 4. Then creation fails and correctly propagates the kBindingFailure error
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ComErrc::kBindingFailure);
}

TEST_F(GenericSkeletonTest, CreateWithEventsInitializesEventBindings)
{
    RecordProperty("Description", "Checks that GenericSkeleton creates bindings for configured events.");
    RecordProperty("TestType", "Requirements-based test");

    // Given configuration for one event
    auto identifier = dummy_instance_identifier_builder_.CreateValidLolaInstanceIdentifierWithEvent();
    const std::string event_name = "test_event";
    const DataTypeMetaInfo meta_info{16, 8};

    std::vector<EventInfo> event_storage;
    event_storage.push_back({event_name, meta_info});

    GenericSkeletonServiceElementInfo params;
    params.events = event_storage;

    // Expect the Event Factory to be called
    auto MetaMatcher = AllOf(Property(&score::memory::DataTypeSizeInfo::Size, meta_info.size),
                             Property(&score::memory::DataTypeSizeInfo::Alignment, meta_info.alignment));

    EXPECT_CALL(skeleton_event_binding_factory_mock_, Create(identifier, _, event_name, MetaMatcher))
        .WillOnce(Return(ByMove(std::make_unique<NiceMock<mock_binding::SkeletonEvent>>())));

    // When creating the skeleton
    auto result = GenericSkeleton::Create(identifier, params);

    // Then the skeleton contains the event
    ASSERT_TRUE(result.has_value());
    const auto& events = result.value().GetEvents();
    ASSERT_EQ(events.size(), 1);

    EXPECT_NE(events.find(event_name), events.cend());
}

TEST_F(GenericSkeletonTest, CreateWithInvalidDataTypeMetaInfoAlignmentFails)
{
    // Given configuration for one event whose meta-info has an alignment that is not a power of two
    auto identifier = dummy_instance_identifier_builder_.CreateValidLolaInstanceIdentifierWithEvent();
    const std::string event_name = "test_event";
    const DataTypeMetaInfo meta_info{16, 6};

    std::vector<EventInfo> event_storage;
    event_storage.push_back({event_name, meta_info});

    GenericSkeletonServiceElementInfo params;
    params.events = event_storage;

    // Expecting that the event factory is never be called for invalid meta-info
    EXPECT_CALL(skeleton_event_binding_factory_mock_, Create(_, _, _, _)).Times(0);

    // When creating the skeleton
    auto result = GenericSkeleton::Create(identifier, params);

    // Then creation fails with kInvalidConfiguration
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ComErrc::kInvalidConfiguration);
}

TEST_F(GenericSkeletonTest, CreateWithInvalidDataTypeMetaInfoSizeFails)
{
    // Given configuration for one event whose size is not a multiple of its (valid) alignment
    auto identifier = dummy_instance_identifier_builder_.CreateValidLolaInstanceIdentifierWithEvent();
    const std::string event_name = "test_event";
    const DataTypeMetaInfo meta_info{10, 8};

    std::vector<EventInfo> event_storage;
    event_storage.push_back({event_name, meta_info});

    GenericSkeletonServiceElementInfo params;
    params.events = event_storage;

    // Expecting that the event factory is never be called for invalid meta-info
    EXPECT_CALL(skeleton_event_binding_factory_mock_, Create(_, _, _, _)).Times(0);

    // When creating the skeleton
    auto result = GenericSkeleton::Create(identifier, params);

    // Then creation fails with kInvalidConfiguration
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ComErrc::kInvalidConfiguration);
}

TEST_F(GenericSkeletonTest, CreateWithDuplicateEventNamesFails)
{
    RecordProperty("Description", "Checks that creating a skeleton with duplicate event names returns an error.");
    RecordProperty("TestType", "Requirements-based test");

    // Given an identifier and configuration with duplicate event names
    auto identifier = dummy_instance_identifier_builder_.CreateValidLolaInstanceIdentifierWithEvent();
    const std::string event_name = "test_event";

    std::vector<EventInfo> event_storage;
    event_storage.push_back({event_name, {1, 1}});
    event_storage.push_back({event_name, {2, 2}});  // Duplicate

    GenericSkeletonServiceElementInfo params;
    params.events = event_storage;

    // Expecting at least one attempt to create an event binding
    EXPECT_CALL(skeleton_event_binding_factory_mock_, Create(identifier, _, event_name, _))
        .WillRepeatedly(Return(ByMove(std::make_unique<NiceMock<mock_binding::SkeletonEvent>>())));

    // When creating the skeleton
    auto result = GenericSkeleton::Create(identifier, params);

    // Then creation fails with kServiceElementAlreadyExists
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ComErrc::kServiceElementAlreadyExists);
}

TEST_F(GenericSkeletonTest, CreateWithMissingEventInConfigurationFails)
{
    // Given a valid instance identifier whose service type deployment does not include the configured event name
    auto identifier = dummy_instance_identifier_builder_.CreateValidLolaInstanceIdentifier();
    const std::string event_name = "missing_event";

    std::vector<EventInfo> event_storage;
    event_storage.push_back({event_name, {16, 8}});

    GenericSkeletonServiceElementInfo params;
    params.events = event_storage;

    // When creating the skeleton
    auto result = GenericSkeleton::Create(identifier, params);

    // Then creation fails because the event is not present in configuration
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ComErrc::kBindingFailure);
}

TEST_F(GenericSkeletonTest, CreateWithBlankBindingTypeMissingEventInConfigurationFails)
{
    // Given a valid instance identifier whose type deployment is blank, so no event names can be resolved
    auto identifier = dummy_instance_identifier_builder_.CreateLolaInstanceIdentifierWithoutTypeDeployment();
    const std::string event_name = "missing_event";

    std::vector<EventInfo> event_storage;
    event_storage.push_back({event_name, {16, 8}});

    GenericSkeletonServiceElementInfo params;
    params.events = event_storage;

    // When creating the skeleton
    auto result = GenericSkeleton::Create(identifier, params);

    // Then creation fails because the event name is missing from the blank binding configuration
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ComErrc::kBindingFailure);
}

#if defined(SCORE_MW_COM_SOMEIP_BINDING_ENABLED)
TEST_F(GenericSkeletonTest, CreateWithSomeIpBindingResolvesEventNameFromConfiguration)
{
    // Given an instance identifier whose service type deployment is a SOME/IP deployment containing the event
    const std::string event_name = "test_event";
    const auto instance_specifier = InstanceSpecifier::Create(std::string{"/someip_generic_skeleton_test"}).value();
    const auto service_identifier = make_ServiceIdentifierType("SomeIpGenericSkeletonTestService", 1U, 0U);
    const ServiceTypeDeployment service_type_deployment{
        SomeIpServiceTypeDeployment{SomeIpServiceId{1U}, {{event_name, SomeIpEventId{2U}}}}};
    const ServiceInstanceDeployment service_instance_deployment{
        service_identifier,
        SomeIpServiceInstanceDeployment{SomeIpServiceInstanceId{3U}},
        QualityType::kASIL_QM,
        instance_specifier};
    const auto identifier = make_InstanceIdentifier(service_instance_deployment, service_type_deployment);

    std::vector<EventInfo> event_storage;
    event_storage.push_back({event_name, {16, 8}});

    GenericSkeletonServiceElementInfo params;
    params.events = event_storage;

    // Expect the Event Factory to be called for the event found in the SOME/IP configuration
    EXPECT_CALL(skeleton_event_binding_factory_mock_, Create(_, _, event_name, _))
        .WillOnce(Return(ByMove(std::make_unique<NiceMock<mock_binding::SkeletonEvent>>())));

    // When creating the skeleton
    auto result = GenericSkeleton::Create(identifier, params);

    // Then the skeleton contains the event
    ASSERT_TRUE(result.has_value());
    const auto& events = result.value().GetEvents();
    ASSERT_EQ(events.size(), 1);
    EXPECT_NE(events.find(event_name), events.cend());
}

TEST_F(GenericSkeletonTest, CreateWithSomeIpBindingMissingEventInConfigurationFails)
{
    // Given an instance identifier whose SOME/IP service type deployment does not contain the requested event
    const std::string event_name = "missing_event";
    const auto instance_specifier = InstanceSpecifier::Create(std::string{"/someip_generic_skeleton_test"}).value();
    const auto service_identifier = make_ServiceIdentifierType("SomeIpGenericSkeletonTestService", 1U, 0U);
    const ServiceTypeDeployment service_type_deployment{
        SomeIpServiceTypeDeployment{SomeIpServiceId{1U}, {{"other_event", SomeIpEventId{2U}}}}};
    const ServiceInstanceDeployment service_instance_deployment{
        service_identifier,
        SomeIpServiceInstanceDeployment{SomeIpServiceInstanceId{3U}},
        QualityType::kASIL_QM,
        instance_specifier};
    const auto identifier = make_InstanceIdentifier(service_instance_deployment, service_type_deployment);

    std::vector<EventInfo> event_storage;
    event_storage.push_back({event_name, {16, 8}});

    GenericSkeletonServiceElementInfo params;
    params.events = event_storage;

    // When creating the skeleton
    auto result = GenericSkeleton::Create(identifier, params);

    // Then creation fails because the event name is not part of the SOME/IP configuration
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ComErrc::kBindingFailure);
}
#endif

TEST_F(GenericSkeletonTest, CreateFailsIfMainBindingCannotBeCreated)
{
    RecordProperty("Description", "Checks that creation fails if the main SkeletonBinding factory returns null.");
    RecordProperty("TestType", "Requirements-based test");

    // Given the binding factory returns nullptr
    EXPECT_CALL(skeleton_binding_factory_mock_guard_.factory_mock_, Create(_)).WillOnce(Return(ByMove(nullptr)));

    GenericSkeletonServiceElementInfo params;

    // When creating the skeleton
    auto result =
        GenericSkeleton::Create(dummy_instance_identifier_builder_.CreateValidLolaInstanceIdentifier(), params);

    // Then creation fails with kBindingFailure
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ComErrc::kBindingFailure);
}

TEST_F(GenericSkeletonTest, OfferServicePropagatesToBindingAndDiscovery)
{
    RecordProperty("Description",
                   "Checks that OfferService calls PrepareOffer on the binding and notifies ServiceDiscovery.");
    RecordProperty("TestType", "Requirements-based test");

    // Given a created skeleton
    auto identifier = dummy_instance_identifier_builder_.CreateValidLolaInstanceIdentifier();
    auto skeleton = GenericSkeleton::Create(identifier, {}).value();

    // Expecting OfferService to trigger binding and discovery
    EXPECT_CALL(*skeleton_binding_mock_, VerifyAllMethodHandlersRegistered()).WillRepeatedly(Return(true));
    EXPECT_CALL(*skeleton_binding_mock_, PrepareOffer(_, _, _)).WillOnce(Return(score::Result<void>{}));
    EXPECT_CALL(service_discovery_mock_, OfferService(identifier)).WillOnce(Return(score::Result<void>{}));

    // When offering service
    auto result = skeleton.OfferService();

    // Then it succeeds
    ASSERT_TRUE(result.has_value());
}

TEST_F(GenericSkeletonTest, StopOfferServicePropagatesToBindingAndDiscovery)
{
    RecordProperty("Description", "Checks that StopOfferService calls PrepareStopOffer and notifies ServiceDiscovery.");
    RecordProperty("TestType", "Requirements-based test");

    // Given a created skeleton
    auto identifier = dummy_instance_identifier_builder_.CreateValidLolaInstanceIdentifier();
    auto skeleton = GenericSkeleton::Create(identifier, {}).value();

    // And given the service is already Offered
    EXPECT_CALL(*skeleton_binding_mock_, VerifyAllMethodHandlersRegistered()).WillRepeatedly(Return(true));
    EXPECT_CALL(*skeleton_binding_mock_, PrepareOffer(_, _, _)).WillOnce(Return(score::Result<void>{}));
    EXPECT_CALL(service_discovery_mock_, OfferService(identifier)).WillOnce(Return(score::Result<void>{}));
    ASSERT_TRUE(skeleton.OfferService().has_value());

    // Expecting StopOffer to trigger binding and discovery
    EXPECT_CALL(*skeleton_binding_mock_, PrepareStopOffer(_));
    EXPECT_CALL(service_discovery_mock_, StopOfferService(identifier));

    // When stopping offer
    skeleton.StopOfferService();

    // Then (Verified by mock expectations)
}

TEST_F(GenericSkeletonTest, OfferServiceReturnsErrorIfBindingFails)
{
    RecordProperty("Description", "Checks that OfferService returns an error if the binding's PrepareOffer fails.");
    RecordProperty("TestType", "Requirements-based test");

    // Given a created skeleton
    auto identifier = dummy_instance_identifier_builder_.CreateValidLolaInstanceIdentifier();
    auto skeleton = GenericSkeleton::Create(identifier, {}).value();

    // Expecting Binding to fail
    EXPECT_CALL(*skeleton_binding_mock_, VerifyAllMethodHandlersRegistered()).WillRepeatedly(Return(true));
    EXPECT_CALL(*skeleton_binding_mock_, PrepareOffer(_, _, _))
        .WillOnce(Return(MakeUnexpected(ComErrc::kBindingFailure)));

    // Expecting ServiceDiscovery NOT to be called
    EXPECT_CALL(service_discovery_mock_, OfferService(_)).Times(0);

    // When offering service
    auto result = skeleton.OfferService();

    // Then it fails with kBindingFailure
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ComErrc::kBindingFailure);
}

class GenericSkeletonDestructionTest : public GenericSkeletonTest
{
  public:
    /// \brief Creates a GenericSkeleton and returns it together with its skeleton binding mock.
    std::pair<GenericSkeleton, mock_binding::Skeleton*> CreateSkeleton(const InstanceIdentifier& identifier)
    {
        auto skeleton = GenericSkeleton::Create(identifier, {}).value();
        return {std::move(skeleton), skeleton_binding_mock_};
    }

    void Offer(GenericSkeleton& skeleton, mock_binding::Skeleton& binding_mock, const InstanceIdentifier& identifier)
    {
        EXPECT_CALL(binding_mock, VerifyAllMethodHandlersRegistered()).WillRepeatedly(Return(true));
        EXPECT_CALL(binding_mock, PrepareOffer(_, _, _)).WillOnce(Return(score::Result<void>{}));
        EXPECT_CALL(service_discovery_mock_, OfferService(identifier)).WillOnce(Return(score::Result<void>{}));
        ASSERT_TRUE(skeleton.OfferService().has_value());
    }
};

TEST_F(GenericSkeletonDestructionTest, DestroyingAnOfferedSkeletonStopsTheOffer)
{
    RecordProperty("Verifies", "SCR-6093144");
    RecordProperty("lobster-tracing", "Communication.SkeletonDestructor");
    RecordProperty("Description", "Checks that the offer of a GenericSkeleton is stopped when it is destroyed.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    // Given an offered GenericSkeleton
    const auto identifier = dummy_instance_identifier_builder_.CreateValidLolaInstanceIdentifier();
    auto [created, binding_mock] = CreateSkeleton(identifier);
    std::optional<GenericSkeleton> skeleton{std::move(created)};
    Offer(*skeleton, *binding_mock, identifier);

    // Expecting that the offer is stopped in the binding and in the service discovery
    EXPECT_CALL(*binding_mock, PrepareStopOffer(_));
    EXPECT_CALL(service_discovery_mock_, StopOfferService(identifier));

    // When the skeleton is destroyed
    skeleton.reset();
}

TEST_F(GenericSkeletonDestructionTest, DestroyingASkeletonThatWasNotOfferedDoesNotStopAnOffer)
{
    RecordProperty("Verifies", "SCR-6093144");
    RecordProperty("lobster-tracing", "Communication.SkeletonDestructor");
    RecordProperty("Description", "Checks that destroying a GenericSkeleton that was never offered stops no offer.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    // Given a GenericSkeleton that was not offered
    const auto identifier = dummy_instance_identifier_builder_.CreateValidLolaInstanceIdentifier();
    auto [created, binding_mock] = CreateSkeleton(identifier);
    std::optional<GenericSkeleton> skeleton{std::move(created)};

    // Expecting that no offer is stopped
    EXPECT_CALL(*binding_mock, PrepareStopOffer(_)).Times(0);
    EXPECT_CALL(service_discovery_mock_, StopOfferService(_)).Times(0);

    // When the skeleton is destroyed
    skeleton.reset();
}

TEST_F(GenericSkeletonDestructionTest, OnlyDestroyingTheMovedToSkeletonStopsTheOffer)
{
    RecordProperty("Verifies", "SCR-6093144");
    RecordProperty("lobster-tracing", "Communication.GenericSkeletonMoveSemantics");
    RecordProperty("Description", "Checks that a moved-from GenericSkeleton does not stop the offer on destruction.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    // Given an offered GenericSkeleton that is moved into a second one
    const auto identifier = dummy_instance_identifier_builder_.CreateValidLolaInstanceIdentifier();
    auto [created, binding_mock] = CreateSkeleton(identifier);
    std::optional<GenericSkeleton> moved_from{std::move(created)};
    Offer(*moved_from, *binding_mock, identifier);
    std::optional<GenericSkeleton> moved_to{std::move(*moved_from)};

    // Expecting that destroying the moved-from skeleton stops no offer
    EXPECT_CALL(service_discovery_mock_, StopOfferService(_)).Times(0);
    moved_from.reset();
    Mock::VerifyAndClearExpectations(&service_discovery_mock_);

    // Expecting that destroying the moved-to skeleton stops the offer
    EXPECT_CALL(*binding_mock, PrepareStopOffer(_));
    EXPECT_CALL(service_discovery_mock_, StopOfferService(identifier));
    moved_to.reset();
}

TEST_F(GenericSkeletonDestructionTest, MoveAssigningOntoAnOfferedSkeletonStopsItsOffer)
{
    RecordProperty("Verifies", "SCR-6093144");
    RecordProperty("lobster-tracing", "Communication.GenericSkeletonMoveSemantics");
    RecordProperty("Description", "Checks that an offered GenericSkeleton stops its offer when moved onto.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    // Given an offered GenericSkeleton and a second GenericSkeleton that was not offered
    const auto identifier = dummy_instance_identifier_builder_.CreateValidLolaInstanceIdentifier();
    auto [offered, offered_binding_mock] = CreateSkeleton(identifier);
    Offer(offered, *offered_binding_mock, identifier);
    auto other = CreateSkeleton(identifier).first;

    // Expecting that the offer of the overwritten skeleton is stopped
    EXPECT_CALL(*offered_binding_mock, PrepareStopOffer(_));
    EXPECT_CALL(service_discovery_mock_, StopOfferService(identifier));

    // When the second skeleton is move-assigned onto the offered one
    offered = std::move(other);
}

TEST_F(GenericSkeletonDestructionTest, MoveAssignmentTakesOverTheEventsOfTheSource)
{
    RecordProperty("lobster-tracing", "Communication.GenericSkeletonMoveSemantics");
    RecordProperty("Description", "Checks that a move-assigned GenericSkeleton provides the events of the source.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    // Given a GenericSkeleton without events and a GenericSkeleton with one event
    auto target = CreateSkeleton(dummy_instance_identifier_builder_.CreateValidLolaInstanceIdentifier()).first;

    const std::string event_name = "test_event";
    std::vector<EventInfo> event_storage{{event_name, DataTypeMetaInfo{16, 8}}};
    GenericSkeletonServiceElementInfo params;
    params.events = event_storage;
    EXPECT_CALL(skeleton_event_binding_factory_mock_, Create(_, _, event_name, _))
        .WillOnce(Return(ByMove(std::make_unique<NiceMock<mock_binding::SkeletonEvent>>())));
    auto source =
        GenericSkeleton::Create(dummy_instance_identifier_builder_.CreateValidLolaInstanceIdentifierWithEvent(), params)
            .value();

    // When the second one is move-assigned onto the first one
    target = std::move(source);

    // Then the target provides the event of the source
    const auto events = target.GetEvents();
    ASSERT_EQ(events.size(), 1);
    EXPECT_NE(events.find(event_name), events.cend());
}

TEST_F(GenericSkeletonDestructionTest, DestroyingASkeletonAfterStopOfferServiceStopsTheOfferOnlyOnce)
{
    RecordProperty("Verifies", "SCR-6093144");
    RecordProperty("lobster-tracing", "Communication.SkeletonDestructor");
    RecordProperty("Description", "Checks that destruction after an explicit StopOfferService() stops nothing again.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    // Given an offered GenericSkeleton
    const auto identifier = dummy_instance_identifier_builder_.CreateValidLolaInstanceIdentifier();
    auto [created, binding_mock] = CreateSkeleton(identifier);
    std::optional<GenericSkeleton> skeleton{std::move(created)};
    Offer(*skeleton, *binding_mock, identifier);

    // Expecting that the offer is stopped exactly once
    EXPECT_CALL(*binding_mock, PrepareStopOffer(_)).Times(1);
    EXPECT_CALL(service_discovery_mock_, StopOfferService(identifier)).Times(1);

    // When the offer is stopped explicitly and the skeleton is destroyed afterwards
    skeleton->StopOfferService();
    skeleton.reset();
}

TEST_F(GenericSkeletonDestructionTest, MoveAssigningOntoAMovedFromSkeletonMakesItStopTheTakenOverOffer)
{
    RecordProperty("Verifies", "SCR-6093144");
    RecordProperty("lobster-tracing", "Communication.GenericSkeletonMoveSemantics");
    RecordProperty("Description", "Checks that a moved-from GenericSkeleton stops an offer it takes over by move.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    // Given a moved-from GenericSkeleton and a second offered GenericSkeleton
    const auto identifier = dummy_instance_identifier_builder_.CreateValidLolaInstanceIdentifier();
    auto [first, first_binding_mock] = CreateSkeleton(identifier);
    std::optional<GenericSkeleton> target{std::move(first)};
    Offer(*target, *first_binding_mock, identifier);
    std::optional<GenericSkeleton> first_owner{std::move(*target)};
    auto [second, second_binding_mock] = CreateSkeleton(identifier);
    std::optional<GenericSkeleton> source{std::move(second)};
    Offer(*source, *second_binding_mock, identifier);

    // When the second skeleton is move-assigned onto the moved-from one
    *target = std::move(*source);

    // Expecting that destroying the moved-from source stops no offer
    EXPECT_CALL(service_discovery_mock_, StopOfferService(_)).Times(0);
    source.reset();
    Mock::VerifyAndClearExpectations(&service_discovery_mock_);

    // Expecting that destroying the target stops the offer it took over
    EXPECT_CALL(*second_binding_mock, PrepareStopOffer(_));
    EXPECT_CALL(service_discovery_mock_, StopOfferService(identifier));
    target.reset();
    Mock::VerifyAndClearExpectations(&service_discovery_mock_);
}

TEST_F(GenericSkeletonDestructionTest, DestroyingAMovedFromSkeletonDoesNotCallStopOfferService)
{
    RecordProperty("Verifies", "SCR-6093144");
    RecordProperty("lobster-tracing", "Communication.GenericSkeletonMoveSemantics");
    RecordProperty("Description", "Checks that only the owning GenericSkeleton stops the offer on destruction.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    // Given a GenericSkeleton with an injected skeleton mock that is moved into a second one
    SkeletonBaseMock skeleton_mock{};
    auto created = CreateSkeleton(dummy_instance_identifier_builder_.CreateValidLolaInstanceIdentifier()).first;
    created.InjectMock(skeleton_mock);
    std::optional<GenericSkeleton> moved_from{std::move(created)};
    std::optional<GenericSkeleton> moved_to{std::move(*moved_from)};

    // Expecting that destroying the moved-from skeleton does not call StopOfferService()
    EXPECT_CALL(skeleton_mock, StopOfferService()).Times(0);
    moved_from.reset();
    Mock::VerifyAndClearExpectations(&skeleton_mock);

    // Expecting that destroying the moved-to skeleton calls StopOfferService() once
    EXPECT_CALL(skeleton_mock, StopOfferService());
    moved_to.reset();
}

TEST_F(GenericSkeletonDestructionTest, MoveAssigningOntoAMovedFromSkeletonDoesNotCallStopOfferService)
{
    RecordProperty("Verifies", "SCR-6093144");
    RecordProperty("lobster-tracing", "Communication.GenericSkeletonMoveSemantics");
    RecordProperty("Description", "Checks that move-assigning onto a moved-from GenericSkeleton stops no offer.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    // Given a moved-from GenericSkeleton with an injected skeleton mock and a second GenericSkeleton
    SkeletonBaseMock skeleton_mock{};
    auto created = CreateSkeleton(dummy_instance_identifier_builder_.CreateValidLolaInstanceIdentifier()).first;
    created.InjectMock(skeleton_mock);
    std::optional<GenericSkeleton> target{std::move(created)};
    std::optional<GenericSkeleton> owner{std::move(*target)};
    auto source = CreateSkeleton(dummy_instance_identifier_builder_.CreateValidLolaInstanceIdentifier()).first;

    // Expecting that the move assignment does not call StopOfferService()
    EXPECT_CALL(skeleton_mock, StopOfferService()).Times(0);

    // When the second skeleton is move-assigned onto the moved-from one
    *target = std::move(source);
    Mock::VerifyAndClearExpectations(&skeleton_mock);

    // Expecting that the skeleton owning the first service still stops it once, when it is destroyed
    EXPECT_CALL(skeleton_mock, StopOfferService());
    owner.reset();
}

}  // namespace
}  // namespace score::mw::com::impl
