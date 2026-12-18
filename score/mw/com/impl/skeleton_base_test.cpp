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
#include "score/mw/com/impl/skeleton_base.h"

#include "gtest/gtest.h"
#include "score/mw/com/impl/bindings/mock_binding/skeleton.h"
#include "score/mw/com/impl/bindings/mock_binding/skeleton_method.h"
#include "score/mw/com/impl/com_error.h"
#include "score/mw/com/impl/configuration/test/configuration_store.h"
#include "score/mw/com/impl/methods/skeleton_method_base.h"
#include "score/mw/com/impl/mocking/test_type_utilities.h"
#include "score/mw/com/impl/plumbing/sample_allocatee_ptr.h"
#include "score/mw/com/impl/service_discovery_mock.h"
#include "score/mw/com/impl/skeleton_event.h"
#include "score/mw/com/impl/skeleton_event_base.h"
#include "score/mw/com/impl/skeleton_field.h"
#include "score/mw/com/impl/skeleton_field_base.h"
#include "score/mw/com/impl/test/binding_factory_resources.h"
#include "score/mw/com/impl/test/runtime_mock_guard.h"
#include "score/quality/compiler_warnings/warnings.h"
#include "score/result/result.h"

#include <score/utility.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <memory>
#include <utility>

namespace score::mw::com::impl
{
namespace
{

using ::testing::_;
using ::testing::An;
using ::testing::AnyNumber;
using ::testing::ByMove;
using ::testing::Invoke;
using ::testing::Return;
using ::testing::ReturnRef;
using ::testing::WithArg;

using TestSampleType = std::uint8_t;

const memory::DataTypeSizeInfo kTestSampleTypeSizeInfo{sizeof(TestSampleType), alignof(TestSampleType)};

TestSampleType test_sample_buffer_1{};
TestSampleType test_sample_buffer_2{};

/// \brief Action for an Allocate(SampleAllocateeGuard) mock expectation that returns a slot backed by `buffer`.
auto AllocateReturns(TestSampleType& buffer)
{
    // Using Invoke() (rather than Return(ByMove(...))) so this action can be safely reused across multiple calls,
    // e.g. when installed as a WillByDefault() default action.
    return Invoke([&buffer](SampleAllocateeGuard) {
        return MakeFakeSampleAllocateePtr(&buffer);
    });
}

/// \brief Action for a Send(SampleAllocateePtr<void>, ...) mock expectation that verifies the value copied into the
/// slot equals `expected_value`.
auto SendCopyCheck(TestSampleType expected_value)
{
    return WithArg<0>(Invoke([expected_value](SampleAllocateePtr<void> erased_sample_ptr) -> Result<void> {
        SampleAllocateePtr<TestSampleType> sample_ptr{std::move(erased_sample_ptr)};
        EXPECT_EQ(*sample_ptr, expected_value);
        return {};
    }));
}

const auto kDummyEventName{"DummyEvent"};
const auto kDummyEventName2{"DummyEvent2"};
const auto kDummyFieldName{"DummyField"};
const auto kDummyFieldName2{"DummyField2"};

const auto kInstanceSpecifier = InstanceSpecifier::Create(std::string{"abc/abc/TirePressurePort"}).value();

const TestSampleType kInitialFieldValue(10);
const TestSampleType kInitialFieldValue2(11);

class MyDummySkeleton final : public SkeletonBase
{
  public:
    using SkeletonBase::SkeletonBase;

    SkeletonEvent<TestSampleType> dummy_event{*this, kDummyEventName};
    SkeletonEvent<TestSampleType> dummy_event2{*this, kDummyEventName2};

    // Explicity not having WithGetter/Setter tags since Get/Set functionality is tested in skeleton_field_test.cpp..
    SkeletonField<TestSampleType, WithNotifier> dummy_field{*this, kDummyFieldName};
    SkeletonField<TestSampleType, WithNotifier> dummy_field2{*this, kDummyFieldName2};
};

/// \brief A minimal skeleton with a single event
class MyMinimalSkeleton final : public SkeletonBase
{
  public:
    using SkeletonBase::SkeletonBase;

    SkeletonEvent<TestSampleType> dummy_event{*this, kDummyEventName};
};

mock_binding::Skeleton& GetMockBinding(MyDummySkeleton& skeleton) noexcept
{
    auto& binding_mock_ref = SkeletonBaseView{skeleton}.GetBinding();
    auto* const mock_binding = dynamic_cast<mock_binding::Skeleton*>(&binding_mock_ref);
    SCORE_LANGUAGE_FUTURECPP_ASSERT_PRD(mock_binding != nullptr);
    return *mock_binding;
}

mock_binding::Skeleton& GetMinimalMockBinding(MyMinimalSkeleton& skeleton) noexcept
{
    auto& binding_mock_ref = SkeletonBaseView{skeleton}.GetBinding();
    auto* const mock_binding = dynamic_cast<mock_binding::Skeleton*>(&binding_mock_ref);
    SCORE_LANGUAGE_FUTURECPP_ASSERT_PRD(mock_binding != nullptr);
    return *mock_binding;
}

class SkeletonBaseFixture : public ::testing::Test
{
  public:
    void SetUp() override
    {
        ON_CALL(runtime_mock_guard_.runtime_mock_, GetServiceDiscovery())
            .WillByDefault(ReturnRef(service_discovery_mock_));
    }

    InstanceIdentifier GetInstanceIdentifierWithValidBinding()
    {
        return make_InstanceIdentifier(valid_instance_deployment_, type_deployment_);
    }

    InstanceIdentifier GetInstanceIdentifierWithoutBinding()
    {
        return make_InstanceIdentifier(no_instance_deployment_, type_deployment_);
    }

    InstanceIdentifier GetInstanceIdentifierWithInvalidBinding()
    {
        return make_InstanceIdentifier(invalid_instance_deployment_, type_deployment_);
    }

    void ExpectEventCreation(const InstanceIdentifier& instance_identifier) noexcept
    {
        auto skeleton_event_mock_ptr_1 = std::make_unique<mock_binding::SkeletonEvent>();
        auto skeleton_event_mock_ptr_2 = std::make_unique<mock_binding::SkeletonEvent>();
        auto skeleton_field_mock_ptr_1 = std::make_unique<mock_binding::SkeletonEvent>();
        auto skeleton_field_mock_ptr_2 = std::make_unique<mock_binding::SkeletonEvent>();

        event_binding_mock_1_ = skeleton_event_mock_ptr_1.get();
        event_binding_mock_2_ = skeleton_event_mock_ptr_2.get();
        field_binding_mock_1_ = skeleton_field_mock_ptr_1.get();
        field_binding_mock_2_ = skeleton_field_mock_ptr_2.get();

        EXPECT_CALL(skeleton_event_binding_factory_mock_guard_.factory_mock_,
                    Create(instance_identifier, _, kDummyEventName, kTestSampleTypeSizeInfo))
            .WillOnce(Return(ByMove(std::move(skeleton_event_mock_ptr_1))));
        EXPECT_CALL(skeleton_event_binding_factory_mock_guard_.factory_mock_,
                    Create(instance_identifier, _, kDummyEventName2, kTestSampleTypeSizeInfo))
            .WillOnce(Return(ByMove(std::move(skeleton_event_mock_ptr_2))));
        EXPECT_CALL(skeleton_field_binding_factory_mock_guard_.factory_mock_,
                    CreateEventBinding(instance_identifier, _, kDummyFieldName, kTestSampleTypeSizeInfo, _))
            .WillOnce(Return(ByMove(std::move(skeleton_field_mock_ptr_1))));
        EXPECT_CALL(skeleton_field_binding_factory_mock_guard_.factory_mock_,
                    CreateEventBinding(instance_identifier, _, kDummyFieldName2, kTestSampleTypeSizeInfo, _))
            .WillOnce(Return(ByMove(std::move(skeleton_field_mock_ptr_2))));

        EXPECT_CALL(*event_binding_mock_1_, GetBindingType()).WillOnce(Return(BindingType::kLoLa));
        EXPECT_CALL(*event_binding_mock_2_, GetBindingType()).WillOnce(Return(BindingType::kLoLa));
        EXPECT_CALL(*field_binding_mock_1_, GetBindingType()).WillOnce(Return(BindingType::kLoLa));
        EXPECT_CALL(*field_binding_mock_2_, GetBindingType()).WillOnce(Return(BindingType::kLoLa));

        // Fields dispatch a deferred Allocate()+Send() to the binding whenever the field's initial/latest value is
        // sent as part of PrepareOffer(). Tests which don't care about this (and thus don't set up their own
        // expectations) rely on these safe defaults instead of gmock's "uninteresting call" default action, which
        // would otherwise return a null (but seemingly valid) SampleAllocateePtr, causing a crash.
        ON_CALL(*field_binding_mock_1_, Allocate(_)).WillByDefault(AllocateReturns(test_sample_buffer_1));
        ON_CALL(*field_binding_mock_2_, Allocate(_)).WillByDefault(AllocateReturns(test_sample_buffer_2));
        ON_CALL(*field_binding_mock_1_, Send(_, _)).WillByDefault(Return(Result<void>{}));
        ON_CALL(*field_binding_mock_2_, Send(_, _)).WillByDefault(Return(Result<void>{}));
    }

