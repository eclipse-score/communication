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
#include "score/mw/com/impl/skeleton_event.h"

#include "score/mw/com/impl/mocking/skeleton_event_mock.h"
#include "score/mw/com/impl/mocking/test_type_utilities.h"
#include "score/mw/com/impl/runtime.h"
#include "score/mw/com/impl/runtime_mock.h"
#include "score/mw/com/impl/sample_allocatee_guard.h"
#include "score/mw/com/impl/test/binding_factory_resources.h"
#include "score/mw/com/impl/test/runtime_mock_guard.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>

namespace score::mw::com::impl
{
namespace
{

using ::testing::_;
using ::testing::An;
using ::testing::ByMove;
using ::testing::Invoke;
using ::testing::Return;
using ::testing::StrictMock;
using ::testing::WithArg;

using TestSampleType = std::uint8_t;

using std::string_view_literals::operator""sv;

constexpr auto kEventName = "Event1"sv;
constexpr memory::DataTypeSizeInfo kTestSampleTypeSizeInfo{sizeof(TestSampleType), alignof(TestSampleType)};

const auto kInstanceSpecifier = InstanceSpecifier::Create(std::string{"abc/abc/TirePressurePort"}).value();
const auto kServiceIdentifier = make_ServiceIdentifierType("foo", 13, 37);
std::uint16_t kInstanceId{23U};
const ServiceInstanceDeployment kDeploymentInfo{kServiceIdentifier,
                                                LolaServiceInstanceDeployment{LolaServiceInstanceId{kInstanceId}},
                                                QualityType::kASIL_QM,
                                                kInstanceSpecifier};
std::uint16_t kServiceId{34U};
const ServiceTypeDeployment kTypeDeployment{LolaServiceTypeDeployment{kServiceId}};
const auto kInstanceIdWithLolaBinding = make_InstanceIdentifier(kDeploymentInfo, kTypeDeployment);

TestSampleType test_sample_buffer{};

class MyDummySkeleton final : public SkeletonBase
{
  public:
    using SkeletonBase::SkeletonBase;

