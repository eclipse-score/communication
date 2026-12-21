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
#include "score/mw/com/impl/bindings/mock_binding/skeleton_method.h"
#include "score/mw/com/impl/com_error.h"
#include "score/mw/com/impl/configuration/service_identifier_type.h"
#include "score/mw/com/impl/configuration/service_instance_deployment.h"
#include "score/mw/com/impl/configuration/service_type_deployment.h"
#include "score/mw/com/impl/method_type.h"
#include "score/mw/com/impl/plumbing/skeleton_method_binding_factory.h"
#include "score/mw/com/impl/plumbing/skeleton_method_binding_factory_mock.h"
#include <optional>
#if defined(SCORE_MW_COM_SOMEIP_BINDING_ENABLED)
#include "score/mw/com/impl/configuration/someip_service_instance_deployment.h"
#include "score/mw/com/impl/configuration/someip_service_type_deployment.h"
#endif
#include "score/mw/com/impl/i_binding_runtime.h"
#include "score/mw/com/impl/runtime_mock.h"
#include "score/mw/com/impl/service_discovery_client_mock.h"
#include "score/mw/com/impl/service_discovery_mock.h"
#include "score/mw/com/impl/test/binding_factory_resources.h"
#include "score/mw/com/impl/test/dummy_instance_identifier_builder.h"
#include "score/mw/com/impl/test/runtime_mock_guard.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

namespace score::mw::com::impl
{
namespace
{

using ::testing::_;
using ::testing::AllOf;
using ::testing::ByMove;
using ::testing::Invoke;
using ::testing::NiceMock;
using ::testing::Property;
using ::testing::Return;
using ::testing::ReturnRef;

constexpr auto kDummySize = 16U;
constexpr auto kDummyAlignment = 8U;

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
        SkeletonMethodBindingFactory::InjectMockBinding(&skeleton_method_binding_factory_mock_);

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
    NiceMock<SkeletonMethodBindingFactoryMock> skeleton_method_binding_factory_mock_{};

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
    event_storage.push_back({event_name, {kDummySize, kDummyAlignment}});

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
    const DataTypeMetaInfo meta_info{kDummySize, kDummyAlignment};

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
    const DataTypeMetaInfo meta_info{kDummySize, 6};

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
    const DataTypeMetaInfo meta_info{10, kDummyAlignment};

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
    event_storage.push_back({event_name, {kDummySize, kDummyAlignment}});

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
    event_storage.push_back({event_name, {kDummySize, kDummyAlignment}});

    GenericSkeletonServiceElementInfo params;
    params.events = event_storage;

    // When creating the skeleton
    auto result = GenericSkeleton::Create(identifier, params);

    // Then creation fails because the event name is missing from the blank binding configuration
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ComErrc::kBindingFailure);
}

// TODO: test this + extra props:
// All basic tests + targeted tests
// wrong method type, wrong sized passed?

// Test 1 Create with empty method
// Test 2 Create with arg and no return
// Test 3 Create with no arg and return
// Test 4 Create with arg and return -> do we care about that tho?
TEST_F(GenericSkeletonTest, CreateFailsIfMethodBindingCannotBeCreated)
{
    RecordProperty("Description",
                   "Checks that creation fails if the SkeletonMethodBindingFactory returns an error for any method.");
    RecordProperty("TestType", "Requirements-based test");

    // 1. Given an identifier and configuration with one valid method
    auto identifier = dummy_instance_identifier_builder_.CreateValidLolaInstanceIdentifierWithMethod();
    const std::string method_name = "test_method";

    std::vector<MethodInfo> method_storage;
    method_storage.push_back({method_name, MethodType::kMethod});

    GenericSkeletonServiceElementInfo params;
    params.methods = method_storage;

    // 2. Expect the Method Binding Factory to be called, but force it to FAIL
    // We simulate an internal failure by returning a nullptr
    EXPECT_CALL(skeleton_method_binding_factory_mock_, Create(identifier, _, method_name, MethodType::kMethod, _, _))
        .WillOnce(Return(std::unique_ptr<SkeletonMethodBinding>(nullptr)));

    // 3. When creating the skeleton
    auto result = GenericSkeleton::Create(identifier, params);

    // 4. Then creation fails and correctly propagates the kBindingFailure error
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ComErrc::kBindingFailure);
}