    void CreateSkeleton(const InstanceIdentifier& instance_identifier) noexcept
    {
        ON_CALL(runtime_mock_guard_.runtime_mock_, GetTracingFilterConfig()).WillByDefault(Return(nullptr));

        // Expect that both events and the field are created with mock bindings
        ExpectEventCreation(instance_identifier);

        skeleton_ = std::make_unique<MyDummySkeleton>(std::make_unique<mock_binding::Skeleton>(), instance_identifier);

        binding_mock_ = &GetMockBinding(*skeleton_);
        ASSERT_NE(binding_mock_, nullptr);
        ON_CALL(*binding_mock_, GetBindingType()).WillByDefault(Return(BindingType::kLoLa));
        ON_CALL(*binding_mock_, VerifyAllMethodHandlersRegistered()).WillByDefault(Return(true));
    }

    void ExpectSimpleEventCreation(const InstanceIdentifier& instance_identifier) noexcept
    {
        auto skeleton_event_mock_ptr = std::make_unique<mock_binding::SkeletonEvent>();

        minimal_event_binding_mock__ = skeleton_event_mock_ptr.get();

        EXPECT_CALL(skeleton_event_binding_factory_mock_guard_.factory_mock_,
                    Create(instance_identifier, _, kDummyEventName, kTestSampleTypeSizeInfo))
            .WillOnce(Return(ByMove(std::move(skeleton_event_mock_ptr))));

        EXPECT_CALL(*minimal_event_binding_mock__, GetBindingType()).WillOnce(Return(BindingType::kLoLa));
    }

    void CreateMinimalSkeleton(const InstanceIdentifier& instance_identifier) noexcept
    {
        ON_CALL(runtime_mock_guard_.runtime_mock_, GetTracingFilterConfig()).WillByDefault(Return(nullptr));

        // Expect that the single event is created with a mock binding
        ExpectSimpleEventCreation(instance_identifier);

        simple_skeleton_ =
            std::make_unique<MyMinimalSkeleton>(std::make_unique<mock_binding::Skeleton>(), instance_identifier);

        minimal_binding_mock_ = &GetMinimalMockBinding(*simple_skeleton_);
        ASSERT_NE(minimal_binding_mock_, nullptr);
        ON_CALL(*minimal_binding_mock_, GetBindingType()).WillByDefault(Return(BindingType::kLoLa));
        ON_CALL(*minimal_binding_mock_, VerifyAllMethodHandlersRegistered()).WillByDefault(Return(true));
    }

    void ExpectOfferService() noexcept
    {
        // Expecting that PrepareOffer gets called on the skeleton binding and both events which all return a valid
        // result
        EXPECT_CALL(*binding_mock_, PrepareOffer(_, _, _));
        EXPECT_CALL(*event_binding_mock_1_, PrepareOffer(_));
        EXPECT_CALL(*event_binding_mock_2_, PrepareOffer(_));
        EXPECT_CALL(*field_binding_mock_1_, PrepareOffer(_));
        EXPECT_CALL(*field_binding_mock_2_, PrepareOffer(_));
        EXPECT_CALL(service_discovery_mock_, OfferService(_));
    }

    void ExpectStopOfferService() noexcept
    {
        // The method handlers are stopped first, as they access the state of the events and fields that is torn down
        // by their PrepareStopOffer. Afterwards PrepareStopOffer is called on both events, both fields and the binding
        const ::testing::Expectation stop_method_handling = EXPECT_CALL(*binding_mock_, StopMethodHandling());
        EXPECT_CALL(*event_binding_mock_1_, PrepareStopOffer()).After(stop_method_handling);
        EXPECT_CALL(*event_binding_mock_2_, PrepareStopOffer()).After(stop_method_handling);
        EXPECT_CALL(*field_binding_mock_1_, PrepareStopOffer()).After(stop_method_handling);
        EXPECT_CALL(*field_binding_mock_2_, PrepareStopOffer()).After(stop_method_handling);
        EXPECT_CALL(*binding_mock_, PrepareStopOffer(_)).After(stop_method_handling);
        EXPECT_CALL(service_discovery_mock_, StopOfferService(_));
    }

    void ExpectMinimalOfferService() noexcept
    {
        // Expecting that PrepareOffer gets called on the skeleton binding and the single event which all return a
        // valid result
        EXPECT_CALL(*minimal_binding_mock_, PrepareOffer(_, _, _));
        EXPECT_CALL(*minimal_event_binding_mock__, PrepareOffer(_));
        EXPECT_CALL(service_discovery_mock_, OfferService(_));
    }

    void ExpectMinimalStopOfferService() noexcept
    {
        // PrepareStopOffer is called on the skeleton binding and the single event, after the method handlers stopped
        const ::testing::Expectation stop_method_handling = EXPECT_CALL(*minimal_binding_mock_, StopMethodHandling());
        EXPECT_CALL(*minimal_event_binding_mock__, PrepareStopOffer()).After(stop_method_handling);
        EXPECT_CALL(*minimal_binding_mock_, PrepareStopOffer(_)).After(stop_method_handling);
        EXPECT_CALL(service_discovery_mock_, StopOfferService(_));
    }

    const ServiceTypeDeployment type_deployment_{score::cpp::blank{}};
    const ServiceIdentifierType service_{make_ServiceIdentifierType("foo")};
    const ServiceInstanceDeployment no_instance_deployment_{
        service_,
        score::cpp::blank{},
        QualityType::kASIL_QM,
        InstanceSpecifier::Create(std::string{"abc/abc/TirePressurePort/no_instance"}).value()};
    const ServiceInstanceDeployment valid_instance_deployment_{
        service_,
        LolaServiceInstanceDeployment{LolaServiceInstanceId{0U}},
        QualityType::kASIL_QM,
        InstanceSpecifier::Create(std::string{"abc/abc/TirePressurePort/valid_instance"}).value()};
    const ServiceInstanceDeployment invalid_instance_deployment_{
        service_,
        LolaServiceInstanceDeployment{LolaServiceInstanceId{0U}},
        QualityType::kASIL_QM,
        InstanceSpecifier::Create(std::string{"abc/abc/TirePressurePort/invalid_instance"}).value()};