    SkeletonEvent<TestSampleType> my_dummy_event_{*this, kEventName};
};

TEST(SkeletonEventTest, NotCopyable)
{
    RecordProperty("lobster-tracing", "Communication.SkeletonEventCopySemantics");
    RecordProperty("Description", "Checks that class is neither copy-constructable nor copy-assignable.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");
    static_assert(!std::is_copy_constructible<SkeletonEvent<TestSampleType>>::value, "Is wrongly copyable");
    static_assert(!std::is_copy_assignable<SkeletonEvent<TestSampleType>>::value, "Is wrongly copyable");
}

TEST(SkeletonEventTest, IsMoveable)
{
    static_assert(std::is_move_constructible<SkeletonEvent<TestSampleType>>::value, "Is not move constructible");
    static_assert(std::is_move_assignable<SkeletonEvent<TestSampleType>>::value, "Is not move assignable");
}

TEST(SkeletonEventTest, SkeletonEventContainsPublicSampleType)
{
    RecordProperty("lobster-tracing", "Communication.SkeletonEventClassMemberTypeEventType");
    RecordProperty("Description",
                   "A SkeletonEvent contains a public member type EventType which denotes the type of the event.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    static_assert(std::is_same<typename SkeletonEvent<TestSampleType>::EventType, TestSampleType>::value,
                  "Incorrect EventType.");
}

TEST(SkeletonEventTest, ClassTypeDependsOnEventDataType)
{
    RecordProperty("lobster-tracing", "Communication.SkeletonEventClassDefinition");
    RecordProperty("Description", "SkeletonEvents with different event data types should be different classes.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    using FirstSkeletonEventType = SkeletonEvent<bool>;
    using SecondSkeletonEventType = SkeletonEvent<std::uint16_t>;
    static_assert(!std::is_same_v<FirstSkeletonEventType, SecondSkeletonEventType>,
                  "Class type does not depend on event data type");
}

TEST(SkeletonEventAllocateTest, CallingAllocateAfterPrepareOfferDispatchesToBinding)
{
    RecordProperty("Verifies", "SCR-21470600");
    RecordProperty("lobster-tracing", "Communication.SkeletonEventClassAllocate");
    RecordProperty("Description", "Checks that calling allocate after offer service dispatches to the binding.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    RuntimeMockGuard runtime_mock_guard{};
    ON_CALL(runtime_mock_guard.runtime_mock_, GetTracingFilterConfig()).WillByDefault(Return(nullptr));
    SkeletonEventBindingFactoryMockGuard skeleton_event_binding_factory_mock_guard{};

    // Expecting that a SkeletonEvent binding is created
    auto skeleton_event_binding_mock_ptr = std::make_unique<mock_binding::SkeletonEvent>();
    auto& skeleton_event_binding_mock = *skeleton_event_binding_mock_ptr;
    EXPECT_CALL(skeleton_event_binding_factory_mock_guard.factory_mock_,
                Create(kInstanceIdWithLolaBinding, _, kEventName, kTestSampleTypeSizeInfo))
        .WillOnce(Return(ByMove(std::move(skeleton_event_binding_mock_ptr))));

    // and that PrepareOffer() is called once on the event binding
    EXPECT_CALL(skeleton_event_binding_mock, PrepareOffer(_));

    // and that Allocate() is called once on the event binding
    EXPECT_CALL(skeleton_event_binding_mock, Allocate(_))
        .WillOnce(Return(ByMove(MakeFakeSampleAllocateePtr(&test_sample_buffer))));

    // Given a skeleton which has a mock skeleton-binding
    MyDummySkeleton unit{std::make_unique<mock_binding::Skeleton>(), kInstanceIdWithLolaBinding};

    // when PrepareOffer() is called on the event
    std::ignore = unit.my_dummy_event_.PrepareOffer();

    // and Allocate is called on the event.
    const auto allocated_slot_result = unit.my_dummy_event_.Allocate();

    // Then the allocated slot is valid
    ASSERT_TRUE(allocated_slot_result.has_value());
}

TEST(SkeletonEventAllocateTest, CallingAllocateBeforePrepareOfferReturnsError)
{
    RecordProperty("lobster-tracing", "Communication.SkeletonEventClassAllocate");
    RecordProperty("Description", "Checks that allocate before offer service returns an error.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    RuntimeMockGuard runtime_mock_guard{};
    ON_CALL(runtime_mock_guard.runtime_mock_, GetTracingFilterConfig()).WillByDefault(Return(nullptr));
    SkeletonEventBindingFactoryMockGuard skeleton_event_binding_factory_mock_guard{};

    // Expecting that a SkeletonEvent binding is created
    auto skeleton_event_binding_mock_ptr = std::make_unique<mock_binding::SkeletonEvent>();
    auto& skeleton_event_binding_mock = *skeleton_event_binding_mock_ptr;
    EXPECT_CALL(skeleton_event_binding_factory_mock_guard.factory_mock_,
                Create(kInstanceIdWithLolaBinding, _, kEventName, kTestSampleTypeSizeInfo))
        .WillOnce(Return(ByMove(std::move(skeleton_event_binding_mock_ptr))));

    // and that Allocate() is never called on the event binding
    EXPECT_CALL(skeleton_event_binding_mock, Allocate(_)).Times(0);

    // Given a skeleton which has a mock skeleton-binding
    MyDummySkeleton unit{std::make_unique<mock_binding::Skeleton>(), kInstanceIdWithLolaBinding};

    // and Allocate is called on the event before PrepareOffer
    const auto allocated_slot_result = unit.my_dummy_event_.Allocate();

    // Then the result contains an error the service has not been offered
    ASSERT_FALSE(allocated_slot_result.has_value());
    EXPECT_EQ(allocated_slot_result.error(), ComErrc::kNotOffered);
}

TEST(SkeletonEventAllocateTest, CallingAllocateAfterStopOfferReturnsError)
{
    RuntimeMockGuard runtime_mock_guard{};
    ON_CALL(runtime_mock_guard.runtime_mock_, GetTracingFilterConfig()).WillByDefault(Return(nullptr));
    SkeletonEventBindingFactoryMockGuard skeleton_event_binding_factory_mock_guard{};

    // Given that a SkeletonEvent binding is created
    auto skeleton_event_binding_mock_ptr = std::make_unique<mock_binding::SkeletonEvent>();
    auto& skeleton_event_binding_mock = *skeleton_event_binding_mock_ptr;
    EXPECT_CALL(skeleton_event_binding_factory_mock_guard.factory_mock_,
                Create(kInstanceIdWithLolaBinding, _, kEventName, kTestSampleTypeSizeInfo))
        .WillOnce(Return(ByMove(std::move(skeleton_event_binding_mock_ptr))));

    // Expecting that Allocate() is never called on the event binding
    EXPECT_CALL(skeleton_event_binding_mock, Allocate(_)).Times(0);

    // Given a skeleton which has a mock skeleton-binding which has been offered and stop offered
    MyDummySkeleton unit{std::make_unique<mock_binding::Skeleton>(), kInstanceIdWithLolaBinding};
    std::ignore = unit.my_dummy_event_.PrepareOffer();
    unit.my_dummy_event_.PrepareStopOffer();

    // When Allocate is called on the event
    const auto allocated_slot_result = unit.my_dummy_event_.Allocate();

    // Then the result contains an error the service has not been offered
    ASSERT_FALSE(allocated_slot_result.has_value());
    EXPECT_EQ(allocated_slot_result.error(), ComErrc::kNotOffered);
}

TEST(SkeletonEventAllocateDeathTest, DestroyingSkeletonEventWhileHoldingSampleAllocateePtrTerminates)
{
    RuntimeMockGuard runtime_mock_guard{};
    ON_CALL(runtime_mock_guard.runtime_mock_, GetTracingFilterConfig()).WillByDefault(Return(nullptr));
    SkeletonEventBindingFactoryMockGuard skeleton_event_binding_factory_mock_guard{};

    // Expecting that a SkeletonEvent binding is created
    auto skeleton_event_binding_mock_ptr = std::make_unique<mock_binding::SkeletonEvent>();
    auto& skeleton_event_binding_mock = *skeleton_event_binding_mock_ptr;
    EXPECT_CALL(skeleton_event_binding_factory_mock_guard.factory_mock_,
                Create(kInstanceIdWithLolaBinding, _, kEventName, kTestSampleTypeSizeInfo))
        .WillOnce(Return(ByMove(std::move(skeleton_event_binding_mock_ptr))));

    // and that PrepareOffer() is called once on the event binding
    EXPECT_CALL(skeleton_event_binding_mock, PrepareOffer(_));

    // and that Allocate() is called once on the event binding, returning a ptr backed by a real tracker guard
    EXPECT_CALL(skeleton_event_binding_mock, Allocate(_)).WillOnce([](SampleAllocateeGuard guard) {
        return MakeSampleAllocateePtr(mock_binding::SampleAllocateePtr{&test_sample_buffer, [](void*) noexcept {}},
                                      std::move(guard));
    });

    // Given a skeleton which has a mock skeleton-binding
    auto unit =
        std::make_unique<MyDummySkeleton>(std::make_unique<mock_binding::Skeleton>(), kInstanceIdWithLolaBinding);

    // and PrepareOffer() has been called on the event
    std::ignore = unit->my_dummy_event_.PrepareOffer();

    // and a slot has been allocated and is still held
    auto allocated_slot_result = unit->my_dummy_event_.Allocate();
    ASSERT_TRUE(allocated_slot_result.has_value());

    // When the SkeletonEvent is destroyed while the SampleAllocateePtr is still held
    // Then the application terminates
    EXPECT_DEATH(unit.reset(), "");
}

TEST(SkeletonEventAllocateTest, CallingAllocateAfterPrepareOfferWhenBindingFailsReturnsError)
{
    RecordProperty("lobster-tracing", "Communication.SkeletonEventClassAllocate");
    RecordProperty("Description",
                   "Checks that calling allocate after offer service propagates an error from the binding.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    RuntimeMockGuard runtime_mock_guard{};
    ON_CALL(runtime_mock_guard.runtime_mock_, GetTracingFilterConfig()).WillByDefault(Return(nullptr));
    SkeletonEventBindingFactoryMockGuard skeleton_event_binding_factory_mock_guard{};

    // Expecting that a SkeletonEvent binding is created
    auto skeleton_event_binding_mock_ptr = std::make_unique<mock_binding::SkeletonEvent>();
    auto& skeleton_event_binding_mock = *skeleton_event_binding_mock_ptr;
    EXPECT_CALL(skeleton_event_binding_factory_mock_guard.factory_mock_,
                Create(kInstanceIdWithLolaBinding, _, kEventName, kTestSampleTypeSizeInfo))
        .WillOnce(Return(ByMove(std::move(skeleton_event_binding_mock_ptr))));

    // and that PrepareOffer() is called once on the event binding
    EXPECT_CALL(skeleton_event_binding_mock, PrepareOffer(_));

    // and that Allocate() is called once on the event binding which returns an error
    EXPECT_CALL(skeleton_event_binding_mock, Allocate(_))
        .WillOnce(Return(ByMove(MakeUnexpected(ComErrc::kInvalidConfiguration))));

    // Given a skeleton which has a mock skeleton-binding
    MyDummySkeleton unit{std::make_unique<mock_binding::Skeleton>(), kInstanceIdWithLolaBinding};

    // when PrepareOffer() is called on the event
    std::ignore = unit.my_dummy_event_.PrepareOffer();

    // and Allocate is called on the event.
    const auto allocated_slot_result = unit.my_dummy_event_.Allocate();

    // Then the result contains an error the binding failed
    ASSERT_FALSE(allocated_slot_result.has_value());
    EXPECT_EQ(allocated_slot_result.error(), ComErrc::kBindingFailure);
}

TEST(SkeletonEventSendZeroCopyTest, CallingSendDispatchesToBinding)
{
    RecordProperty("Verifies", "SCR-21470600, SCR-21553623");
    RecordProperty("lobster-tracing",
                   "Communication.SkeletonEventClassZeroCopySend, Communication.SkeletonEventClassAllocate");
    RecordProperty("Description", "Checks that calling zero copy Send dispatches to the binding.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    RuntimeMockGuard runtime_mock_guard{};
    ON_CALL(runtime_mock_guard.runtime_mock_, GetTracingFilterConfig()).WillByDefault(Return(nullptr));
    SkeletonEventBindingFactoryMockGuard skeleton_event_binding_factory_mock_guard{};

    // Expecting that a SkeletonEvent binding is created
    auto skeleton_event_binding_mock_ptr = std::make_unique<mock_binding::SkeletonEvent>();
    auto& skeleton_event_binding_mock = *skeleton_event_binding_mock_ptr;
    EXPECT_CALL(skeleton_event_binding_factory_mock_guard.factory_mock_,
                Create(kInstanceIdWithLolaBinding, _, kEventName, kTestSampleTypeSizeInfo))
        .WillOnce(Return(ByMove(std::move(skeleton_event_binding_mock_ptr))));

    // and that PrepareOffer() is called once on the event binding
    EXPECT_CALL(skeleton_event_binding_mock, PrepareOffer(_));

    // and that Allocate() is called once on the event binding
    EXPECT_CALL(skeleton_event_binding_mock, Allocate(_))
        .WillOnce(Return(ByMove(MakeFakeSampleAllocateePtr(&test_sample_buffer))));

    // and that Send(SampleAllocateePtr) is called on the event binding with the expected value
    EXPECT_CALL(skeleton_event_binding_mock, Send(An<SampleAllocateePtr<void>>(), _))
        .WillOnce(WithArg<0>(Invoke([](SampleAllocateePtr<void> sample_ptr) -> Result<void> {
            EXPECT_EQ(*static_cast<TestSampleType*>(sample_ptr.Get()), 42);
            return {};
        })));

    // Given a skeleton which has a mock skeleton-binding
    MyDummySkeleton unit{std::make_unique<mock_binding::Skeleton>(), kInstanceIdWithLolaBinding};

    // when PrepareOffer() is called on the event
    std::ignore = unit.my_dummy_event_.PrepareOffer();

    // and Allocate is called on the event.
    auto allocated_slot_result = unit.my_dummy_event_.Allocate();

    // Then the result is valid
    ASSERT_TRUE(allocated_slot_result.has_value());
    auto allocated_slot = std::move(allocated_slot_result).value();

    // and when assigning a value to the slot
    *allocated_slot = 42;

    // When calling Send() on the event
    const auto send_result = unit.my_dummy_event_.Send(std::move(allocated_slot));

    // Then no error is returned
    ASSERT_TRUE(send_result.has_value());
}

TEST(SkeletonEventSendZeroCopyTest, CallingSendAfterStopOfferReturnsError)
{
    RuntimeMockGuard runtime_mock_guard{};
    ON_CALL(runtime_mock_guard.runtime_mock_, GetTracingFilterConfig()).WillByDefault(Return(nullptr));
    SkeletonEventBindingFactoryMockGuard skeleton_event_binding_factory_mock_guard{};

    // Given that a SkeletonEvent binding is created
    auto skeleton_event_binding_mock_ptr = std::make_unique<mock_binding::SkeletonEvent>();
    auto& skeleton_event_binding_mock = *skeleton_event_binding_mock_ptr;
    EXPECT_CALL(skeleton_event_binding_factory_mock_guard.factory_mock_,
                Create(kInstanceIdWithLolaBinding, _, kEventName, kTestSampleTypeSizeInfo))
        .WillOnce(Return(ByMove(std::move(skeleton_event_binding_mock_ptr))));

    // and that Allocate() is called once on the event binding
    ON_CALL(skeleton_event_binding_mock, Allocate(_))
        .WillByDefault(Return(ByMove(MakeFakeSampleAllocateePtr(&test_sample_buffer))));

    // Expecting that Send(SampleAllocateePtr) is not called on the event binding
    EXPECT_CALL(skeleton_event_binding_mock, Send(An<SampleAllocateePtr<void>>(), _)).Times(0);

    // Given a skeleton which has a mock skeleton-binding which has been offered
    MyDummySkeleton unit{std::make_unique<mock_binding::Skeleton>(), kInstanceIdWithLolaBinding};
    std::ignore = unit.my_dummy_event_.PrepareOffer();

    // and given that Allocate has been called on the event.
    auto allocated_slot_result = unit.my_dummy_event_.Allocate();
    ASSERT_TRUE(allocated_slot_result.has_value());
    auto allocated_slot = std::move(allocated_slot_result).value();

    // and then StopOffer is called
    unit.my_dummy_event_.PrepareStopOffer();

    // When calling Send() on the event
    const auto send_result = unit.my_dummy_event_.Send(std::move(allocated_slot));

    // Then an error is returned
    ASSERT_FALSE(send_result.has_value());
    EXPECT_EQ(send_result.error(), ComErrc::kNotOffered);
}

TEST(SkeletonEventSendZeroCopyTest, CallingSendWhenBindingFailsReturnsError)
{
    RecordProperty("lobster-tracing", "Communication.SkeletonEventClassZeroCopySend");
    RecordProperty("Description", "Checks that calling zero copy Send propagates an error from the binding.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    RuntimeMockGuard runtime_mock_guard{};
    ON_CALL(runtime_mock_guard.runtime_mock_, GetTracingFilterConfig()).WillByDefault(Return(nullptr));
    SkeletonEventBindingFactoryMockGuard skeleton_event_binding_factory_mock_guard{};

    // Expecting that a SkeletonEvent binding is created
    auto skeleton_event_binding_mock_ptr = std::make_unique<mock_binding::SkeletonEvent>();
    auto& skeleton_event_binding_mock = *skeleton_event_binding_mock_ptr;
    EXPECT_CALL(skeleton_event_binding_factory_mock_guard.factory_mock_,
                Create(kInstanceIdWithLolaBinding, _, kEventName, kTestSampleTypeSizeInfo))
        .WillOnce(Return(ByMove(std::move(skeleton_event_binding_mock_ptr))));

    // and that PrepareOffer() is called once on the event binding
    EXPECT_CALL(skeleton_event_binding_mock, PrepareOffer(_));

    // and that Allocate() is called once on the event binding
    EXPECT_CALL(skeleton_event_binding_mock, Allocate(_))
        .WillOnce(Return(ByMove(MakeFakeSampleAllocateePtr(&test_sample_buffer))));

    // and that Send(SampleAllocateePtr) is called on the event binding with the expected value
    EXPECT_CALL(skeleton_event_binding_mock, Send(An<SampleAllocateePtr<void>>(), _))
        .WillOnce(WithArg<0>(Invoke([](SampleAllocateePtr<void> sample_ptr) -> Result<void> {
            EXPECT_EQ(*static_cast<TestSampleType*>(sample_ptr.Get()), 42);
            return MakeUnexpected(ComErrc::kInvalidConfiguration);
        })));

    // Given a skeleton which has a mock skeleton-binding
    MyDummySkeleton unit{std::make_unique<mock_binding::Skeleton>(), kInstanceIdWithLolaBinding};

    // when PrepareOffer() is called on the event
    std::ignore = unit.my_dummy_event_.PrepareOffer();

    // and Allocate is called on the event.
    auto allocated_slot_result = unit.my_dummy_event_.Allocate();

    // Then the result is valid
    ASSERT_TRUE(allocated_slot_result.has_value());
    auto allocated_slot = std::move(allocated_slot_result).value();

    // and when assigning a value to the slot
    *allocated_slot = 42;

    // When calling Send() on the event
    const auto send_result = unit.my_dummy_event_.Send(std::move(allocated_slot));

    // Then the result contains an error that the binding failed
    ASSERT_FALSE(send_result.has_value());
    EXPECT_EQ(send_result.error(), ComErrc::kBindingFailure);
}

TEST(SkeletonEventTest, CallingSendAfterPrepareOfferDispatchesToBinding)
{
    RecordProperty("Verifies", "SCR-21553375");
    RecordProperty("lobster-tracing", "Communication.SkeletonEventClassSend");
    RecordProperty("Description", "Checks that calling Send after offer service dispatches to the binding.");
    RecordProperty("Description", "Checks whether allocated data is sent correctly");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    const TestSampleType test_value{42};

    RuntimeMockGuard runtime_mock_guard{};
    ON_CALL(runtime_mock_guard.runtime_mock_, GetTracingFilterConfig()).WillByDefault(Return(nullptr));
    SkeletonEventBindingFactoryMockGuard skeleton_event_binding_factory_mock_guard{};

    // Expecting that a SkeletonEvent binding is created
    auto skeleton_event_binding_mock_ptr = std::make_unique<mock_binding::SkeletonEvent>();
    auto& skeleton_event_binding_mock = *skeleton_event_binding_mock_ptr;
    EXPECT_CALL(skeleton_event_binding_factory_mock_guard.factory_mock_,
                Create(kInstanceIdWithLolaBinding, _, kEventName, kTestSampleTypeSizeInfo))
        .WillOnce(Return(ByMove(std::move(skeleton_event_binding_mock_ptr))));

    // and that PrepareOffer() is called once on the event binding
    EXPECT_CALL(skeleton_event_binding_mock, PrepareOffer(_));

    // and that Allocate() is called once on the event binding
    EXPECT_CALL(skeleton_event_binding_mock, Allocate(_))
        .WillOnce(Return(ByMove(MakeFakeSampleAllocateePtr(&test_sample_buffer))));

    // and that Send(SampleAllocateePtr) is called once on the event binding with the copied value
    EXPECT_CALL(skeleton_event_binding_mock, Send(An<SampleAllocateePtr<void>>(), _))
        .WillOnce(WithArg<0>(Invoke([&test_value](SampleAllocateePtr<void> sample_ptr) -> Result<void> {
            EXPECT_EQ(*static_cast<TestSampleType*>(sample_ptr.Get()), test_value);
            return {};
        })));

    // Given a skeleton which has a mock skeleton-binding
    MyDummySkeleton unit{std::make_unique<mock_binding::Skeleton>(), kInstanceIdWithLolaBinding};

    // when PrepareOffer() is called on the event
    std::ignore = unit.my_dummy_event_.PrepareOffer();

    // and when calling Send() on the event
    const auto send_result = unit.my_dummy_event_.Send(test_value);

    // Then no error is returned
    ASSERT_TRUE(send_result.has_value());
}

TEST(SkeletonEventSendWithCopyTest, CallingSendBeforePrepareOfferReturnsError)
{
    RecordProperty("lobster-tracing", "Communication.SkeletonEventClassSend");
    RecordProperty("Description", "Checks that calling Send before offer service returns an error.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    const TestSampleType test_value{42};

    RuntimeMockGuard runtime_mock_guard{};
    ON_CALL(runtime_mock_guard.runtime_mock_, GetTracingFilterConfig()).WillByDefault(Return(nullptr));
    SkeletonEventBindingFactoryMockGuard skeleton_event_binding_factory_mock_guard{};

    // Expecting that a SkeletonEvent binding is created
    auto skeleton_event_binding_mock_ptr = std::make_unique<mock_binding::SkeletonEvent>();
    auto& skeleton_event_binding_mock = *skeleton_event_binding_mock_ptr;
    EXPECT_CALL(skeleton_event_binding_factory_mock_guard.factory_mock_,
                Create(kInstanceIdWithLolaBinding, _, kEventName, kTestSampleTypeSizeInfo))
        .WillOnce(Return(ByMove(std::move(skeleton_event_binding_mock_ptr))));

    // and that PrepareOffer() is never called on the event binding
    EXPECT_CALL(skeleton_event_binding_mock, PrepareOffer(_)).Times(0);

    // and that Allocate() is never called on the event binding
    EXPECT_CALL(skeleton_event_binding_mock, Allocate(_)).Times(0);

    // and that Send() is never called on the event binding
    EXPECT_CALL(skeleton_event_binding_mock, Send(An<SampleAllocateePtr<void>>(), _)).Times(0);

    // Given a skeleton which has a mock skeleton-binding
    MyDummySkeleton unit{std::make_unique<mock_binding::Skeleton>(), kInstanceIdWithLolaBinding};

    // When calling Send() on the event before PrepareOffer
    const auto send_result = unit.my_dummy_event_.Send(test_value);

    // Then the result contains an error that the event has not been offered
    ASSERT_FALSE(send_result.has_value());
    EXPECT_EQ(send_result.error(), ComErrc::kNotOffered);
}

TEST(SkeletonEventSendWithCopyTest, CallingSendAfterStopOfferReturnsError)
{
    const TestSampleType test_value{42};

    RuntimeMockGuard runtime_mock_guard{};
    ON_CALL(runtime_mock_guard.runtime_mock_, GetTracingFilterConfig()).WillByDefault(Return(nullptr));
    SkeletonEventBindingFactoryMockGuard skeleton_event_binding_factory_mock_guard{};

    // Given that a SkeletonEvent binding is created
    auto skeleton_event_binding_mock_ptr = std::make_unique<mock_binding::SkeletonEvent>();
    auto& skeleton_event_binding_mock = *skeleton_event_binding_mock_ptr;
    EXPECT_CALL(skeleton_event_binding_factory_mock_guard.factory_mock_,
                Create(kInstanceIdWithLolaBinding, _, kEventName, kTestSampleTypeSizeInfo))
        .WillOnce(Return(ByMove(std::move(skeleton_event_binding_mock_ptr))));

    // Expecting that Allocate() is never called on the event binding
    EXPECT_CALL(skeleton_event_binding_mock, Allocate(_)).Times(0);

    // Expecting that Send() is never called on the event binding
    EXPECT_CALL(skeleton_event_binding_mock, Send(An<SampleAllocateePtr<void>>(), _)).Times(0);

    // Given a skeleton which has a mock skeleton-binding which has been offered and stop offered
    MyDummySkeleton unit{std::make_unique<mock_binding::Skeleton>(), kInstanceIdWithLolaBinding};
    std::ignore = unit.my_dummy_event_.PrepareOffer();
    unit.my_dummy_event_.PrepareStopOffer();

    // When calling Send() on the event
    const auto send_result = unit.my_dummy_event_.Send(test_value);

    // Then the result contains an error that the event has not been offered
    ASSERT_FALSE(send_result.has_value());
    EXPECT_EQ(send_result.error(), ComErrc::kNotOffered);
}

TEST(SkeletonEventSendWithCopyTest, CallingSendAfterPrepareOfferWhenBindingFailsReturnsError)
{
    RecordProperty("lobster-tracing", "Communication.SkeletonEventClassSend");
    RecordProperty("Description", "Checks that calling Send after offer service propagates an error from the binding.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    const TestSampleType test_value{42};

    RuntimeMockGuard runtime_mock_guard{};
    ON_CALL(runtime_mock_guard.runtime_mock_, GetTracingFilterConfig()).WillByDefault(Return(nullptr));
    SkeletonEventBindingFactoryMockGuard skeleton_event_binding_factory_mock_guard{};

    // Expecting that a SkeletonEvent binding is created
    auto skeleton_event_binding_mock_ptr = std::make_unique<mock_binding::SkeletonEvent>();
    auto& skeleton_event_binding_mock = *skeleton_event_binding_mock_ptr;
    EXPECT_CALL(skeleton_event_binding_factory_mock_guard.factory_mock_,
                Create(kInstanceIdWithLolaBinding, _, kEventName, kTestSampleTypeSizeInfo))
        .WillOnce(Return(ByMove(std::move(skeleton_event_binding_mock_ptr))));

    // and that PrepareOffer() is called once on the event binding
    EXPECT_CALL(skeleton_event_binding_mock, PrepareOffer(_));

    // and that Allocate() is called once on the event binding
    EXPECT_CALL(skeleton_event_binding_mock, Allocate(_))
        .WillOnce(Return(ByMove(MakeFakeSampleAllocateePtr(&test_sample_buffer))));

    // and that Send() is called once on the event binding which returns an error
    EXPECT_CALL(skeleton_event_binding_mock, Send(An<SampleAllocateePtr<void>>(), _))
        .WillOnce(Return(MakeUnexpected(ComErrc::kInvalidConfiguration)));

    // Given a skeleton which has a mock skeleton-binding
    MyDummySkeleton unit{std::make_unique<mock_binding::Skeleton>(), kInstanceIdWithLolaBinding};

    // when PrepareOffer() is called on the event
    std::ignore = unit.my_dummy_event_.PrepareOffer();

    // and when calling Send() on the event
    const auto send_result = unit.my_dummy_event_.Send(test_value);

    // Then the result contains an error that the binding failed
    ASSERT_FALSE(send_result.has_value());
    EXPECT_EQ(send_result.error(), ComErrc::kBindingFailure);
}

TEST(SkeletonEventSendWithCopyTest, CallingCopySendAfterPrepareOfferWhenInternalAllocateFailsReturnsError)
{
    const TestSampleType test_value{42};

    RuntimeMockGuard runtime_mock_guard{};
    ON_CALL(runtime_mock_guard.runtime_mock_, GetTracingFilterConfig()).WillByDefault(Return(nullptr));
    SkeletonEventBindingFactoryMockGuard skeleton_event_binding_factory_mock_guard{};

    // Expecting that a SkeletonEvent binding is created
    auto skeleton_event_binding_mock_ptr = std::make_unique<mock_binding::SkeletonEvent>();
    auto& skeleton_event_binding_mock = *skeleton_event_binding_mock_ptr;
    EXPECT_CALL(skeleton_event_binding_factory_mock_guard.factory_mock_,
                Create(kInstanceIdWithLolaBinding, _, kEventName, kTestSampleTypeSizeInfo))
        .WillOnce(Return(ByMove(std::move(skeleton_event_binding_mock_ptr))));

    // and that PrepareOffer() is called once on the event binding
    EXPECT_CALL(skeleton_event_binding_mock, PrepareOffer(_));

    // and that Allocate() is called once on the event binding within the send with copy call which returns an error
    EXPECT_CALL(skeleton_event_binding_mock, Allocate(_))
        .WillOnce(Return(ByMove(MakeUnexpected(ComErrc::kInvalidConfiguration))));

    // and that Send() is never called on the event binding
    EXPECT_CALL(skeleton_event_binding_mock, Send(An<SampleAllocateePtr<void>>(), _)).Times(0);

    // Given a skeleton which has a mock skeleton-binding
    MyDummySkeleton unit{std::make_unique<mock_binding::Skeleton>(), kInstanceIdWithLolaBinding};

    // when PrepareOffer() is called on the event
    std::ignore = unit.my_dummy_event_.PrepareOffer();

    // and when calling Send with copy on the event
    const auto send_result = unit.my_dummy_event_.Send(test_value);

    // Then the result contains an error that the binding failed
    ASSERT_FALSE(send_result.has_value());
    EXPECT_EQ(send_result.error(), ComErrc::kBindingFailure);
}

TEST(SkeletonEventTest, SkeletonEventsRegisterThemselvesWithSkeleton)
{
    RuntimeMockGuard runtime_mock_guard{};
    ON_CALL(runtime_mock_guard.runtime_mock_, GetTracingFilterConfig()).WillByDefault(Return(nullptr));

    // Expecting that the SkeletonEventBindingFactory returns a valid binding
    SkeletonEventBindingFactoryMockGuard skeleton_event_binding_factory_mock_guard{};
    EXPECT_CALL(skeleton_event_binding_factory_mock_guard.factory_mock_,
                Create(kInstanceIdWithLolaBinding, _, kEventName, kTestSampleTypeSizeInfo))
        .WillOnce(Return(ByMove(std::make_unique<mock_binding::SkeletonEvent>())));

    // Given a skeleton which has a mock skeleton-binding
    MyDummySkeleton unit{std::make_unique<mock_binding::Skeleton>(), kInstanceIdWithLolaBinding};

    // Expect that the event map stored in the skeleton
    const auto& events = SkeletonBaseView{unit}.GetEvents();

    // contains a single event
    ASSERT_EQ(events.size(), 1);

    const auto event_name = events.begin()->first;
    const auto& event = events.begin()->second.get();

    // the name corresponds to the correct event name
    EXPECT_EQ(event_name, kEventName);

    // and the event in the map corresponds to the correct skeleton event address
    EXPECT_EQ(&event.Get(), &unit.my_dummy_event_);
}

TEST(SkeletonEventTest, MovingConstructingSkeletonUpdatesEventMapReference)
{
    RuntimeMockGuard runtime_mock_guard{};
    ON_CALL(runtime_mock_guard.runtime_mock_, GetTracingFilterConfig()).WillByDefault(Return(nullptr));

    // Expecting that the SkeletonEventBindingFactory returns a valid binding
    SkeletonEventBindingFactoryMockGuard skeleton_event_binding_factory_mock_guard{};
    EXPECT_CALL(skeleton_event_binding_factory_mock_guard.factory_mock_,
                Create(kInstanceIdWithLolaBinding, _, kEventName, kTestSampleTypeSizeInfo))
        .WillOnce(Return(ByMove(std::make_unique<mock_binding::SkeletonEvent>())));

    // Given a skeleton which has a mock skeleton-binding
    MyDummySkeleton unit{std::make_unique<mock_binding::Skeleton>(), kInstanceIdWithLolaBinding};

    MyDummySkeleton unit2{std::move(unit)};

    // Expect that the event map stored in the skeleton
    const auto& events = SkeletonBaseView{unit2}.GetEvents();

    // contains a single event
    ASSERT_EQ(events.size(), 1);

    const auto event_name = events.begin()->first;
    const auto& event = events.begin()->second.get();

    // the name corresponds to the correct event name
    EXPECT_EQ(event_name, kEventName);

    // and the event in the map corresponds to the new skeleton event address
    EXPECT_EQ(&event.Get(), &unit2.my_dummy_event_);
}

TEST(SkeletonEventTest, MovingAssigningSkeletonUpdatesEventMapReference)
{
    RuntimeMockGuard runtime_mock_guard{};
    ON_CALL(runtime_mock_guard.runtime_mock_, GetTracingFilterConfig()).WillByDefault(Return(nullptr));

    ServiceIdentifierType service{make_ServiceIdentifierType("foo2", 1U, 0U)};
    const ServiceInstanceDeployment instance_deployment{
        service,
        LolaServiceInstanceDeployment{LolaServiceInstanceId{kInstanceId}},
        QualityType::kASIL_QM,
        kInstanceSpecifier};
    InstanceIdentifier identifier2{make_InstanceIdentifier(instance_deployment, kTypeDeployment)};

    // Expecting that the SkeletonEventBindingFactory returns a valid binding for both Skeletons
    SkeletonEventBindingFactoryMockGuard skeleton_event_binding_factory_mock_guard{};
    EXPECT_CALL(skeleton_event_binding_factory_mock_guard.factory_mock_,
                Create(kInstanceIdWithLolaBinding, _, kEventName, kTestSampleTypeSizeInfo))
        .WillOnce(Return(ByMove(std::make_unique<mock_binding::SkeletonEvent>())));
    EXPECT_CALL(skeleton_event_binding_factory_mock_guard.factory_mock_,
                Create(identifier2, _, kEventName, kTestSampleTypeSizeInfo))
        .WillOnce(Return(ByMove(std::make_unique<mock_binding::SkeletonEvent>())));

    // Given a skeleton which has a mock skeleton-binding
    MyDummySkeleton unit{std::make_unique<mock_binding::Skeleton>(), kInstanceIdWithLolaBinding};

    MyDummySkeleton unit2{std::make_unique<mock_binding::Skeleton>(), identifier2};

    unit2 = std::move(unit);

    // Expect that the event map stored in the skeleton
    const auto& events = SkeletonBaseView{unit2}.GetEvents();

    // contains a single event
    ASSERT_EQ(events.size(), 1);

    const auto event_name = events.begin()->first;
    const auto& event = events.begin()->second.get();

    // the name corresponds to the correct event name
    EXPECT_EQ(event_name, kEventName);

    // and the event in the map corresponds to the new skeleton event address
    EXPECT_EQ(&event.Get(), &unit2.my_dummy_event_);
}

TEST(SkeletonEventTest, ConstructingWithNullBindingFromFactoryDoesNotCreateBinding)
{
    RuntimeMockGuard runtime_mock_guard{};
    ON_CALL(runtime_mock_guard.runtime_mock_, GetTracingFilterConfig()).WillByDefault(Return(nullptr));
    SkeletonEventBindingFactoryMockGuard skeleton_event_binding_factory_mock_guard{};

    // Expecting that the binding factory is unable to create a binding
    EXPECT_CALL(skeleton_event_binding_factory_mock_guard.factory_mock_,
                Create(kInstanceIdWithLolaBinding, _, kEventName, kTestSampleTypeSizeInfo))
        .WillOnce(Return(ByMove(std::unique_ptr<SkeletonEventBinding>{})));

    // When constructing a skeleton with an event
    MyDummySkeleton unit{std::make_unique<mock_binding::Skeleton>(), kInstanceIdWithLolaBinding};

    // Then the event has no binding
    EXPECT_EQ(SkeletonEventView<TestSampleType>{unit.my_dummy_event_}.GetBinding(), nullptr);
}

TEST(SkeletonEventGetLatestSampleTest, CallingGetLatestSampleDispatchesToBinding)
{
    RuntimeMockGuard runtime_mock_guard{};
    ON_CALL(runtime_mock_guard.runtime_mock_, GetTracingFilterConfig()).WillByDefault(Return(nullptr));
    SkeletonEventBindingFactoryMockGuard skeleton_event_binding_factory_mock_guard{};

    // Expecting that a SkeletonEvent binding is created
    auto skeleton_event_binding_mock_ptr = std::make_unique<mock_binding::SkeletonEvent>();
    auto& skeleton_event_binding_mock = *skeleton_event_binding_mock_ptr;
    ON_CALL(skeleton_event_binding_factory_mock_guard.factory_mock_,
            Create(kInstanceIdWithLolaBinding, _, kEventName, kTestSampleTypeSizeInfo))
        .WillByDefault(Return(ByMove(std::move(skeleton_event_binding_mock_ptr))));

    // and that GetLatestSample() is called once on the event binding which returns a valid sample
    TestSampleType expected_sample_value{42U};
    EXPECT_CALL(skeleton_event_binding_mock, GetLatestSample(QualityType::kASIL_QM))
        .WillOnce(Return(ByMove(SamplePtr<void>{mock_binding::SamplePtr{&expected_sample_value, [](void*) noexcept {}},
                                                SampleReferenceGuard{}})));

    // Given a skeleton which has a mock skeleton-binding
    MyDummySkeleton unit{std::make_unique<mock_binding::Skeleton>(), kInstanceIdWithLolaBinding};

    // When calling GetLatestSample on the event
    const auto latest_sample_result =
        SkeletonEventView<TestSampleType>{unit.my_dummy_event_}.GetLatestSample(QualityType::kASIL_QM);

    // Then the result is valid and contains the sample from the binding
    ASSERT_TRUE(latest_sample_result.has_value());
    EXPECT_EQ(*latest_sample_result.value(), expected_sample_value);
}

TEST(SkeletonEventGetLatestSampleTest, GetLatestSamplePropagatesErrorFromBinding)
{
    RuntimeMockGuard runtime_mock_guard{};
    ON_CALL(runtime_mock_guard.runtime_mock_, GetTracingFilterConfig()).WillByDefault(Return(nullptr));
    SkeletonEventBindingFactoryMockGuard skeleton_event_binding_factory_mock_guard{};

    // Expecting that a SkeletonEvent binding is created
    auto skeleton_event_binding_mock_ptr = std::make_unique<mock_binding::SkeletonEvent>();
    auto& skeleton_event_binding_mock = *skeleton_event_binding_mock_ptr;
    ON_CALL(skeleton_event_binding_factory_mock_guard.factory_mock_,
            Create(kInstanceIdWithLolaBinding, _, kEventName, kTestSampleTypeSizeInfo))
        .WillByDefault(Return(ByMove(std::move(skeleton_event_binding_mock_ptr))));

    // and that GetLatestSample() is called once on the event binding which returns an error
    EXPECT_CALL(skeleton_event_binding_mock, GetLatestSample(QualityType::kASIL_QM))
        .WillOnce(Return(ByMove(MakeUnexpected(ComErrc::kBindingFailure))));

    // Given a skeleton which has a mock skeleton-binding
    MyDummySkeleton unit{std::make_unique<mock_binding::Skeleton>(), kInstanceIdWithLolaBinding};

    // When calling GetLatestSample on the event
    const auto latest_sample_result =
        SkeletonEventView<TestSampleType>{unit.my_dummy_event_}.GetLatestSample(QualityType::kASIL_QM);

    // Then the result contains an error that the binding failed
    ASSERT_FALSE(latest_sample_result.has_value());
    EXPECT_EQ(latest_sample_result.error(), ComErrc::kBindingFailure);
}

TEST(SkeletonEventTest, ConstructingWithNullBindingCreatesEventWithoutBinding)
{
    RuntimeMockGuard runtime_mock_guard{};
    ON_CALL(runtime_mock_guard.runtime_mock_, GetTracingFilterConfig()).WillByDefault(Return(nullptr));

    // Given a skeleton which has a mock skeleton-binding
    SkeletonBase skeleton{std::make_unique<mock_binding::Skeleton>(), kInstanceIdWithLolaBinding};

    // When constructing an event with an injected null binding
    SkeletonEvent<TestSampleType> unit{skeleton, kEventName, nullptr};

    // Then the event has no binding
    EXPECT_EQ(SkeletonEventView<TestSampleType>{unit}.GetBinding(), nullptr);
}

TEST(SkeletonEventTest, PrepareOfferProvidesSampleInitializer)
{
    RuntimeMockGuard runtime_mock_guard{};
    ON_CALL(runtime_mock_guard.runtime_mock_, GetTracingFilterConfig()).WillByDefault(Return(nullptr));

    auto binding_ptr = std::make_unique<mock_binding::SkeletonEvent>();
    auto& binding_mock = *binding_ptr;

    // Expecting that PrepareOffer() receives an initialize-sample callback which is invoked on storage that
    // initially holds a non-default value.
    EXPECT_CALL(binding_mock, PrepareOffer(_)).WillOnce([](const auto& initialize_sample_callback) {
        EXPECT_TRUE(initialize_sample_callback.has_value());
        if (initialize_sample_callback.has_value())
        {
            TestSampleType storage{static_cast<TestSampleType>(0xFF)};

            (*initialize_sample_callback)(&storage);

            EXPECT_EQ(storage, TestSampleType{});
        }
        return Result<void>{};
    });

    // Given a skeleton which has a mock skeleton-binding and an event with an injected binding
    SkeletonBase skeleton{std::make_unique<mock_binding::Skeleton>(), kInstanceIdWithLolaBinding};
    SkeletonEvent<TestSampleType> unit{skeleton, kEventName, std::move(binding_ptr)};

    // When offering the event
    const auto prepare_offer_result = unit.PrepareOffer();

    // Then the offer succeeds
    EXPECT_TRUE(prepare_offer_result.has_value());
}

TEST(SkeletonEventTest, InjectedMockReceivesSendAndAllocateCalls)
{
    const TestSampleType expected_value{static_cast<TestSampleType>(42)};
    TestSampleType sample_buffer{};
    StrictMock<SkeletonEventMock<TestSampleType>> skeleton_event_mock{};

    RuntimeMockGuard runtime_mock_guard{};
    ON_CALL(runtime_mock_guard.runtime_mock_, GetTracingFilterConfig()).WillByDefault(Return(nullptr));

    auto binding_ptr = std::make_unique<mock_binding::SkeletonEvent>();
    auto& binding_mock = *binding_ptr;

    // Expecting that the binding is never used
    EXPECT_CALL(binding_mock, Allocate(_)).Times(0);
    EXPECT_CALL(binding_mock, Send(An<SampleAllocateePtr<void>>(), _)).Times(0);

    // and that all calls are dispatched to the injected mock instead
    EXPECT_CALL(skeleton_event_mock, Send(An<const TestSampleType&>())).WillOnce(Return(Result<void>{}));
    EXPECT_CALL(skeleton_event_mock, Send(An<SampleAllocateePtr<TestSampleType>>())).WillOnce(Return(Result<void>{}));
    EXPECT_CALL(skeleton_event_mock, Allocate())
        .WillOnce(
            Return(ByMove(Result<SampleAllocateePtr<TestSampleType>>{MakeFakeSampleAllocateePtr(&sample_buffer)})));

    // Given a skeleton which has a mock skeleton-binding and an event with an injected mock
    SkeletonBase skeleton{std::make_unique<mock_binding::Skeleton>(), kInstanceIdWithLolaBinding};
    SkeletonEvent<TestSampleType> unit{skeleton, kEventName, std::move(binding_ptr)};
    unit.InjectMock(skeleton_event_mock);

    // When calling Send() with a copy, Allocate() and Send() with the allocated slot
    const auto send_copy_result = unit.Send(expected_value);
    auto allocate_result = unit.Allocate();
    ASSERT_TRUE(allocate_result.has_value());
    const auto send_zero_copy_result = unit.Send(std::move(allocate_result).value());

    // Then all calls succeed
    EXPECT_TRUE(send_copy_result.has_value());
    EXPECT_TRUE(send_zero_copy_result.has_value());
}

TEST(SkeletonEventReceiveHandlerRegistrationChangedTest, SetHandsOverCallbackToBinding)
{
    RecordProperty("lobster-tracing", "Communication.SkeletonEventClassSetReceiveHandlerRegistrationChangedHandler");
    RecordProperty("Description",
                   "Checks that SetReceiveHandlerRegistrationChangedHandler() hands over the callback to the binding.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    RuntimeMockGuard runtime_mock_guard{};
    ON_CALL(runtime_mock_guard.runtime_mock_, GetTracingFilterConfig()).WillByDefault(Return(nullptr));
    SkeletonEventBindingFactoryMockGuard skeleton_event_binding_factory_mock_guard{};

    // Expecting that a SkeletonEvent binding is created
    auto skeleton_event_binding_mock_ptr = std::make_unique<mock_binding::SkeletonEvent>();
    auto& skeleton_event_binding_mock = *skeleton_event_binding_mock_ptr;
    EXPECT_CALL(skeleton_event_binding_factory_mock_guard.factory_mock_,
                Create(kInstanceIdWithLolaBinding, _, kEventName, kTestSampleTypeSizeInfo))
        .WillOnce(Return(ByMove(std::move(skeleton_event_binding_mock_ptr))));

    // and that SetReceiveHandlerRegistrationChangedHandler() is called once on the event binding, which stores the
    // callback
    std::optional<ReceiveHandlerRegistrationChangedCallback> callback_in_binding{};
    EXPECT_CALL(skeleton_event_binding_mock, SetReceiveHandlerRegistrationChangedHandler(_))
        .WillOnce(Invoke([&callback_in_binding](ReceiveHandlerRegistrationChangedCallback callback) noexcept {
            callback_in_binding.emplace(std::move(callback));
            return Result<void>{};
        }));

    // Given a skeleton which has a mock skeleton-binding
    MyDummySkeleton unit{std::make_unique<mock_binding::Skeleton>(), kInstanceIdWithLolaBinding};

    // When setting a callback on the event
    std::optional<bool> reported_registration_state{};
    const auto result = unit.my_dummy_event_.SetReceiveHandlerRegistrationChangedHandler(
        [&reported_registration_state](const bool registered) noexcept {
            reported_registration_state = registered;
        });

    // Then the result is valid
    ASSERT_TRUE(result.has_value());

    // and when the binding calls the callback it got handed over
    ASSERT_TRUE(callback_in_binding.has_value());
    (*callback_in_binding)(true);

    // Then the callback of the user is called with the same argument
    EXPECT_EQ(reported_registration_state, std::optional<bool>{true});
}

TEST(SkeletonEventReceiveHandlerRegistrationChangedTest, SetPropagatesErrorFromBinding)
{
    RecordProperty("lobster-tracing", "Communication.SkeletonEventClassSetReceiveHandlerRegistrationChangedHandler");
    RecordProperty("Description",
                   "Checks that SetReceiveHandlerRegistrationChangedHandler() returns the error of the binding.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    RuntimeMockGuard runtime_mock_guard{};
    ON_CALL(runtime_mock_guard.runtime_mock_, GetTracingFilterConfig()).WillByDefault(Return(nullptr));
    SkeletonEventBindingFactoryMockGuard skeleton_event_binding_factory_mock_guard{};

    // Expecting that a SkeletonEvent binding is created
    auto skeleton_event_binding_mock_ptr = std::make_unique<mock_binding::SkeletonEvent>();
    auto& skeleton_event_binding_mock = *skeleton_event_binding_mock_ptr;
    EXPECT_CALL(skeleton_event_binding_factory_mock_guard.factory_mock_,
                Create(kInstanceIdWithLolaBinding, _, kEventName, kTestSampleTypeSizeInfo))
        .WillOnce(Return(ByMove(std::move(skeleton_event_binding_mock_ptr))));

    // and that SetReceiveHandlerRegistrationChangedHandler() is called once on the event binding which returns an error
    EXPECT_CALL(skeleton_event_binding_mock, SetReceiveHandlerRegistrationChangedHandler(_))
        .WillOnce(Return(MakeUnexpected(ComErrc::kBindingFailure)));

    // Given a skeleton which has a mock skeleton-binding
    MyDummySkeleton unit{std::make_unique<mock_binding::Skeleton>(), kInstanceIdWithLolaBinding};

    // When setting a callback on the event
    const auto result = unit.my_dummy_event_.SetReceiveHandlerRegistrationChangedHandler([](bool) noexcept {});

    // Then the result contains the error of the binding
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ComErrc::kBindingFailure);
}

TEST(SkeletonEventReceiveHandlerRegistrationChangedTest, UnsetDispatchesToBinding)
{
    RecordProperty("lobster-tracing", "Communication.SkeletonEventClassUnsetReceiveHandlerRegistrationChangedHandler");
    RecordProperty("Description",
                   "Checks that UnsetReceiveHandlerRegistrationChangedHandler() dispatches to the binding.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    RuntimeMockGuard runtime_mock_guard{};
    ON_CALL(runtime_mock_guard.runtime_mock_, GetTracingFilterConfig()).WillByDefault(Return(nullptr));
    SkeletonEventBindingFactoryMockGuard skeleton_event_binding_factory_mock_guard{};

    // Expecting that a SkeletonEvent binding is created
    auto skeleton_event_binding_mock_ptr = std::make_unique<mock_binding::SkeletonEvent>();
    auto& skeleton_event_binding_mock = *skeleton_event_binding_mock_ptr;
    EXPECT_CALL(skeleton_event_binding_factory_mock_guard.factory_mock_,
                Create(kInstanceIdWithLolaBinding, _, kEventName, kTestSampleTypeSizeInfo))
        .WillOnce(Return(ByMove(std::move(skeleton_event_binding_mock_ptr))));

    // and that UnsetReceiveHandlerRegistrationChangedHandler() is called once on the event binding
    EXPECT_CALL(skeleton_event_binding_mock, UnsetReceiveHandlerRegistrationChangedHandler())
        .WillOnce(Return(Result<void>{}));

    // Given a skeleton which has a mock skeleton-binding
    MyDummySkeleton unit{std::make_unique<mock_binding::Skeleton>(), kInstanceIdWithLolaBinding};

    // When unsetting the callback on the event
    const auto result = unit.my_dummy_event_.UnsetReceiveHandlerRegistrationChangedHandler();

    // Then the result is valid
    EXPECT_TRUE(result.has_value());
}

TEST(SkeletonEventReceiveHandlerRegistrationChangedTest, UnsetPropagatesErrorFromBinding)
{
    RecordProperty("lobster-tracing", "Communication.SkeletonEventClassUnsetReceiveHandlerRegistrationChangedHandler");
    RecordProperty("Description",
                   "Checks that UnsetReceiveHandlerRegistrationChangedHandler() returns the error of the binding.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    RuntimeMockGuard runtime_mock_guard{};
    ON_CALL(runtime_mock_guard.runtime_mock_, GetTracingFilterConfig()).WillByDefault(Return(nullptr));
    SkeletonEventBindingFactoryMockGuard skeleton_event_binding_factory_mock_guard{};

    // Expecting that a SkeletonEvent binding is created
    auto skeleton_event_binding_mock_ptr = std::make_unique<mock_binding::SkeletonEvent>();
    auto& skeleton_event_binding_mock = *skeleton_event_binding_mock_ptr;
    EXPECT_CALL(skeleton_event_binding_factory_mock_guard.factory_mock_,
                Create(kInstanceIdWithLolaBinding, _, kEventName, kTestSampleTypeSizeInfo))
        .WillOnce(Return(ByMove(std::move(skeleton_event_binding_mock_ptr))));

    // and that UnsetReceiveHandlerRegistrationChangedHandler() is called once on the event binding which returns an
    // error
    EXPECT_CALL(skeleton_event_binding_mock, UnsetReceiveHandlerRegistrationChangedHandler())
        .WillOnce(Return(MakeUnexpected(ComErrc::kBindingFailure)));

    // Given a skeleton which has a mock skeleton-binding
    MyDummySkeleton unit{std::make_unique<mock_binding::Skeleton>(), kInstanceIdWithLolaBinding};

    // When unsetting the callback on the event
    const auto result = unit.my_dummy_event_.UnsetReceiveHandlerRegistrationChangedHandler();

    // Then the result contains the error of the binding
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ComErrc::kBindingFailure);
}

}  // namespace
}  // namespace score::mw::com::impl