TEST_F(GenericSkeletonTest, CreateWithMethodsInitializesMethodBindings)
{
    RecordProperty("Description", "Checks that GenericSkeleton creates bindings for configured methods.");
    RecordProperty("TestType", "Requirements-based test");

    // Given configuration for one event
    auto identifier = dummy_instance_identifier_builder_.CreateValidLolaInstanceIdentifierWithMethod();
    const std::string method_name = "test_method";

    std::vector<MethodInfo> method_storage;
    const auto meta_info_arg = std::make_optional<memory::DataTypeSizeInfo>(kDummySize, kDummyAlignment);
    const auto meta_info_ret = std::make_optional<memory::DataTypeSizeInfo>(kDummySize, kDummyAlignment);
    method_storage.push_back({method_name, MethodType::kMethod, meta_info_arg, meta_info_ret});

    GenericSkeletonServiceElementInfo params;
    params.methods = method_storage;

    EXPECT_CALL(skeleton_method_binding_factory_mock_,
                Create(identifier, _, method_name, MethodType::kMethod, meta_info_arg, meta_info_ret))
        .WillOnce(Return(ByMove(std::make_unique<NiceMock<mock_binding::SkeletonMethod>>())));

    // When creating the skeleton
    auto result = GenericSkeleton::Create(identifier, params);

    // Then the skeleton contains the method
    ASSERT_TRUE(result.has_value());
    const auto& methods = result.value().GetMethods();
    ASSERT_EQ(methods.size(), 1);

    EXPECT_NE(methods.find(method_name), methods.cend());
}

TEST_F(GenericSkeletonTest, CreateWithWrongMethodTypeFails)
{
    // Given configuration for one event
    auto identifier = dummy_instance_identifier_builder_.CreateValidLolaInstanceIdentifierWithMethod();
    const std::string method_name = "test_method";

    std::vector<MethodInfo> method_storage;
    method_storage.push_back({method_name, MethodType::kUnknown});

    GenericSkeletonServiceElementInfo params;
    params.methods = method_storage;

    // When creating the skeleton
    auto result = GenericSkeleton::Create(identifier, params);

    // Then creation fails because the method type is wrong
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ComErrc::kBindingFailure);
}

TEST_F(GenericSkeletonTest, CreateWithDuplicateMethodNamesFails)
{
    RecordProperty("Description", "Checks that creating a skeleton with duplicate method names returns an error.");
    RecordProperty("TestType", "Requirements-based test");

    // Given an identifier and configuration with duplicate method names
    auto identifier = dummy_instance_identifier_builder_.CreateValidLolaInstanceIdentifierWithMethod();
    const std::string method_name = "test_method";
    const auto meta_info = std::make_optional<memory::DataTypeSizeInfo>(kDummySize, kDummyAlignment);

    std::vector<MethodInfo> method_storage;
    method_storage.push_back({method_name, MethodType::kMethod, meta_info});
    method_storage.push_back({method_name, MethodType::kMethod});  // Duplicate

    GenericSkeletonServiceElementInfo params;
    params.methods = method_storage;

    // Expecting at least one attempt to create an method binding
    EXPECT_CALL(skeleton_method_binding_factory_mock_,
                Create(identifier, _, method_name, MethodType::kMethod, meta_info, _))
        .WillRepeatedly(Return(ByMove(std::make_unique<NiceMock<mock_binding::SkeletonMethod>>())));

    // When creating the skeleton
    auto result = GenericSkeleton::Create(identifier, params);

    // Then creation fails with kServiceElementAlreadyExists
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ComErrc::kServiceElementAlreadyExists);
}

TEST_F(GenericSkeletonTest, CreateWithMissingMethodInConfigurationFails)
{
    // Given a valid instance identifier whose service type deployment does not include the configured method name
    auto identifier = dummy_instance_identifier_builder_.CreateValidLolaInstanceIdentifier();
    const std::string method_name = "missing_method";
    const auto meta_info = std::make_optional<memory::DataTypeSizeInfo>(kDummySize, kDummyAlignment);

    std::vector<MethodInfo> method_storage;
    method_storage.push_back({method_name, MethodType::kMethod, meta_info});

    GenericSkeletonServiceElementInfo params;
    params.methods = method_storage;

    // When creating the skeleton
    auto result = GenericSkeleton::Create(identifier, params);

    // Then creation fails because the method is not present in configuration
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ComErrc::kBindingFailure);
}