    ServiceDiscoveryMock service_discovery_mock_{};
    RuntimeMockGuard runtime_mock_guard_{};

    mock_binding::Skeleton* binding_mock_{nullptr};
    mock_binding::SkeletonEvent* event_binding_mock_1_{nullptr};
    mock_binding::SkeletonEvent* event_binding_mock_2_{nullptr};
    mock_binding::SkeletonEvent* field_binding_mock_1_{nullptr};
    mock_binding::SkeletonEvent* field_binding_mock_2_{nullptr};

    mock_binding::Skeleton* minimal_binding_mock_{nullptr};
    mock_binding::SkeletonEvent* minimal_event_binding_mock__{nullptr};

    SkeletonEventBindingFactoryMockGuard skeleton_event_binding_factory_mock_guard_{};
    SkeletonFieldBindingFactoryMockGuard skeleton_field_binding_factory_mock_guard_{};

    std::unique_ptr<MyDummySkeleton> skeleton_{nullptr};
    std::unique_ptr<MyMinimalSkeleton> simple_skeleton_{nullptr};
};

using SkeletonBaseCreationDeathTest = SkeletonBaseFixture;
TEST_F(SkeletonBaseCreationDeathTest, CreatingSkeletonTerminatesWhenBindingIsNullTerminates)
{
    std::unique_ptr<SkeletonBinding> skeleton_binding_null{nullptr};

    // When creating a Skeleton with a null binding
    // Then the program terminates
    EXPECT_DEATH(SkeletonBase(std::move(skeleton_binding_null), this->GetInstanceIdentifierWithValidBinding()), ".*");
}

using SkeletonBaseOfferFixture = SkeletonBaseFixture;
TEST_F(SkeletonBaseOfferFixture, OfferService)
{
    RecordProperty("Verifies", "SCR-5897815");
    RecordProperty("lobster-tracing", "Communication.SkeletonOfferService");  // SWS_CM_00101
    RecordProperty("Description", "Checks whether a service can be offered.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    // Given a constructed Skeleton with a valid identifier with two events and a field registered with the skeleton
    CreateSkeleton(GetInstanceIdentifierWithValidBinding());

    // Expecting that PrepareOffer gets called on the skeleton binding and each event
    ExpectOfferService();

    // and expecting that Send is called on the field event bindings with the initial value
    EXPECT_CALL(*field_binding_mock_1_, Allocate(_)).WillOnce(AllocateReturns(test_sample_buffer_1));
    EXPECT_CALL(*field_binding_mock_1_, Send(An<SampleAllocateePtr<void>>(), _))
        .WillOnce(SendCopyCheck(kInitialFieldValue));
    EXPECT_CALL(*field_binding_mock_2_, Allocate(_)).WillOnce(AllocateReturns(test_sample_buffer_2));
    EXPECT_CALL(*field_binding_mock_2_, Send(An<SampleAllocateePtr<void>>(), _))
        .WillOnce(SendCopyCheck(kInitialFieldValue2));

    // and the initial field values are set
    std::ignore = skeleton_->dummy_field.Update(kInitialFieldValue);
    std::ignore = skeleton_->dummy_field2.Update(kInitialFieldValue2);

    // When offering a Service
    const auto offer_result = skeleton_->OfferService();

    // Then no error is returned
    ASSERT_TRUE(offer_result.has_value());
}

TEST_F(SkeletonBaseOfferFixture, SecondOfferServiceCallWorks)
{
    // Given a constructed Skeleton with a valid identifier
    CreateMinimalSkeleton(GetInstanceIdentifierWithValidBinding());

    // Expecting that PrepareOffer gets called on the skeleton binding and the event
    ExpectMinimalOfferService();

    // When offering a Service twice
    const auto offer_result_1 = simple_skeleton_->OfferService();
    const auto offer_result_2 = simple_skeleton_->OfferService();

    // Then no error is returned for both calls
    ASSERT_TRUE(offer_result_1.has_value());
    ASSERT_TRUE(offer_result_2.has_value());
}

TEST_F(SkeletonBaseOfferFixture, OfferServiceNotifiesRegisteredMethodsThatServiceIsOffered)
{
    // Given a constructed Skeleton with a valid identifier and a method registered directly on it
    CreateMinimalSkeleton(GetInstanceIdentifierWithValidBinding());
    const std::string method_name{"dummy_method"};
    SkeletonMethodBase method{method_name, std::make_unique<mock_binding::SkeletonMethod>(), MethodType::kMethod};
    SkeletonBaseView{*simple_skeleton_}.RegisterMethod(method_name, method.GetReferenceToMoveable());

    // Expecting that the method is not yet offered
    ASSERT_FALSE(method.IsServiceOffered());

    // Expecting that PrepareOffer gets called on the skeleton binding and the event
    ExpectMinimalOfferService();

    // When offering a Service
    const auto offer_result = simple_skeleton_->OfferService();

    // Then no error is returned and the registered method is notified that the service is now offered
    ASSERT_TRUE(offer_result.has_value());
    EXPECT_TRUE(method.IsServiceOffered());
}

TEST_F(SkeletonBaseOfferFixture, OfferServiceFailsIfAllMethodsHaveNotBeenRegistered)
{
    // Given a constructed Skeleton with a valid identifier with two events and a field registered with the skeleton
    CreateSkeleton(GetInstanceIdentifierWithValidBinding());

    // Expecting that VerifyAllMethodHandlersRegistered is called which returns false
    EXPECT_CALL(*binding_mock_, VerifyAllMethodHandlersRegistered()).WillOnce(Return(false));

    // and the initial field value is set
    std::ignore = skeleton_->dummy_field.Update(kInitialFieldValue);
    std::ignore = skeleton_->dummy_field2.Update(kInitialFieldValue2);

    // When offering a Service
    const auto offer_result = skeleton_->OfferService();

    // Then kBindingFailure error is returned
    ASSERT_EQ(offer_result, MakeUnexpected(ComErrc::kBindingFailure));
}

TEST_F(SkeletonBaseOfferFixture, CallingPrepareOfferWhenSkeletonBindingPrepareOfferFailsReturnsError)
{
    RecordProperty("Verifies", "SCR-6222081, SCR-21856131");
    RecordProperty("lobster-tracing", "Communication.SkeletonOfferService");
    RecordProperty("Description",
                   "Checks that service offering returns error when binding prepare offer fails as no events will be "
                   "offered, which violates req.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    // Given a constructed Skeleton with a valid identifier
    CreateSkeleton(GetInstanceIdentifierWithValidBinding());

    // Expect that PrepareOffer fails when being called on the binding
    EXPECT_CALL(*binding_mock_, PrepareOffer(_, _, _))
        .WillOnce(Return(MakeUnexpected(ComErrc::kInvalidBindingInformation)));

    // When offering a Service
    const auto offer_result = skeleton_->OfferService();

    // Then the result contains an error that the binding failed
    ASSERT_FALSE(offer_result.has_value());
    ASSERT_EQ(offer_result.error(), ComErrc::kBindingFailure);
}

TEST_F(SkeletonBaseOfferFixture, PrepareStopOfferIsNotCalledWhenSkeletonBindingPrepareOfferReturnsError)
{
    // Given a constructed Skeleton with a valid identifier
    CreateSkeleton(GetInstanceIdentifierWithValidBinding());

    // Expect that PrepareOffer fails when being called on the binding
    EXPECT_CALL(*binding_mock_, PrepareOffer(_, _, _))
        .WillOnce(Return(MakeUnexpected(ComErrc::kInvalidBindingInformation)));

    // Expect that PrepareStopOffer is not called on the any bindings
    EXPECT_CALL(*binding_mock_, PrepareStopOffer(_)).Times(0);
    EXPECT_CALL(*event_binding_mock_1_, PrepareStopOffer()).Times(0);
    EXPECT_CALL(*event_binding_mock_2_, PrepareStopOffer()).Times(0);
    EXPECT_CALL(*field_binding_mock_1_, PrepareStopOffer()).Times(0);
    EXPECT_CALL(*field_binding_mock_2_, PrepareStopOffer()).Times(0);

    // When offering a Service
    score::cpp::ignore = skeleton_->OfferService();
}

TEST_F(SkeletonBaseOfferFixture, CallingPrepareOfferWhenEventBindingFailsReturnsError)
{
    RecordProperty("Verifies", "SCR-6222081, SCR-21856131");
    RecordProperty("lobster-tracing", "Communication.SkeletonOfferService");
    RecordProperty("Description",
                   "Checks that service offering returns error when event binding prepare offer fails as no events "
                   "will be offered, which violates req.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    // Given a constructed Skeleton with a valid identifier
    CreateSkeleton(GetInstanceIdentifierWithValidBinding());

    // Expect that PrepareOffer fails when being called on the first event binding in the unordered map (we don't know
    // the order of the map so we add possible expecations on both event bindings)
    EXPECT_CALL(*binding_mock_, PrepareOffer(_, _, _));
    EXPECT_CALL(*event_binding_mock_1_, PrepareOffer(_))
        .Times(AnyNumber())
        .WillRepeatedly(Return(MakeUnexpected(ComErrc::kInvalidBindingInformation)));
    EXPECT_CALL(*event_binding_mock_2_, PrepareOffer(_))
        .Times(AnyNumber())
        .WillRepeatedly(Return(MakeUnexpected(ComErrc::kInvalidBindingInformation)));

    // When offering a Service
    const auto offer_result = skeleton_->OfferService();

    // Then the result contains an error that the binding failed
    ASSERT_FALSE(offer_result.has_value());
    ASSERT_EQ(offer_result.error(), ComErrc::kBindingFailure);
}

TEST_F(SkeletonBaseOfferFixture,
       SkeletonAndOfferedEventBindingsBallPrepareStopOfferWhenSkeletonEventBindingPrepareOfferReturnsError)
{
    // Given a constructed Skeleton with a valid identifier
    CreateSkeleton(GetInstanceIdentifierWithValidBinding());

    // Expect that PrepareOffer fails on the second event binding
    EXPECT_CALL(*event_binding_mock_2_, PrepareOffer(_))
        .WillOnce(Return(MakeUnexpected(ComErrc::kInvalidBindingInformation)));

    // Expect that PrepareStopOffer is called on the first event binding and the skeleton binding, but not on the second
    EXPECT_CALL(*binding_mock_, PrepareStopOffer(_));
    EXPECT_CALL(*event_binding_mock_1_, PrepareStopOffer());
    EXPECT_CALL(*event_binding_mock_2_, PrepareStopOffer()).Times(0);

    // When offering a Service
    score::cpp::ignore = skeleton_->OfferService();
}

TEST_F(SkeletonBaseOfferFixture, CallingPrepareOfferWhenFieldValueNotSetReturnsError)
{
    RecordProperty("Verifies", "SCR-6222081, SCR-21856131");
    RecordProperty("lobster-tracing", "Communication.SkeletonOfferService");
    RecordProperty("Description",
                   "Checks, that service offering leads to termination, when binding prepare offer service fails as "
                   "no events will be offered, which violates req.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    // Given a constructed Skeleton with a valid identifier
    CreateSkeleton(GetInstanceIdentifierWithValidBinding());

    // When the intitial value of the field is not set

    // and when offering a Service
    const auto offer_result = skeleton_->OfferService();

    // Then the result contains an error that the initial value is not valid
    ASSERT_FALSE(offer_result.has_value());
    ASSERT_EQ(offer_result.error(), ComErrc::kFieldValueIsNotValid);
}

TEST_F(SkeletonBaseOfferFixture,
       SkeletonAndEventAndOfferedFieldBindingsCallPrepareStopOfferWhenSkeletonFieldBindingPrepareOfferReturnsError)
{
    // Given a constructed Skeleton with a valid identifier
    CreateSkeleton(GetInstanceIdentifierWithValidBinding());

    // Expect that PrepareOffer fails on the second field binding
    EXPECT_CALL(*field_binding_mock_2_, PrepareOffer(_))
        .WillOnce(Return(MakeUnexpected(ComErrc::kInvalidBindingInformation)));

    // Expect that PrepareStopOffer is called on the first field binding, both event bindings and the skeleton binding,
    // but not on the second field binding
    EXPECT_CALL(*binding_mock_, PrepareStopOffer(_));
    EXPECT_CALL(*event_binding_mock_1_, PrepareStopOffer());
    EXPECT_CALL(*event_binding_mock_2_, PrepareStopOffer());
    EXPECT_CALL(*field_binding_mock_1_, PrepareStopOffer());
    EXPECT_CALL(*field_binding_mock_2_, PrepareStopOffer()).Times(0);

    // and given the initial field values are set
    std::ignore = skeleton_->dummy_field.Update(kInitialFieldValue);
    std::ignore = skeleton_->dummy_field2.Update(kInitialFieldValue2);

    // When offering a Service
    score::cpp::ignore = skeleton_->OfferService();
}

TEST_F(SkeletonBaseOfferFixture, CallingPrepareOfferWhenFieldBindingFailsReturnsError)
{
    RecordProperty("Verifies", "SCR-6222081, SCR-21856131");
    RecordProperty("lobster-tracing", "Communication.SkeletonOfferService");
    RecordProperty("Description",
                   "Checks, that service offering leads to termination, when binding prepare offer service fails as "
                   "no events will be offered, which violates req.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    // Given a constructed Skeleton with a valid identifier
    CreateSkeleton(GetInstanceIdentifierWithValidBinding());

    // Expect that PrepareOffer fails when being called on the field binding
    EXPECT_CALL(*field_binding_mock_1_, PrepareOffer(_))
        .WillOnce(Return(MakeUnexpected(ComErrc::kInvalidBindingInformation)));

    // and the initial field values are set
    std::ignore = skeleton_->dummy_field.Update(kInitialFieldValue);
    std::ignore = skeleton_->dummy_field2.Update(kInitialFieldValue2);

    // and when offering a Service
    const auto offer_result = skeleton_->OfferService();

    // Then the result contains an error that the binding failed
    ASSERT_FALSE(offer_result.has_value());
    ASSERT_EQ(offer_result.error(), ComErrc::kBindingFailure);
}

TEST_F(SkeletonBaseOfferFixture, AllBindingsCallPrepareStopOfferWhenServiceDiscoveryPrepareOfferReturnsError)
{
    // Given a constructed Skeleton with a valid identifier
    CreateSkeleton(GetInstanceIdentifierWithValidBinding());

    // Expect that PrepareOffer fails on the service discovery binding
    EXPECT_CALL(service_discovery_mock_, OfferService(_))
        .WillOnce(Return(MakeUnexpected(ComErrc::kInvalidBindingInformation)));

    // Expect that PrepareStopOffer is called on all the bindings
    EXPECT_CALL(*binding_mock_, PrepareStopOffer(_));
    EXPECT_CALL(*event_binding_mock_1_, PrepareStopOffer());
    EXPECT_CALL(*event_binding_mock_2_, PrepareStopOffer());
    EXPECT_CALL(*field_binding_mock_1_, PrepareStopOffer());
    EXPECT_CALL(*field_binding_mock_2_, PrepareStopOffer());

    // and given the initial field values are set
    std::ignore = skeleton_->dummy_field.Update(kInitialFieldValue);
    std::ignore = skeleton_->dummy_field2.Update(kInitialFieldValue2);

    // When offering a Service
    score::cpp::ignore = skeleton_->OfferService();
}

using SkeletonBaseOfferDeathTest = SkeletonBaseOfferFixture;
TEST_F(SkeletonBaseOfferDeathTest, TerminateOnOfferWithNoBinding)
{
    RecordProperty("Verifies", "SCR-6222081, SCR-21856131");
    RecordProperty("Description",
                   "Checks, that service offering leads to termination without valid binding as no events will be "
                   "offered, which violates req.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    auto offer_unit_with_prepare_offering_failure = [this]() {
        // Given a constructed Skeleton with an in-valid identifier
        CreateSkeleton(GetInstanceIdentifierWithInvalidBinding());

        // When offering a Service expect termination
        EXPECT_DEATH({ score::cpp::ignore = skeleton_->OfferService(); }, ".*");
    };

    // Expect to die, when offering a Service without a valid binding
    EXPECT_DEATH(offer_unit_with_prepare_offering_failure(), ".*");
}

using SkeletonBaseStopOfferFixture = SkeletonBaseFixture;
TEST_F(SkeletonBaseStopOfferFixture, PrepareStopOffer)
{
    RecordProperty("Verifies", "SCR-5897820");  // SWS_CM_00111
    RecordProperty("lobster-tracing", "Communication.SkeletonStopOfferService");
    RecordProperty("Description", "Checks that PrepareStopOffer() actually stops a offered service");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    // Given a constructed Skeleton with a valid identifier with two events and a field registered with the skeleton
    CreateSkeleton(GetInstanceIdentifierWithValidBinding());

    // Expecting that PrepareOffer gets called on the skeleton binding and each event
    ExpectOfferService();

    // and expecting PrepareStopOffer is called on the skeleton binding and each event
    ExpectStopOfferService();

    // and expecting that Send is called on the event binding with the initial value
    EXPECT_CALL(*field_binding_mock_1_, Allocate(_)).WillOnce(AllocateReturns(test_sample_buffer_1));
    EXPECT_CALL(*field_binding_mock_1_, Send(An<SampleAllocateePtr<void>>(), _))
        .WillOnce(SendCopyCheck(kInitialFieldValue));
    EXPECT_CALL(*field_binding_mock_2_, Allocate(_)).WillOnce(AllocateReturns(test_sample_buffer_2));
    EXPECT_CALL(*field_binding_mock_2_, Send(An<SampleAllocateePtr<void>>(), _))
        .WillOnce(SendCopyCheck(kInitialFieldValue2));

    // and the initial field values are set
    std::ignore = skeleton_->dummy_field.Update(kInitialFieldValue);
    std::ignore = skeleton_->dummy_field2.Update(kInitialFieldValue2);

    // When offering a Service
    const auto offer_result = skeleton_->OfferService();

    // Then no error is returned
    ASSERT_TRUE(offer_result.has_value());

    // When stop offering a Service
    skeleton_->StopOfferService();
}

TEST_F(SkeletonBaseStopOfferFixture, StopOfferServiceNotifiesRegisteredMethodsThatServiceIsNoLongerOffered)
{
    // Given a constructed Skeleton with a valid identifier and a method registered directly on it
    CreateMinimalSkeleton(GetInstanceIdentifierWithValidBinding());
    const std::string method_name{"dummy_method"};
    SkeletonMethodBase method{method_name, std::make_unique<mock_binding::SkeletonMethod>(), MethodType::kMethod};
    SkeletonBaseView{*simple_skeleton_}.RegisterMethod(method_name, method.GetReferenceToMoveable());

    // Expecting that PrepareOffer and PrepareStopOffer get called on the skeleton binding and the event
    bool method_offered_while_handling_stopped{false};
    ON_CALL(*minimal_binding_mock_, StopMethodHandling()).WillByDefault([&]() {
        method_offered_while_handling_stopped = method.IsServiceOffered();
    });
    ExpectMinimalOfferService();
    ExpectMinimalStopOfferService();

    // When offering a Service
    const auto offer_result = simple_skeleton_->OfferService();
    ASSERT_TRUE(offer_result.has_value());
    ASSERT_TRUE(method.IsServiceOffered());

    // When stop offering the Service
    simple_skeleton_->StopOfferService();

    // Then the registered method was still marked as offered while the method handling was stopped
    EXPECT_TRUE(method_offered_while_handling_stopped);

    // and is notified afterwards that the service is no longer offered
    EXPECT_FALSE(method.IsServiceOffered());
}

using SkeletonBaseStopOfferDeathTest = SkeletonBaseFixture;
TEST_F(SkeletonBaseStopOfferDeathTest, StopOfferServiceWhileHoldingSampleAllocateePtrOfEventTerminates)
{
    // Given a constructed Skeleton with a valid identifier with one event registered with the skeleton
    CreateMinimalSkeleton(GetInstanceIdentifierWithValidBinding());

    // Expecting that PrepareOffer and PrepareStopOffer get called on the skeleton binding and the event
    ExpectMinimalOfferService();
    ExpectMinimalStopOfferService();

    // and that Allocate() is called once on the event binding, returning a ptr backed by a real tracker guard
    EXPECT_CALL(*minimal_event_binding_mock__, Allocate(_)).WillOnce([](SampleAllocateeGuard guard) {
        return MakeSampleAllocateePtr(mock_binding::SampleAllocateePtr{&test_sample_buffer_1, [](void*) noexcept {}},
                                      std::move(guard));
    });

    // and the service has been offered
    ASSERT_TRUE(simple_skeleton_->OfferService().has_value());

    // and a slot of the event has been allocated and is still held
    auto allocated_slot_result = simple_skeleton_->dummy_event.Allocate();
    ASSERT_TRUE(allocated_slot_result.has_value());

    // When the service is stop offered while the SampleAllocateePtr is still held
    // Then the application terminates before the bindings release the memory the SampleAllocateePtr points to
    EXPECT_DEATH(simple_skeleton_->StopOfferService(), "");

    // and once the SampleAllocateePtr is released, stop offering the service succeeds
    allocated_slot_result.value().reset();
    simple_skeleton_->StopOfferService();
}

TEST_F(SkeletonBaseStopOfferFixture, SecondStopOfferServiceCallWorks)
{
    // Given a constructed Skeleton with a valid identifier with one event registered with the skeleton
    CreateMinimalSkeleton(GetInstanceIdentifierWithValidBinding());

    // Expecting that PrepareOffer gets called on the skeleton binding and the event
    ExpectMinimalOfferService();

    // and expecting PrepareStopOffer is called on the skeleton binding and the event exactly once, even though
    // StopOfferService() is called twice
    ExpectMinimalStopOfferService();

    // When offering a Service
    const auto offer_result = simple_skeleton_->OfferService();

    // Then no error is returned
    ASSERT_TRUE(offer_result.has_value());

    // When stop offering a Service twice
    simple_skeleton_->StopOfferService();
    simple_skeleton_->StopOfferService();

    // Then no crash occurs and the bindings are only stop-offered once (verified via ExpectMinimalStopOfferService)
}

TEST_F(SkeletonBaseStopOfferFixture, StopOfferIsNotCalledIfServiceWasNotOffered)
{
    // Given a constructed Skeleton with a valid identifier with two events and a field registered with the skeleton
    CreateSkeleton(GetInstanceIdentifierWithValidBinding());

    // Expecting that PrepareStopOffer is not called on any event or field
    EXPECT_CALL(*event_binding_mock_1_, PrepareStopOffer()).Times(0);
    EXPECT_CALL(*event_binding_mock_1_, PrepareStopOffer()).Times(0);
    EXPECT_CALL(*field_binding_mock_1_, PrepareStopOffer()).Times(0);

    // and that the binding does not get un-initialized (PrepareStopOffer() called) and no method handling is stopped
    EXPECT_CALL(*binding_mock_, PrepareStopOffer(_)).Times(0);
    EXPECT_CALL(*binding_mock_, StopMethodHandling()).Times(0);

    // When stop offering a Service
    skeleton_->StopOfferService();

    // Or when destroying the skeleton
}

TEST_F(SkeletonBaseStopOfferFixture, StopOfferDoesNotDispatchToBindingsIfOfferFailed) {}

using SkeletonBaseMoveFixture = SkeletonBaseFixture;
TEST_F(SkeletonBaseOfferFixture, OfferServiceReturnsErrorWhenServiceDiscoveryOfferServiceFails)
{
    // Given a constructed Skeleton with a valid identifier with two events and a field registered with the skeleton
    CreateSkeleton(GetInstanceIdentifierWithValidBinding());

    // Expecting that when OfferService is called on the ServiceDiscovery binding an error is returned
    EXPECT_CALL(service_discovery_mock_, OfferService(_)).WillOnce(Return(MakeUnexpected(ComErrc::kBindingFailure)));

    // and the initial field values are set
    std::ignore = skeleton_->dummy_field.Update(kInitialFieldValue);
    std::ignore = skeleton_->dummy_field2.Update(kInitialFieldValue2);

    // When offering a Service
    const auto offer_result = skeleton_->OfferService();

    // Then an error is returned
    ASSERT_FALSE(offer_result.has_value());
    EXPECT_EQ(offer_result.error(), ComErrc::kBindingFailure);
}

DISABLE_WARNING_PUSH
DISABLE_WARNING_SELF_MOVE  // We intentionally test self move
TEST_F(SkeletonBaseMoveFixture, SelfMovingAssignmentDoesNotCauseIssues)
{
    // Given a constructed Skeleton with a valid identifier with two events and a field registered with the skeleton
    CreateSkeleton(GetInstanceIdentifierWithValidBinding());

    // Expecting that PrepareOffer gets called on the skeleton binding and each event
    ExpectOfferService();

    // and the initial field values are set
    std::ignore = skeleton_->dummy_field.Update(kInitialFieldValue);
    std::ignore = skeleton_->dummy_field2.Update(kInitialFieldValue2);

    // and given that the service was offered
    score::cpp::ignore = skeleton_->OfferService();

    // When move assigning the skeleton to itself
    *skeleton_ = std::move(*skeleton_);

    // Then no issues occur, and the skeleton remains valid
    ASSERT_NE(binding_mock_, nullptr);
    ASSERT_NE(event_binding_mock_1_, nullptr);
    ASSERT_NE(event_binding_mock_2_, nullptr);
    ASSERT_NE(field_binding_mock_1_, nullptr);
    ASSERT_NE(field_binding_mock_2_, nullptr);
}
DISABLE_WARNING_POP

TEST_F(SkeletonBaseOfferFixture, ServiceCanBeReOfferedAfterMoveConstructingService)
{
    RecordProperty("lobster-tracing", "Communication.SkeletonDestructor, Communication.SkeletonMoveSemantics");
    RecordProperty("Description",
                   "If the service provided by the skeleton is currently being offered at the time of the destruction, "
                   "the offering shall be stopped. And skeleton is move constructible");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    // Expect that both events and the field are created with mock bindings
    ExpectEventCreation(GetInstanceIdentifierWithValidBinding());

    // Given a constructed Skeleton with a valid identifier with two events and a field registered with the skeleton
    MyDummySkeleton skeleton(std::make_unique<mock_binding::Skeleton>(), GetInstanceIdentifierWithValidBinding());
    mock_binding::Skeleton& binding_mock = GetMockBinding(skeleton);

    ON_CALL(binding_mock, GetBindingType()).WillByDefault(Return(BindingType::kLoLa));
    ON_CALL(binding_mock, VerifyAllMethodHandlersRegistered()).WillByDefault(Return(true));

    // Expecting that PrepareOffer gets called on the skeleton binding and each event twice, each time OfferService is
    // called (i.e. total of 6)
    EXPECT_CALL(binding_mock, PrepareOffer(_, _, _)).Times(2);
    EXPECT_CALL(*event_binding_mock_1_, PrepareOffer(_)).Times(2);
    EXPECT_CALL(*event_binding_mock_2_, PrepareOffer(_)).Times(2);
    EXPECT_CALL(*field_binding_mock_1_, PrepareOffer(_)).Times(2);
    EXPECT_CALL(*field_binding_mock_2_, PrepareOffer(_)).Times(2);
    EXPECT_CALL(service_discovery_mock_, OfferService(_)).Times(2);

    // and expecting that Send is called on the event binding once with the initial value
    EXPECT_CALL(*field_binding_mock_1_, Allocate(_)).WillOnce(AllocateReturns(test_sample_buffer_1));
    EXPECT_CALL(*field_binding_mock_1_, Send(An<SampleAllocateePtr<void>>(), _))
        .WillOnce(SendCopyCheck(kInitialFieldValue));
    EXPECT_CALL(*field_binding_mock_2_, Allocate(_)).WillOnce(AllocateReturns(test_sample_buffer_2));
    EXPECT_CALL(*field_binding_mock_2_, Send(An<SampleAllocateePtr<void>>(), _))
        .WillOnce(SendCopyCheck(kInitialFieldValue2));

    // and the initial field values are set
    std::ignore = skeleton.dummy_field.Update(kInitialFieldValue);
    std::ignore = skeleton.dummy_field2.Update(kInitialFieldValue2);

    // When offering the Service
    const auto offer_result = skeleton.OfferService();

    // Then no error is returned
    ASSERT_TRUE(offer_result.has_value());

    // and when the move constructor is called
    MyDummySkeleton skeleton2{std::move(skeleton)};

    // Then after calling stop offering a Service
    skeleton2.StopOfferService();

    // When re-offering the second Service
    const auto offer_result_2 = skeleton2.OfferService();

    // Then no error is returned
    ASSERT_TRUE(offer_result_2.has_value());

    // and when the skeleton is destroyed
}

TEST_F(SkeletonBaseOfferFixture, ServiceCanBeReOfferedAfterCallingStopOfferService)
{
    int skeleton_offer_count{0};
    int event_offer_count{0};

    {
        // Expect that both events and the field are created with mock bindings
        ExpectEventCreation(GetInstanceIdentifierWithValidBinding());

        // Given a constructed Skeleton with a valid identifier with two events and a field registered with the skeleton
        MyDummySkeleton skeleton(std::make_unique<mock_binding::Skeleton>(), GetInstanceIdentifierWithValidBinding());
        mock_binding::Skeleton& binding_mock = GetMockBinding(skeleton);

        ON_CALL(binding_mock, GetBindingType()).WillByDefault(Return(BindingType::kLoLa));
        ON_CALL(binding_mock, VerifyAllMethodHandlersRegistered()).WillByDefault(Return(true));

        // Expecting that PrepareOffer gets called on the skeleton binding and each event twice
        EXPECT_CALL(binding_mock, PrepareOffer(_, _, _))
            .Times(2)
            .WillRepeatedly(Invoke([&skeleton_offer_count](
                                       SkeletonBinding::SkeletonEventBindings&,
                                       SkeletonBinding::SkeletonFieldBindings&,
                                       std::optional<SkeletonBinding::RegisterShmObjectTraceCallback>) -> Result<void> {
                skeleton_offer_count++;
                return {};
            }));
        EXPECT_CALL(*event_binding_mock_1_, PrepareOffer(_))
            .Times(2)
            .WillRepeatedly(Invoke([&event_offer_count]() -> Result<void> {
                event_offer_count++;
                return {};
            }));
        EXPECT_CALL(*event_binding_mock_2_, PrepareOffer(_))
            .Times(2)
            .WillRepeatedly(Invoke([&event_offer_count]() -> Result<void> {
                event_offer_count++;
                return {};
            }));
        EXPECT_CALL(*field_binding_mock_1_, PrepareOffer(_))
            .Times(2)
            .WillRepeatedly(Invoke([&event_offer_count]() -> Result<void> {
                event_offer_count++;
                return {};
            }));
        EXPECT_CALL(*field_binding_mock_2_, PrepareOffer(_))
            .Times(2)
            .WillRepeatedly(Invoke([&event_offer_count]() -> Result<void> {
                event_offer_count++;
                return {};
            }));
        EXPECT_CALL(service_discovery_mock_, OfferService(_)).Times(2);

        // and expecting that Send is called on the event binding with the initial value
        EXPECT_CALL(*field_binding_mock_1_, Allocate(_)).WillOnce(AllocateReturns(test_sample_buffer_1));
        EXPECT_CALL(*field_binding_mock_1_, Send(An<SampleAllocateePtr<void>>(), _))
            .WillOnce(SendCopyCheck(kInitialFieldValue));

        // and the initial field values are set
        std::ignore = skeleton.dummy_field.Update(kInitialFieldValue);
        std::ignore = skeleton.dummy_field2.Update(kInitialFieldValue2);

        // When offering the Service
        const auto offer_result = skeleton.OfferService();

        // Then no error is returned
        ASSERT_TRUE(offer_result.has_value());

        // Then PrepareOffer() is called on the skeleton and events the first time
        EXPECT_EQ(skeleton_offer_count, 1);
        EXPECT_EQ(event_offer_count, 4);

        // When stop offering a Service
        skeleton.StopOfferService();

        // When re-offering the Service
        const auto offer_result_2 = skeleton.OfferService();

        // Then no error is returned
        ASSERT_TRUE(offer_result_2.has_value());

        // Then PrepareOffer() is called on the skeleton and events the second time
        EXPECT_EQ(skeleton_offer_count, 2);
        EXPECT_EQ(event_offer_count, 8);

        // and when the skeleton is destroyed
    }
}

TEST_F(SkeletonBaseOfferFixture, NoStopOfferOnErrorIdentifier)
{
    const auto instance_identifier = GetInstanceIdentifierWithoutBinding();

    // Expect that the events and field bindings are never created
    EXPECT_CALL(skeleton_event_binding_factory_mock_guard_.factory_mock_,
                Create(instance_identifier, _, kDummyEventName, kTestSampleTypeSizeInfo))
        .Times(0);
    EXPECT_CALL(skeleton_event_binding_factory_mock_guard_.factory_mock_,
                Create(instance_identifier, _, kDummyEventName2, kTestSampleTypeSizeInfo))
        .Times(0);
    EXPECT_CALL(
        skeleton_field_binding_factory_mock_guard_.factory_mock_,
        CreateEventBinding(GetInstanceIdentifierWithoutBinding(), _, kDummyFieldName, kTestSampleTypeSizeInfo, _))
        .Times(0);

    // Given a constructed Skeleton with a invalid identifier
    CreateSkeleton(instance_identifier);

    // When stop offering a Service
    skeleton_->StopOfferService();
}

class MySkeleton : public SkeletonBase
{
  public:
    using SkeletonBase::SkeletonBase;

    const SkeletonBase::SkeletonEvents& GetEvents()
    {
        auto skeleton_view = SkeletonBaseView{*this};
        return skeleton_view.GetEvents();
    }

    const SkeletonBase::SkeletonFields& GetFields()
    {
        auto skeleton_view = SkeletonBaseView{*this};
        return skeleton_view.GetFields();
    }

    const SkeletonBase::SkeletonMethods& GetMethods()
    {
        auto skeleton_view = SkeletonBaseView{*this};
        return skeleton_view.GetMethods();
    }
};

class DummyField : public SkeletonFieldBase
{
  public:
    using SkeletonFieldBase::SkeletonFieldBase;

    bool IsInitialValueSaved() const noexcept override
    {
        return false;
    };
    Result<void> DoDeferredUpdate() noexcept override
    {
        return Result<void>{};
    };

    bool IsSetHandlerMissing() const noexcept override
    {
        return false;
    }

    Result<void> RegisterGetHandler() override
    {
        return {};
    }

    void NotifySetMethodServiceOffered(const bool is_offered) noexcept override
    {
        std::ignore = is_offered;
    }
};
const auto kServiceIdentifier = make_ServiceIdentifierType("foo", 13, 37);
const LolaServiceInstanceId kLolaInstanceId{23U};
constexpr std::uint16_t kServiceId{34U};

/// Note. Technically, these tests are testing internals of SkeletonBase. While we generally strive to test only the
/// public interface, we make an exception in this case since the reference updating of service elements is complex and
/// can lead to dangling references if not done correctly, which can be hard to test using the public interface alone.
class SkeletonBaseServiceElementReferencesFixture : public ::testing::Test
{
  public:
    const std::string event_name_0_{"event_name_0"};
    const std::string event_name_1_{"event_name_1"};
    const std::string field_name_0_{"field_name_0"};
    const std::string field_name_1_{"field_name_1"};
    const std::string method_name_0_{"method_name_0"};
    const std::string method_name_1_{"method_name_1"};

    ConfigurationStore config_store_{kInstanceSpecifier,
                                     kServiceIdentifier,
                                     QualityType::kASIL_QM,
                                     kServiceId,
                                     kLolaInstanceId};
    InstanceIdentifier instance_identifier_{config_store_.GetInstanceIdentifier()};
    HandleType handle_{config_store_.GetHandle()};

    mock_binding::Skeleton skeleton_binding_mock_{};
    MySkeleton skeleton_{std::make_unique<mock_binding::SkeletonFacade>(skeleton_binding_mock_), instance_identifier_};

    SkeletonEventBase event_0_{event_name_0_, std::nullopt, std::make_unique<mock_binding::SkeletonEvent>()};
    SkeletonEventBase event_1_{event_name_1_, std::nullopt, std::make_unique<mock_binding::SkeletonEvent>()};

    std::unique_ptr<SkeletonEventBase> field_event_dispatch_0_{
        std::make_unique<SkeletonEventBase>(field_name_0_,
                                            std::nullopt,
                                            std::make_unique<mock_binding::SkeletonEvent>())};
    std::unique_ptr<SkeletonEventBase> field_event_dispatch_1_{
        std::make_unique<SkeletonEventBase>(field_name_1_,
                                            std::nullopt,
                                            std::make_unique<mock_binding::SkeletonEvent>())};

    DummyField field_0_{field_name_0_, std::move(field_event_dispatch_0_)};
    DummyField field_1_{field_name_1_, std::move(field_event_dispatch_1_)};

    SkeletonMethodBase method_0_{method_name_0_, std::make_unique<mock_binding::SkeletonMethod>(), MethodType::kMethod};
    SkeletonMethodBase method_1_{method_name_1_, std::make_unique<mock_binding::SkeletonMethod>(), MethodType::kMethod};
};

TEST_F(SkeletonBaseServiceElementReferencesFixture, RegisteringServiceElementStoresReferenceInMap)
{
    // Given a valid MySkeleton object

    // When registering 2 Events, Fields and Methods
    SkeletonBaseView{skeleton_}.RegisterEvent(event_name_0_, event_0_.GetReferenceToMoveable());
    SkeletonBaseView{skeleton_}.RegisterEvent(event_name_1_, event_1_.GetReferenceToMoveable());
    SkeletonBaseView{skeleton_}.RegisterField(field_name_0_, field_0_.GetReferenceToMoveable());
    SkeletonBaseView{skeleton_}.RegisterField(field_name_1_, field_1_.GetReferenceToMoveable());
    SkeletonBaseView{skeleton_}.RegisterMethod(method_name_0_, method_0_.GetReferenceToMoveable());
    SkeletonBaseView{skeleton_}.RegisterMethod(method_name_1_, method_1_.GetReferenceToMoveable());

    // Then the skeleton's reference maps should contain references to the registered elements
    const auto& events = skeleton_.GetEvents();
    EXPECT_EQ(events.size(), 2U);
    EXPECT_EQ(&events.at(event_name_0_).get().Get(), &event_0_);
    EXPECT_EQ(&events.at(event_name_1_).get().Get(), &event_1_);

    const auto& fields = skeleton_.GetFields();
    EXPECT_EQ(fields.size(), 2U);
    EXPECT_EQ(&fields.at(field_name_0_).get().Get(), &field_0_);
    EXPECT_EQ(&fields.at(field_name_1_).get().Get(), &field_1_);

    const auto& methods = skeleton_.GetMethods();
    EXPECT_EQ(methods.size(), 2U);
    EXPECT_EQ(&methods.at(method_name_0_).get().Get(), &method_0_);
    EXPECT_EQ(&methods.at(method_name_1_).get().Get(), &method_1_);
}

TEST_F(SkeletonBaseServiceElementReferencesFixture, MoveConstructingUpdatesReferencesToServiceElements)
{
    // Given a valid MySkeleton object on which 2 Events, Fields and Methods were registered
    SkeletonBaseView{skeleton_}.RegisterEvent(event_name_0_, event_0_.GetReferenceToMoveable());
    SkeletonBaseView{skeleton_}.RegisterEvent(event_name_1_, event_1_.GetReferenceToMoveable());
    SkeletonBaseView{skeleton_}.RegisterField(field_name_0_, field_0_.GetReferenceToMoveable());
    SkeletonBaseView{skeleton_}.RegisterField(field_name_1_, field_1_.GetReferenceToMoveable());
    SkeletonBaseView{skeleton_}.RegisterMethod(method_name_0_, method_0_.GetReferenceToMoveable());
    SkeletonBaseView{skeleton_}.RegisterMethod(method_name_1_, method_1_.GetReferenceToMoveable());

    // When move constructing a new MySkeleton object
    MySkeleton moved_to_skeleton{std::move(skeleton_)};

    // Then the moved-to skeleton's reference maps should still contain references to the registered elements
    const auto& events = moved_to_skeleton.GetEvents();
    ASSERT_EQ(events.size(), 2U);
    EXPECT_EQ(&events.at(event_name_0_).get().Get(), &event_0_);
    EXPECT_EQ(&events.at(event_name_1_).get().Get(), &event_1_);

    const auto& fields = moved_to_skeleton.GetFields();
    ASSERT_EQ(fields.size(), 2U);
    EXPECT_EQ(&fields.at(field_name_0_).get().Get(), &field_0_);
    EXPECT_EQ(&fields.at(field_name_1_).get().Get(), &field_1_);

    const auto& methods = moved_to_skeleton.GetMethods();
    EXPECT_EQ(methods.size(), 2U);
    EXPECT_EQ(&methods.at(method_name_0_).get().Get(), &method_0_);
    EXPECT_EQ(&methods.at(method_name_1_).get().Get(), &method_1_);
}

TEST_F(SkeletonBaseServiceElementReferencesFixture, MoveAssigningUpdatesReferencesToServiceElements)
{

    RecordProperty("lobster-tracing", "Communication.SkeletonMoveSemantics");
    RecordProperty("Description", "Skeleton is move assignable");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    constexpr auto other_event_name{"other_event"};
    constexpr auto other_field_name{"other_field"};
    constexpr auto other_method_name{"other_method"};
    mock_binding::Skeleton skeleton_binding_mock{};

    // Given a valid MySkeleton object on which 2 Events, Fields and Methods were registered
    SkeletonBaseView{skeleton_}.RegisterEvent(event_name_0_, event_0_.GetReferenceToMoveable());
    SkeletonBaseView{skeleton_}.RegisterEvent(event_name_1_, event_1_.GetReferenceToMoveable());
    SkeletonBaseView{skeleton_}.RegisterField(field_name_0_, field_0_.GetReferenceToMoveable());
    SkeletonBaseView{skeleton_}.RegisterField(field_name_1_, field_1_.GetReferenceToMoveable());
    SkeletonBaseView{skeleton_}.RegisterMethod(method_name_0_, method_0_.GetReferenceToMoveable());
    SkeletonBaseView{skeleton_}.RegisterMethod(method_name_1_, method_1_.GetReferenceToMoveable());

    // and given a second valid MySkeleton object
    MySkeleton skeleton_2{std::make_unique<mock_binding::SkeletonFacade>(skeleton_binding_mock), instance_identifier_};

    // and given that an Event, Field and Method were registered on the second skeleton
    SkeletonEventBase event{other_event_name, std::nullopt, std::make_unique<mock_binding::SkeletonEvent>()};

    auto field_event_dispatch = std::make_unique<SkeletonEventBase>(
        other_field_name, std::nullopt, std::make_unique<mock_binding::SkeletonEvent>());

    DummyField field{other_field_name, std::move(field_event_dispatch)};

    SkeletonMethodBase method{other_method_name, std::make_unique<mock_binding::SkeletonMethod>(), MethodType::kMethod};
    SkeletonBaseView{skeleton_2}.RegisterEvent(other_event_name, event.GetReferenceToMoveable());
    SkeletonBaseView{skeleton_2}.RegisterField(other_field_name, field.GetReferenceToMoveable());
    SkeletonBaseView{skeleton_2}.RegisterMethod(other_method_name, method.GetReferenceToMoveable());

    // When move assigning the first MySkeleton object to the second
    skeleton_2 = std::move(skeleton_);

    // Then the second skeleton's reference maps should contain references to the first skeleton's registered elements
    const auto& events = skeleton_2.GetEvents();
    ASSERT_EQ(events.size(), 2U);
    EXPECT_EQ(&events.at(event_name_0_).get().Get(), &event_0_);
    EXPECT_EQ(&events.at(event_name_1_).get().Get(), &event_1_);

    const auto& fields = skeleton_2.GetFields();
    ASSERT_EQ(fields.size(), 2U);
    EXPECT_EQ(&fields.at(field_name_0_).get().Get(), &field_0_);
    EXPECT_EQ(&fields.at(field_name_1_).get().Get(), &field_1_);

    const auto& methods = skeleton_2.GetMethods();
    EXPECT_EQ(methods.size(), 2U);
    EXPECT_EQ(&methods.at(method_name_0_).get().Get(), &method_0_);
    EXPECT_EQ(&methods.at(method_name_1_).get().Get(), &method_1_);
}

TEST_F(SkeletonBaseServiceElementReferencesFixture, MoveAssigningToItselfDoesNotDoAnything)
{
    mock_binding::Skeleton skeleton_binding_mock{};

    // Given a valid MySkeleton object
    MySkeleton skeleton_2{std::make_unique<mock_binding::SkeletonFacade>(skeleton_binding_mock), instance_identifier_};

    // When move assigning the MySkeleton object to itself
    auto* other_name_same_skeleton_p = &skeleton_2;
    skeleton_2 = std::move(*other_name_same_skeleton_p);

    // Then nothing happens.
    // In case of self assignement we would want to know that actually nothing happens and no sideffects occur.
    // Abscence of sideeffects is not possible to test for. This test only validates that the self assignement branchcan
    // be taken without crash.
}

}  // namespace
}  // namespace score::mw::com::impl