TEST_F(GenericSkeletonTest, CreateWithBlankBindingTypeMissingMethodInConfigurationFails)
{
    // Given a valid instance identifier whose type deployment is blank, so no method names can be resolved
    auto identifier = dummy_instance_identifier_builder_.CreateLolaInstanceIdentifierWithoutTypeDeployment();
    const std::string method_name = "missing_method";
    const auto meta_info = std::make_optional<memory::DataTypeSizeInfo>(kDummySize, kDummyAlignment);

    std::vector<MethodInfo> method_storage;
    method_storage.push_back({method_name, MethodType::kMethod, meta_info});

    GenericSkeletonServiceElementInfo params;
    params.methods = method_storage;

    // When creating the skeleton
    auto result = GenericSkeleton::Create(identifier, params);

    // Then creation fails because the method name is missing from the blank binding configuration
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ComErrc::kBindingFailure);
}
#if defined(SCORE_MW_COM_SOMEIP_BINDING_ENABLED)
TEST_F(GenericSkeletonTest, CreateWithSomeIpBindingResolvesMethodNameFromConfiguration)
{
    // Given an instance identifier whose service type deployment is a SOME/IP deployment containing the method
    const std::string method_name = "test_method";
    const auto instance_specifier = InstanceSpecifier::Create(std::string{"/someip_generic_skeleton_test"}).value();
    const auto service_identifier = make_ServiceIdentifierType("SomeIpGenericSkeletonTestService", 1U, 0U);
    const ServiceTypeDeployment service_type_deployment{
        SomeIpServiceTypeDeployment{SomeIpServiceId{1U}, {}, {}, {{method_name, SomeIpMethodId{2U}}}}};
    const ServiceInstanceDeployment service_instance_deployment{
        service_identifier,
        SomeIpServiceInstanceDeployment{SomeIpServiceInstanceId{3U}},
        QualityType::kASIL_QM,
        instance_specifier};
    const auto identifier = make_InstanceIdentifier(service_instance_deployment, service_type_deployment);
    const auto meta_info = std::make_optional<memory::DataTypeSizeInfo>(kDummySize, kDummyAlignment);

    std::vector<MethodInfo> method_storage;
    method_storage.push_back({method_name, MethodType::kMethod, meta_info});

    GenericSkeletonServiceElementInfo params;
    params.methods = method_storage;

    // Expect the Method Factory to be called for the method found in the SOME/IP configuration
    EXPECT_CALL(skeleton_method_binding_factory_mock_, Create(_, _, method_name, MethodType::kMethod, meta_info, _))
        .WillOnce(Return(ByMove(std::make_unique<NiceMock<mock_binding::SkeletonMethod>>())));

    // When creating the skeleton
    auto result = GenericSkeleton::Create(identifier, params);

    // Then the skeleton contains the method
    ASSERT_TRUE(result.has_value());
    const auto& methods = result.value().GetMethods();
    ASSERT_EQ(methods.size(), 1);
    EXPECT_NE(methods.find(method_name), methods.cend());
}

TEST_F(GenericSkeletonTest, CreateWithSomeIpBindingMissingMethodInConfigurationFails)
{
    // Given an instance identifier whose SOME/IP service type deployment does not contain the requested method
    const std::string method_name = "missing_method";
    const auto instance_specifier = InstanceSpecifier::Create(std::string{"/someip_generic_skeleton_test"}).value();
    const auto service_identifier = make_ServiceIdentifierType("SomeIpGenericSkeletonTestService", 1U, 0U);
    const ServiceTypeDeployment service_type_deployment{
        SomeIpServiceTypeDeployment{SomeIpServiceId{1U}, {}, {}, {{"other_method", SomeIpMethodId{2U}}}}};
    const ServiceInstanceDeployment service_instance_deployment{
        service_identifier,
        SomeIpServiceInstanceDeployment{SomeIpServiceInstanceId{3U}},
        QualityType::kASIL_QM,
        instance_specifier};
    const auto identifier = make_InstanceIdentifier(service_instance_deployment, service_type_deployment);
    const auto meta_info = std::make_optional<memory::DataTypeSizeInfo>(kDummySize, kDummyAlignment);

    std::vector<MethodInfo> method_storage;
    method_storage.push_back({method_name, MethodType::kMethod, meta_info});

    GenericSkeletonServiceElementInfo params;
    params.methods = method_storage;

    // When creating the skeleton
    auto result = GenericSkeleton::Create(identifier, params);

    // Then creation fails because the method name is not part of the SOME/IP configuration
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

}  // namespace
}  // namespace score::mw::com::impl
