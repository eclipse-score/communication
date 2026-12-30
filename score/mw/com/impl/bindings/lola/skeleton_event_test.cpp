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
#include "score/mw/com/impl/bindings/lola/skeleton_event.h"
#include "score/mw/com/impl/bindings/lola/provider_event_data_control_local_view.h"
#include "score/mw/com/impl/bindings/lola/test/skeleton_event_test_resources.h"
#include "score/mw/com/impl/bindings/lola/test/skeleton_test_resources.h"
#include "score/mw/com/impl/bindings/lola/test/transaction_log_test_resources.h"
#include "score/mw/com/impl/com_error.h"
#include "score/mw/com/impl/configuration/quality_type.h"
#include "score/mw/com/impl/sample_allocatee_guard.h"

#include "score/filesystem/filesystem.h"

#include <score/assert_support.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace score::mw::com::impl::lola
{
namespace
{

using ::testing::_;
using ::testing::ElementsAre;
using ::testing::Invoke;
using ::testing::InvokeWithoutArgs;
using ::testing::Not;
using ::testing::Return;
using ::testing::StrEq;
using ::testing::StrictMock;

static constexpr bool kEnforceMaxSamples{true};
static constexpr bool kFieldGetterEnabled{true};
static constexpr bool kFieldGetterDisabled{false};
const impl::tracing::SkeletonEventTracingData kDisabledTracingData{};

template <typename T>
const T* GetTypedSamplePtrFromTypeErased(const void* type_erased_sample_ptr)
{
    return static_cast<const T*>(type_erased_sample_ptr);
}

MATCHER(SubscribeSucceeded, "")
{
    return arg == SubscribeResult::kSuccess;
}

using SkeletonEventGetBindingTypeFixture = SkeletonEventFixture;
TEST_F(SkeletonEventGetBindingTypeFixture, GetBindingType)
{
    const bool enforce_max_samples{true};
    InitialiseSkeletonEvent(fake_element_fq_id_, fake_event_name_, max_samples_, max_subscribers_, enforce_max_samples);

    EXPECT_EQ(skeleton_event_->GetBindingType(), BindingType::kLoLa);
}

using SkeletonEventAllocateFixture = SkeletonEventFixture;
TEST_F(SkeletonEventAllocateFixture, CannotAllocateBeforeCallingOffer)
{
    const bool enforce_max_samples{true};

    // Given an un-offered event in an offered service
    InitialiseSkeletonEvent(fake_element_fq_id_, fake_event_name_, max_samples_, max_subscribers_, enforce_max_samples);

    // When allocating and sending the allocated event
    auto ptr = skeleton_event_->Allocate(SampleAllocateeGuard{});

    // Then we should get a nullptr
    EXPECT_FALSE(ptr);
}

TEST_F(SkeletonEventAllocateFixture, AllocateErrorLeadsToErrorResult)
{
    RecordProperty("Verifies", "SCR-21840368, SCR-17434933, SCR-5899090, SSR-6225206");
    RecordProperty("Description",
                   "Checks that allocation algo aborts correctly (req. SSR-6225206) and an error is returned on "
                   "allocation error (req. SCR-21840368, SCR-17434933) and that the number of slots is a "
                   "configurable param handed over in ctor (req. SCR-5899090)");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    const bool enforce_max_samples{true};

    // Given an un-offered event in an offered service (in ASIL_B quality)
    InitialiseSkeletonEvent(fake_element_fq_id_,
                            fake_event_name_,
                            max_samples_,
                            max_subscribers_,
                            enforce_max_samples,
                            QualityType::kASIL_B);

    // Given an offered event in an offered service
    std::ignore = skeleton_event_->PrepareOffer(std::nullopt);
    std::vector<impl::SampleAllocateePtr<void>> pointer_collection{max_samples_};
    for (std::size_t counter = 0; counter < max_samples_; ++counter)
    {
        auto allocate_result = skeleton_event_->Allocate(SampleAllocateeGuard{});
        ASSERT_TRUE(allocate_result.has_value());
        pointer_collection[counter] = std::move(allocate_result).value();
    }

    // since we have a ASIL_B skeleton, expect, that it disconnects QM clients, when allocation fails and QM consumers
    // have not yet been disconnected via StopOffering the QM part of its service.
    EXPECT_CALL(service_discovery_mock_, StopOfferService(_, IServiceDiscovery::QualityTypeSelector::kAsilQm)).Times(1);

    // When allocating a sixth (max_samples_ + 1) slot
    auto allocate_result = skeleton_event_->Allocate(SampleAllocateeGuard{});

    // Then the slot cannot be allocated
    ASSERT_FALSE(allocate_result.has_value());
    EXPECT_EQ(allocate_result.error(), ComErrc::kBindingFailure);
}

TEST_F(SkeletonEventAllocateFixture, SkeletonEventWithNotMaxSamplesEnforcementAllocateErrorLeadsToError)
{
    const bool enforce_max_samples{false};

    // Given an un-offered event in an offered service which does not enforce max samples
    InitialiseSkeletonEvent(fake_element_fq_id_,
                            fake_event_name_,
                            max_samples_,
                            max_subscribers_,
                            enforce_max_samples,
                            QualityType::kASIL_B);

    // When offering the event
    std::ignore = skeleton_event_->PrepareOffer(std::nullopt);
    std::vector<impl::SampleAllocateePtr<void>> pointer_collection{max_samples_};
    for (std::size_t counter = 0; counter < max_samples_; ++counter)
    {
        auto allocate_result = skeleton_event_->Allocate(SampleAllocateeGuard{});
        ASSERT_TRUE(allocate_result.has_value());
        pointer_collection[counter] = std::move(allocate_result).value();
    }

    // since we have a ASIL_B skeleton, expect, that it disconnects QM clients, when allocation fails and QM consumers
    // have not yet been disconnected via StopOffering the QM part of its service.
    EXPECT_CALL(service_discovery_mock_, StopOfferService(_, IServiceDiscovery::QualityTypeSelector::kAsilQm)).Times(1);

    // When allocating a sixth slot
    auto allocate_result = skeleton_event_->Allocate(SampleAllocateeGuard{});

    // Then the slot cannot be allocated
    ASSERT_FALSE(allocate_result.has_value());
    EXPECT_EQ(allocate_result.error(), ComErrc::kBindingFailure);
}

TEST_F(SkeletonEventAllocateFixture, AllocateReturnsUniquePointersForMultipleCalls)
{
    RecordProperty("Description", "Checks that multiple calls to Allocate() return unique memory pointers.");
    RecordProperty("TestType", "Unit Test");

    const bool enforce_max_samples{true};
    const size_t num_allocations = 3;
    ASSERT_LE(num_allocations, max_samples_);

    // Given an offered event
    InitialiseSkeletonEvent(fake_element_fq_id_, fake_event_name_, max_samples_, max_subscribers_, enforce_max_samples);
    score::cpp::ignore = skeleton_event_->PrepareOffer(std::nullopt);

    // When allocating multiple samples without sending them
    std::vector<impl::SampleAllocateePtr<void>> allocated_pointers;
    std::vector<void*> raw_pointers;

    for (size_t i = 0; i < num_allocations; ++i)
    {
        auto alloc_result = skeleton_event_->Allocate(SampleAllocateeGuard{});
        ASSERT_TRUE(alloc_result.has_value()) << "Allocation " << i << " failed";

        // Store the raw pointer to check for uniqueness
        raw_pointers.push_back(alloc_result.value().Get());

        // Keep the SampleAllocateePtr alive to keep the slot busy
        allocated_pointers.push_back(std::move(alloc_result.value()));
    }

    // Then all allocated raw pointers should be unique
    std::sort(raw_pointers.begin(), raw_pointers.end());
    auto it = std::unique(raw_pointers.begin(), raw_pointers.end());
    EXPECT_EQ(it, raw_pointers.end()) << "Duplicate memory addresses were allocated.";
}

using SkeletonEventPrepareOfferFixture = SkeletonEventFixture;
TEST_F(SkeletonEventPrepareOfferFixture, RegisterEventNotificationExistenceChangedCallback)
{
    constexpr bool enforce_max_samples{true};
    constexpr std::size_t max_samples{5U};

    // Given a valid skeleton event with max. sample count of 5, which as per default enforces the max sample count
    // in subscriptions.
    InitialiseSkeletonEvent(fake_element_fq_id_,
                            fake_event_name_,
                            max_samples,
                            max_subscribers_,
                            enforce_max_samples,
                            QualityType::kASIL_B);

    // Expect, that it registers a callback for tracking changes of existence of event-notifications for QM
    EXPECT_CALL(message_passing_mock_,
                RegisterEventNotificationExistenceChangedCallback(impl::QualityType::kASIL_QM, fake_element_fq_id_, _))
        .Times(1);

    // Expect, that in case the service has ASIL-B quality, it also registers a callback for tracking changes of
    // existence of event-notifications for ASIL-B
    if (skeleton_->GetInstanceQualityType() == QualityType::kASIL_B)
    {
        EXPECT_CALL(
            message_passing_mock_,
            RegisterEventNotificationExistenceChangedCallback(impl::QualityType::kASIL_B, fake_element_fq_id_, _))
            .Times(1);
    }

    // When offering a skeleton event
    std::ignore = skeleton_event_->PrepareOffer(std::nullopt);
}

TEST_F(SkeletonEventPrepareOfferFixture, ReceiveHandlerRegistrationChangedCallbackIsCalledOnRegistrationChange)
{
    // Given a valid QM skeleton event
    InitialiseSkeletonEvent(fake_element_fq_id_, fake_event_name_, max_samples_, max_subscribers_, kEnforceMaxSamples);

    // on which a callback for receive handler registration changes has been set
    std::vector<bool> reported_registration_states{};
    ASSERT_TRUE(skeleton_event_
                    ->SetReceiveHandlerRegistrationChangedHandler(
                        [&reported_registration_states](const bool registered) noexcept {
                            reported_registration_states.push_back(registered);
                        })
                    .has_value());

    // Expecting that a callback for tracking changes of existence of event-notifications for QM is registered
    std::optional<IMessagePassingService::HandlerStatusChangeCallback> existence_changed_callback{};
    EXPECT_CALL(message_passing_mock_,
                RegisterEventNotificationExistenceChangedCallback(impl::QualityType::kASIL_QM, fake_element_fq_id_, _))
        .WillOnce(Invoke([&existence_changed_callback](
                             QualityType, ElementFqId, IMessagePassingService::HandlerStatusChangeCallback callback) {
            existence_changed_callback.emplace(std::move(callback));
        }));

    // When offering the skeleton event
    ASSERT_TRUE(skeleton_event_->PrepareOffer(std::nullopt).has_value());
    ASSERT_TRUE(existence_changed_callback.has_value());

    // and the first event-notification gets registered and the last one gets unregistered again
    (*existence_changed_callback)(true);
    (*existence_changed_callback)(false);

    // Then the callback for receive handler registration changes is called with the same states
    EXPECT_THAT(reported_registration_states, ElementsAre(true, false));
}

TEST_F(SkeletonEventPrepareOfferFixture, ReceiveHandlerRegistrationChangedCallbackIsNotCalledAfterUnset)
{
    // Given a valid QM skeleton event
    InitialiseSkeletonEvent(fake_element_fq_id_, fake_event_name_, max_samples_, max_subscribers_, kEnforceMaxSamples);

    // on which a callback for receive handler registration changes has been set and unset again
    bool callback_called{false};
    ASSERT_TRUE(skeleton_event_
                    ->SetReceiveHandlerRegistrationChangedHandler([&callback_called](bool) noexcept {
                        callback_called = true;
                    })
                    .has_value());
    ASSERT_TRUE(skeleton_event_->UnsetReceiveHandlerRegistrationChangedHandler().has_value());

    // Expecting that a callback for tracking changes of existence of event-notifications for QM is registered
    std::optional<IMessagePassingService::HandlerStatusChangeCallback> existence_changed_callback{};
    EXPECT_CALL(message_passing_mock_,
                RegisterEventNotificationExistenceChangedCallback(impl::QualityType::kASIL_QM, fake_element_fq_id_, _))
        .WillOnce(Invoke([&existence_changed_callback](
                             QualityType, ElementFqId, IMessagePassingService::HandlerStatusChangeCallback callback) {
            existence_changed_callback.emplace(std::move(callback));
        }));

    // When offering the skeleton event
    ASSERT_TRUE(skeleton_event_->PrepareOffer(std::nullopt).has_value());
    ASSERT_TRUE(existence_changed_callback.has_value());

    // and the first event-notification gets registered
    (*existence_changed_callback)(true);

    // Then the unset callback for receive handler registration changes is not called
    EXPECT_FALSE(callback_called);
}

TEST_F(SkeletonEventPrepareOfferFixture, SubscriptionsAcceptedIfMaxSamplesCanBeProvided)
{
    RecordProperty("Verifies", "SCR-7088394, SCR-21269964, SCR-14033248");
    RecordProperty("lobster-tracing",
                   "Communication.ProxyFieldSubscribe, Communication.ProxyEventSubscribe, "
                   "Communication.GenericProxyEventSubscribe");
    RecordProperty("Description",
                   "Checks that a subscription will be accepted by the provider if the requested max_sample_count can "
                   "be provided.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    const bool enforce_max_samples{true};
    const std::size_t max_samples{5U};

    // Given a valid skeleton event with max. sample count of 5, which as per default enforces the max sample count
    // in subscriptions.
    InitialiseSkeletonEvent(fake_element_fq_id_, fake_event_name_, max_samples, max_subscribers_, enforce_max_samples);

    // When offering a skeleton event
    std::ignore = skeleton_event_->PrepareOffer(std::nullopt);

    auto* const event_control = GetEventControl(fake_element_fq_id_, QualityType::kASIL_QM);
    ASSERT_NE(event_control, nullptr);
    auto& subscription_control = event_control->subscription_control;

    // When a proxy tries to subscribe with 3 samples
    // Then the subscription is accepted
    EXPECT_THAT(subscription_control.Subscribe(3U), SubscribeSucceeded());

    // and when a second proxy tries to subscribe with 1 sample
    // Then the subscription is accepted
    EXPECT_THAT(subscription_control.Subscribe(1U), SubscribeSucceeded());
}

TEST_F(SkeletonEventPrepareOfferFixture, SubscriptionRejectedIfMaxSubscriptionCountOverflowOccurs)
{

    RecordProperty("Verifies", "SCR-7088394, SCR-21269964");
    RecordProperty("lobster-tracing",
                   "Communication.ProxyFieldSubscribe, Communication.ProxyEventSubscribe, "
                   "Communication.GenericProxyEventSubscribe");
    RecordProperty("Description",
                   "Checks that a subscription will be rejected if an 'over-subscription' occurs on the skeleton.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    const bool enforce_max_samples{true};
    const std::size_t max_samples{5U};

    // Given a valid skeleton event with max. sample count of 5, which as per default enforces the max sample count
    // in subscriptions.
    InitialiseSkeletonEvent(fake_element_fq_id_, fake_event_name_, max_samples, max_subscribers_, enforce_max_samples);

    // When offering a skeleton event
    std::ignore = skeleton_event_->PrepareOffer(std::nullopt);

    auto* const event_control = GetEventControl(fake_element_fq_id_, QualityType::kASIL_QM);
    ASSERT_NE(event_control, nullptr);
    auto& subscription_control = event_control->subscription_control;

    // When a proxy tries to subscribe with 3 samples
    // Then the subscription is accepted
    EXPECT_THAT(subscription_control.Subscribe(3U), SubscribeSucceeded());

    // and when a second proxy tries to subscribe with 3 samples
    // Then the subscription is rejected as the total number of requested samples exceeds the maximum
    EXPECT_THAT(subscription_control.Subscribe(3U), Not(SubscribeSucceeded()));
}

TEST_F(SkeletonEventPrepareOfferFixture, SubscriptionAcceptedIfOversubscriptionAllowedOnConstruction)
{
    RecordProperty("Verifies", "SCR-7088394, SCR-21269964");
    RecordProperty("lobster-tracing",
                   "Communication.ProxyFieldSubscribe, Communication.ProxyEventSubscribe, "
                   "Communication.GenericProxyEventSubscribe");
    RecordProperty("Description",
                   "Checks that a skeleton event allows 'over-subscription' in case it is constructed accordingly");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    const bool enforce_max_samples{false};
    const std::size_t max_samples{5U};

    // Given a valid skeleton event with max. sample count of 5, which does NOT enforce maxSamples in subscriptions.
    InitialiseSkeletonEvent(fake_element_fq_id_, fake_event_name_, max_samples, max_subscribers_, enforce_max_samples);

    // When offering a skeleton event
    std::ignore = skeleton_event_->PrepareOffer(std::nullopt);

    auto* const event_control = GetEventControl(fake_element_fq_id_, QualityType::kASIL_QM);
    ASSERT_NE(event_control, nullptr);
    auto& subscription_control = event_control->subscription_control;

    // When a proxy tries to subscribe with 3 samples
    // Then the subscription is accepted
    EXPECT_THAT(subscription_control.Subscribe(3U), SubscribeSucceeded());

    // and when a second proxy tries to subscribe with 3 samples
    // Then the subscription is accepted as the maximum number of samples is not enforced
    EXPECT_THAT(subscription_control.Subscribe(3U), SubscribeSucceeded());
}

TEST_F(SkeletonEventPrepareOfferFixture, SubscriptionRejectedIfNumberOfSubscriberExceedsLimit)
{
    RecordProperty("Verifies", "SCR-7088394, SCR-21269964, SCR-14033248");
    RecordProperty("lobster-tracing",
                   "Communication.ProxyFieldSubscribe, Communication.ProxyEventSubscribe, "
                   "Communication.GenericProxyEventSubscribe");
    RecordProperty("Description",
                   "Checks that a subscription will be rejected if the number of subscriptions is already equal or "
                   "greater than the max number of subscribers allowed.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    const bool enforce_max_samples{true};
    const std::size_t max_samples{5U};

    // Given a valid skeleton event with max. sample count of 5 and max number of subscribers of 3, which as per default
    // enforces the max sample count in subscriptions.
    InitialiseSkeletonEvent(fake_element_fq_id_, fake_event_name_, max_samples, max_subscribers_, enforce_max_samples);

    // When offering a skeleton event
    std::ignore = skeleton_event_->PrepareOffer(std::nullopt);

    auto* const event_control = GetEventControl(fake_element_fq_id_, QualityType::kASIL_QM);
    ASSERT_NE(event_control, nullptr);
    auto& subscription_control = event_control->subscription_control;

    // When a proxy tries to subscribe with 1 sample
    // Then the subscription is accepted
    EXPECT_THAT(subscription_control.Subscribe(1U), SubscribeSucceeded());

    // and when another proxy tries to subscribe with 1 sample
    // Then the subscription is accepted
    EXPECT_THAT(subscription_control.Subscribe(1U), SubscribeSucceeded());

    // and when another proxy tries to subscribe with 1 sample
    // Then the subscription is accepted
    EXPECT_THAT(subscription_control.Subscribe(1U), SubscribeSucceeded());

    // but when another proxy tries to subscribe with 1 sample
    // Then the subscription is rejected as the maximum number of subscribers has been exceeded
    EXPECT_THAT(subscription_control.Subscribe(1U), Not(SubscribeSucceeded()));
}

TEST_F(SkeletonEventPrepareOfferFixture, UnsubscribeIncreasesAvailableSampleSlots)
{
    RecordProperty("Verifies", "SCR-21286218");
    RecordProperty("lobster-tracing",
                   "Communication.ProxyFieldUnsubscribe, Communication.ProxyEventUnsubscribe, "
                   "Communication.GenericProxyEventUnsubscribe");
    RecordProperty("Description",
                   "The available sample count will be incremented when an unsubscribe message is received.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    const bool enforce_max_samples{true};
    const std::size_t max_samples{5U};

    // Given a valid skeleton event with max. sample count of 5
    InitialiseSkeletonEvent(fake_element_fq_id_, fake_event_name_, max_samples, max_subscribers_, enforce_max_samples);

    // When offering a skeleton event
    std::ignore = skeleton_event_->PrepareOffer(std::nullopt);

    auto* const event_control = GetEventControl(fake_element_fq_id_, QualityType::kASIL_QM);
    ASSERT_NE(event_control, nullptr);
    auto& subscription_control = event_control->subscription_control;

    // When a proxy tries to subscribe with 3 samples
    // Then the subscription is accepted
    EXPECT_THAT(subscription_control.Subscribe(3U), SubscribeSucceeded());

    // and a proxy tries to unsubscribe with 3 samples
    // Then the unsubscribe is accepted
    subscription_control.Unsubscribe(3U);

    // and when another proxy tries to subscribe with 3 samples
    // Then the subscription is accepted as the unsubscribe freed up 3 samples
    EXPECT_THAT(subscription_control.Subscribe(3U), SubscribeSucceeded());
}

using SkeletonEventPrepareStopOfferFixture = SkeletonEventFixture;
TEST_F(SkeletonEventPrepareStopOfferFixture, UnregisterEventNotificationExistenceChangedCallback)
{
    const bool enforce_max_samples{true};

    // Given an un-offered event in an offered service
    InitialiseSkeletonEvent(fake_element_fq_id_, fake_event_name_, max_samples_, max_subscribers_, enforce_max_samples);

    // Expect, that it unregisters the callback for tracking changes of existence of event-notifications for QM
    EXPECT_CALL(message_passing_mock_,
                UnregisterEventNotificationExistenceChangedCallback(impl::QualityType::kASIL_QM, fake_element_fq_id_))
        .Times(1);

    // Expect, that in case the service has ASIL-B quality, it also unregisters the callback for tracking changes of
    // existence of event-notifications for ASIL-B
    if (skeleton_->GetInstanceQualityType() == QualityType::kASIL_B)
    {
        EXPECT_CALL(
            message_passing_mock_,
            UnregisterEventNotificationExistenceChangedCallback(impl::QualityType::kASIL_B, fake_element_fq_id_))
            .Times(1);
    }

    // When stop offering a skeleton event
    skeleton_event_->PrepareStopOffer();
}

class SkeletonEventAsilBGetLatestSampleFixture : public SkeletonEventFixture,
                                                 public ::testing::WithParamInterface<QualityType>
{
  protected:
    const InstanceIdentifier kValidAsilBInstanceIdentifier =
        make_InstanceIdentifier(valid_asil_instance_deployment_, valid_type_deployment_);
};

TEST_P(SkeletonEventAsilBGetLatestSampleFixture, GetLatestSampleReturnsErrorIfNoSampleWasSent)
{
    const QualityType quality_type = GetParam();

    // Given an offered skeleton event with getter enabled and no samples sent
    InitialiseSkeletonEvent(fake_element_fq_id_,
                            fake_event_name_,
                            max_samples_,
                            max_subscribers_,
                            kEnforceMaxSamples,
                            QualityType::kASIL_B,
                            kDisabledTracingData,
                            kFieldGetterEnabled);
    std::ignore = skeleton_event_->PrepareOffer(std::nullopt);

    // When getting the latest sample
    const auto latest_sample = skeleton_event_->GetLatestSample(quality_type);

    // Then an error is returned
    ASSERT_FALSE(latest_sample.has_value());
    EXPECT_EQ(latest_sample.error(), ComErrc::kBindingFailure);
}

TEST_P(SkeletonEventAsilBGetLatestSampleFixture, GetLatestSampleReturnsMostRecentlySentSample)
{
    const QualityType quality_type = GetParam();

    // Given an offered skeleton event with getter enabled and two samples sent
    InitialiseSkeletonEvent(fake_element_fq_id_,
                            fake_event_name_,
                            max_samples_,
                            max_subscribers_,
                            kEnforceMaxSamples,
                            QualityType::kASIL_B,
                            kDisabledTracingData,
                            kFieldGetterEnabled);
    std::ignore = skeleton_event_->PrepareOffer(std::nullopt);

    const test::TestSampleType first_sent_value{11U};
    ASSERT_TRUE(SendValueByCopy(*skeleton_event_, first_sent_value).has_value());

    const test::TestSampleType second_sent_value{42U};
    ASSERT_TRUE(SendValueByCopy(*skeleton_event_, second_sent_value).has_value());

    // When getting the latest sample
    const auto latest_sample = skeleton_event_->GetLatestSample(quality_type);

    // Then the most recently sent sample is returned
    ASSERT_TRUE(latest_sample.has_value());
    const auto* typed_sample_ptr = GetTypedSamplePtrFromTypeErased<test::TestSampleType>(latest_sample.value().Get());
    EXPECT_EQ(*typed_sample_ptr, second_sent_value);
}

TEST_P(SkeletonEventAsilBGetLatestSampleFixture, GetLatestSampleReturnsErrorWhenCalledWhilePreviousSamplePtrIsAlive)
{
    const QualityType quality_type = GetParam();

    // Given an offered skeleton event with getter enabled and a sample sent
    InitialiseSkeletonEvent(fake_element_fq_id_,
                            fake_event_name_,
                            max_samples_,
                            max_subscribers_,
                            kEnforceMaxSamples,
                            QualityType::kASIL_B,
                            kDisabledTracingData,
                            kFieldGetterEnabled);
    std::ignore = skeleton_event_->PrepareOffer(std::nullopt);

    const test::TestSampleType sent_value{42U};
    ASSERT_TRUE(SendValueByCopy(*skeleton_event_, sent_value).has_value());

    // And given that GetLatestSample has been called and the returned SamplePtr is still alive
    auto first_sample = skeleton_event_->GetLatestSample(quality_type);
    ASSERT_TRUE(first_sample.has_value());

    // When calling GetLatestSample again while the first SamplePtr is still alive
    const auto second_sample = skeleton_event_->GetLatestSample(quality_type);

    // Then an error is returned
    ASSERT_FALSE(second_sample.has_value());
    EXPECT_EQ(second_sample.error(), ComErrc::kMaxSamplesReached);
}

TEST_P(SkeletonEventAsilBGetLatestSampleFixture, GetLatestSampleSucceedsAfterPreviousSamplePtrIsReleased)
{
    const QualityType quality_type = GetParam();

    // Given an offered skeleton event with getter enabled, a sample sent, and a SamplePtr already obtained and
    // then released
    InitialiseSkeletonEvent(fake_element_fq_id_,
                            fake_event_name_,
                            max_samples_,
                            max_subscribers_,
                            kEnforceMaxSamples,
                            QualityType::kASIL_B,
                            kDisabledTracingData,
                            kFieldGetterEnabled);
    std::ignore = skeleton_event_->PrepareOffer(std::nullopt);

    const test::TestSampleType sent_value{42U};
    ASSERT_TRUE(SendValueByCopy(*skeleton_event_, sent_value).has_value());

    {
        auto first_sample = skeleton_event_->GetLatestSample(quality_type);
        ASSERT_TRUE(first_sample.has_value());
    }  // first_sample destroyed here, returning the token to the tracker

    // When calling GetLatestSample after the previous SamplePtr is released
    const auto second_sample = skeleton_event_->GetLatestSample(quality_type);

    // Then it succeeds
    ASSERT_TRUE(second_sample.has_value());
}

TEST_P(SkeletonEventAsilBGetLatestSampleFixture,
       GetLatestSampleReturnsErrorForDifferentQualityTypeWhilePreviousSamplePtrIsAlive)
{
    const QualityType quality_type = GetParam();
    const QualityType other_quality_type =
        (quality_type == QualityType::kASIL_QM) ? QualityType::kASIL_B : QualityType::kASIL_QM;

    // Given an offered skeleton event with getter enabled and a sample sent
    InitialiseSkeletonEvent(fake_element_fq_id_,
                            fake_event_name_,
                            max_samples_,
                            max_subscribers_,
                            kEnforceMaxSamples,
                            QualityType::kASIL_B,
                            kDisabledTracingData,
                            kFieldGetterEnabled);
    std::ignore = skeleton_event_->PrepareOffer(std::nullopt);

    const test::TestSampleType sent_value{42U};
    ASSERT_TRUE(SendValueByCopy(*skeleton_event_, sent_value).has_value());

    // And given that GetLatestSample has been called with quality_type and the returned SamplePtr is still alive
    auto first_sample = skeleton_event_->GetLatestSample(quality_type);
    ASSERT_TRUE(first_sample.has_value());

    // When calling GetLatestSample with the other quality type while the first SamplePtr is still alive
    const auto second_sample = skeleton_event_->GetLatestSample(other_quality_type);

    // Then an error is returned, as the tracker is shared across quality types
    ASSERT_FALSE(second_sample.has_value());
    EXPECT_EQ(second_sample.error(), ComErrc::kMaxSamplesReached);
}

INSTANTIATE_TEST_SUITE_P(QualityTypes,
                         SkeletonEventAsilBGetLatestSampleFixture,
                         ::testing::Values(QualityType::kASIL_QM, QualityType::kASIL_B));

class SkeletonEventQmGetLatestSampleFixture : public SkeletonEventFixture,
                                              public ::testing::WithParamInterface<QualityType>
{
  protected:
    const InstanceIdentifier kValidQmInstanceIdentifier =
        make_InstanceIdentifier(valid_qm_instance_deployment_, valid_type_deployment_);
};

TEST_F(SkeletonEventQmGetLatestSampleFixture, GetLatestSampleReturnsErrorIfNoSampleWasSent)
{
    // Given an offered QM skeleton event with getter enabled and no samples sent
    InitialiseSkeletonEvent(fake_element_fq_id_,
                            fake_event_name_,
                            max_samples_,
                            max_subscribers_,
                            kEnforceMaxSamples,
                            QualityType::kASIL_QM,
                            kDisabledTracingData,
                            kFieldGetterEnabled);
    std::ignore = skeleton_event_->PrepareOffer(std::nullopt);

    // When getting the latest sample for QM quality type
    const auto latest_sample = skeleton_event_->GetLatestSample(QualityType::kASIL_QM);

    // Then an error is returned
    ASSERT_FALSE(latest_sample.has_value());
    EXPECT_EQ(latest_sample.error(), ComErrc::kBindingFailure);
}

TEST_F(SkeletonEventQmGetLatestSampleFixture, GetLatestSampleReturnsMostRecentlySentSample)
{
    // Given an offered QM skeleton event with getter enabled and two samples sent
    InitialiseSkeletonEvent(fake_element_fq_id_,
                            fake_event_name_,
                            max_samples_,
                            max_subscribers_,
                            kEnforceMaxSamples,
                            QualityType::kASIL_QM,
                            kDisabledTracingData,
                            kFieldGetterEnabled);
    std::ignore = skeleton_event_->PrepareOffer(std::nullopt);

    const test::TestSampleType first_sent_value{11U};
    ASSERT_TRUE(SendValueByCopy(*skeleton_event_, first_sent_value).has_value());

    const test::TestSampleType second_sent_value{42U};
    ASSERT_TRUE(SendValueByCopy(*skeleton_event_, second_sent_value).has_value());

    // When getting the latest sample for QM quality type
    const auto latest_sample = skeleton_event_->GetLatestSample(QualityType::kASIL_QM);

    // Then the most recently sent sample is returned
    ASSERT_TRUE(latest_sample.has_value());
    const auto* typed_sample_ptr = GetTypedSamplePtrFromTypeErased<test::TestSampleType>(latest_sample.value().Get());
    EXPECT_EQ(*typed_sample_ptr, second_sent_value);
}

TEST_F(SkeletonEventQmGetLatestSampleFixture, GetLatestSampleReturnsErrorWhenCalledWhilePreviousSamplePtrIsAlive)
{
    // Given an offered QM skeleton event with getter enabled and a sample sent
    InitialiseSkeletonEvent(fake_element_fq_id_,
                            fake_event_name_,
                            max_samples_,
                            max_subscribers_,
                            kEnforceMaxSamples,
                            QualityType::kASIL_QM,
                            kDisabledTracingData,
                            kFieldGetterEnabled);
    std::ignore = skeleton_event_->PrepareOffer(std::nullopt);

    const test::TestSampleType sent_value{42U};
    ASSERT_TRUE(SendValueByCopy(*skeleton_event_, sent_value).has_value());

    // And given that GetLatestSample has been called and the returned SamplePtr is still alive for QM quality type
    auto first_sample = skeleton_event_->GetLatestSample(QualityType::kASIL_QM);
    ASSERT_TRUE(first_sample.has_value());

    // When calling GetLatestSample again while the first SamplePtr is still alive for QM quality type
    const auto second_sample = skeleton_event_->GetLatestSample(QualityType::kASIL_QM);

    // Then an error is returned
    ASSERT_FALSE(second_sample.has_value());
    EXPECT_EQ(second_sample.error(), ComErrc::kMaxSamplesReached);
}

TEST_F(SkeletonEventQmGetLatestSampleFixture, GetLatestSampleSucceedsAfterPreviousSamplePtrIsReleased)
{
    // Given an offered QM skeleton event with getter enabled, a sample sent, and a SamplePtr already obtained and
    // then released
    InitialiseSkeletonEvent(fake_element_fq_id_,
                            fake_event_name_,
                            max_samples_,
                            max_subscribers_,
                            kEnforceMaxSamples,
                            QualityType::kASIL_QM,
                            kDisabledTracingData,
                            kFieldGetterEnabled);
    std::ignore = skeleton_event_->PrepareOffer(std::nullopt);

    const test::TestSampleType sent_value{42U};
    ASSERT_TRUE(SendValueByCopy(*skeleton_event_, sent_value).has_value());

    {
        auto first_sample = skeleton_event_->GetLatestSample(QualityType::kASIL_QM);
        ASSERT_TRUE(first_sample.has_value());
    }  // first_sample destroyed here, returning the token to the tracker

    // When calling GetLatestSample after the previous SamplePtr is released for QM quality type
    const auto second_sample = skeleton_event_->GetLatestSample(QualityType::kASIL_QM);

    // Then it succeeds
    ASSERT_TRUE(second_sample.has_value());
}

TEST_F(SkeletonEventQmGetLatestSampleFixture, GetLatestSampleTerminateWhenAsilBIsPassed)
{
    // Given an offered QM skeleton event with getter enabled, a sample sent, and a SamplePtr already obtained and
    //  then released
    InitialiseSkeletonEvent(fake_element_fq_id_,
                            fake_event_name_,
                            max_samples_,
                            max_subscribers_,
                            kEnforceMaxSamples,
                            QualityType::kASIL_QM,
                            kDisabledTracingData,
                            kFieldGetterEnabled);

    std::ignore = skeleton_event_->PrepareOffer(std::nullopt);

    // When GetLatestSample is called with ASIL-B quality type
    // Then it will terminate
    SCORE_LANGUAGE_FUTURECPP_EXPECT_CONTRACT_VIOLATED(score::cpp::ignore =
                                                          skeleton_event_->GetLatestSample(QualityType::kASIL_B));
}

using SkeletonEventTimestampFixture = SkeletonEventFixture;
TEST_F(SkeletonEventTimestampFixture, SendUpdatesTimestampInControlData)
{
    // GIVEN a skeleton event that is offered
    InitialiseSkeletonEvent(fake_element_fq_id_,
                            fake_event_name_,
                            max_samples_,
                            max_subscribers_,
                            kEnforceMaxSamples,
                            QualityType::kASIL_QM,
                            kDisabledTracingData);

    std::ignore = skeleton_event_->PrepareOffer(std::nullopt);

    // WHEN we allocate and send a first sample
    auto first_allocated_slot_result = skeleton_event_->Allocate(SampleAllocateeGuard{});
    ASSERT_TRUE(first_allocated_slot_result.has_value());
    auto first_allocated_slot = std::move(first_allocated_slot_result).value();

    const impl::SampleAllocateePtrView<void> first_view{first_allocated_slot};
    auto* first_lola_ptr = first_view.template As<lola::SampleAllocateePtr>();
    auto first_slot_index = first_lola_ptr->GetReferencedSlot();

    auto first_send_result = skeleton_event_->Send(std::move(first_allocated_slot), std::nullopt);
    ASSERT_TRUE(first_send_result.has_value());

    // THEN its timestamp should be a valid, non-zero value
    auto* event_control = GetEventControl(fake_element_fq_id_, QualityType::kASIL_QM);
    ProviderEventDataControlLocalView<> provider_event_data_control_local{event_control->data_control};
    const EventSlotStatus first_final_slot_status{provider_event_data_control_local[first_slot_index]};
    // AND the first timestamp should be FIRST_VALID_TIMESTAMP (1), as it's the first one after initialization.
    const auto first_timestamp = first_final_slot_status.GetTimeStamp();
    EXPECT_EQ(first_timestamp, 1U);

    // AND WHEN we allocate and send a second sample
    auto second_allocated_slot_result = skeleton_event_->Allocate(SampleAllocateeGuard{});
    ASSERT_TRUE(second_allocated_slot_result.has_value());
    auto second_allocated_slot = std::move(second_allocated_slot_result).value();

    const impl::SampleAllocateePtrView<void> second_view{second_allocated_slot};
    auto* second_lola_ptr = second_view.template As<lola::SampleAllocateePtr>();
    auto second_slot_index = second_lola_ptr->GetReferencedSlot();
    auto second_send_result = skeleton_event_->Send(std::move(second_allocated_slot), std::nullopt);
    ASSERT_TRUE(second_send_result.has_value());

    // THEN its timestamp should be exactly one greater than the first one
    const EventSlotStatus second_final_slot_status{provider_event_data_control_local[second_slot_index]};
    const auto second_timestamp = second_final_slot_status.GetTimeStamp();
    EXPECT_EQ(second_timestamp, first_timestamp + 1U)
        << "The second timestamp should be exactly one greater than the first.";
}

TEST_F(SkeletonEventTimestampFixture, PrepareOfferInitializesCurrentTimestampFromReopenedControlData)
{
    RecordProperty("Description",
                   "Checks that a SkeletonEvent which reopens existing shared memory continues the timestamp sequence "
                   "from the latest timestamp already present in the event control data.");
    RecordProperty("TestType", "Unit Test");

    constexpr SlotIndexType existing_slot_index{0U};
    constexpr EventSlotStatus::EventTimeStamp existing_latest_timestamp{42U};

    auto existing_service_data_control_qm =
        CreateServiceDataControlWithEvent(fake_element_fq_id_, QualityType::kASIL_QM);
    auto existing_service_data_control_asil_b =
        CreateServiceDataControlWithEvent(fake_element_fq_id_, QualityType::kASIL_B);
    auto existing_service_data_storage = CreateServiceDataStorageWithEvent<test::TestSampleType>(fake_element_fq_id_);

    auto& existing_event_control_qm =
        GetEventControlFromServiceDataControl(fake_element_fq_id_, *existing_service_data_control_qm);
    auto& existing_event_control_asil_b =
        GetEventControlFromServiceDataControl(fake_element_fq_id_, *existing_service_data_control_asil_b);
    ProviderEventDataControlLocalView<> existing_provider_control_qm{existing_event_control_qm.data_control};
    ProviderEventDataControlLocalView<> existing_provider_control_asil_b{existing_event_control_asil_b.data_control};
    existing_provider_control_qm.EventReady(existing_slot_index, existing_latest_timestamp);
    existing_provider_control_asil_b.EventReady(existing_slot_index, existing_latest_timestamp);

    ExpectControlSegmentOpened(*existing_service_data_control_qm, existing_service_data_control_asil_b.get());
    ExpectDataSegmentOpened(existing_service_data_storage);
    WithAlreadyConnectedProxy();

    InitialiseSkeletonEvent(fake_element_fq_id_, fake_event_name_, max_samples_, max_subscribers_, kEnforceMaxSamples);

    std::ignore = skeleton_event_->PrepareOffer(std::nullopt);

    EXPECT_EQ(existing_event_control_qm.data_control.last_offer_timestamp_.load(), existing_latest_timestamp);

    auto allocated_slot_result = skeleton_event_->Allocate(SampleAllocateeGuard{});
    ASSERT_TRUE(allocated_slot_result.has_value());
    auto allocated_slot = std::move(allocated_slot_result).value();

    const impl::SampleAllocateePtrView<void> allocated_slot_view{allocated_slot};
    const auto* const lola_allocated_slot = allocated_slot_view.template As<lola::SampleAllocateePtr>();
    ASSERT_NE(lola_allocated_slot, nullptr);
    const auto allocated_slot_index = lola_allocated_slot->GetReferencedSlot();

    const auto send_result = skeleton_event_->Send(std::move(allocated_slot), std::nullopt);
    ASSERT_TRUE(send_result.has_value());

    const EventSlotStatus final_slot_status{existing_provider_control_qm[allocated_slot_index]};
    EXPECT_EQ(final_slot_status.GetTimeStamp(), existing_latest_timestamp + 1U);
}

TEST_F(SkeletonEventTimestampFixture, ReopenedAsilOfferPublishesTheSameLatestOfferTimestampForBothQualities)
{
    auto qm_storage = CreateServiceDataControlWithEvent(fake_element_fq_id_, QualityType::kASIL_QM);
    auto asil_storage = CreateServiceDataControlWithEvent(fake_element_fq_id_, QualityType::kASIL_B);
    auto data_storage = CreateServiceDataStorageWithEvent<test::TestSampleType>(fake_element_fq_id_);
    auto& qm = GetEventControlFromServiceDataControl(fake_element_fq_id_, *qm_storage);
    auto& asil = GetEventControlFromServiceDataControl(fake_element_fq_id_, *asil_storage);
    ProviderEventDataControlLocalView<> qm_provider{qm.data_control};
    ProviderEventDataControlLocalView<> asil_provider{asil.data_control};
    qm_provider.EventReady(0U, 42U);
    asil_provider.EventReady(0U, 42U);
    ExpectControlSegmentOpened(*qm_storage, asil_storage.get());
    ExpectDataSegmentOpened(data_storage);
    WithAlreadyConnectedProxy();

    InitialiseSkeletonEvent(fake_element_fq_id_,
                            fake_event_name_,
                            max_samples_,
                            max_subscribers_,
                            kEnforceMaxSamples,
                            QualityType::kASIL_B);
    ASSERT_TRUE(skeleton_event_->PrepareOffer(std::nullopt).has_value());
    EXPECT_EQ(qm.data_control.last_offer_timestamp_.load(), 42U);
    EXPECT_EQ(asil.data_control.last_offer_timestamp_.load(), 42U);
}

TEST_F(SkeletonEventTimestampFixture, StopOfferUpdatesLastOfferTimestampForBothQualityLevels)
{
    InitialiseSkeletonEvent(fake_element_fq_id_,
                            fake_event_name_,
                            max_samples_,
                            max_subscribers_,
                            kEnforceMaxSamples,
                            QualityType::kASIL_B);
    ASSERT_TRUE(skeleton_event_->PrepareOffer(std::nullopt).has_value());
    auto* const qm = GetEventControl(fake_element_fq_id_, QualityType::kASIL_QM);
    auto* const asil = GetEventControl(fake_element_fq_id_, QualityType::kASIL_B);
    ASSERT_NE(qm, nullptr);
    ASSERT_NE(asil, nullptr);
    EXPECT_EQ(qm->data_control.last_offer_timestamp_.load(), 0U);
    EXPECT_EQ(asil->data_control.last_offer_timestamp_.load(), 0U);

    ASSERT_TRUE(SendValueByCopy(*skeleton_event_, test::TestSampleType{}).has_value());
    ASSERT_TRUE(SendValueByCopy(*skeleton_event_, test::TestSampleType{}).has_value());
    EXPECT_EQ(qm->data_control.last_offer_timestamp_.load(), 0U);
    EXPECT_EQ(asil->data_control.last_offer_timestamp_.load(), 0U);

    skeleton_event_->PrepareStopOffer();
    EXPECT_EQ(qm->data_control.last_offer_timestamp_.load(), 2U);
    EXPECT_EQ(asil->data_control.last_offer_timestamp_.load(), 2U);
}

using SkeletonEventPrepareOfferFixture = SkeletonEventFixture;

TEST_F(SkeletonEventPrepareOfferFixture, RegisterEventNotificationCallbacksForAsilBTriggersMessagePassingRegistration)
{
    InitialiseSkeletonEvent(fake_element_fq_id_,
                            fake_event_name_,
                            max_samples_,
                            max_subscribers_,
                            kEnforceMaxSamples,
                            QualityType::kASIL_B);

    // Expect that RegisterEventNotificationExistenceChangedCallback is called once per quality type with correct ASIL
    // level and element ID
    EXPECT_CALL(message_passing_mock_,
                RegisterEventNotificationExistenceChangedCallback(impl::QualityType::kASIL_B, fake_element_fq_id_, _))
        .Times(1);
    EXPECT_CALL(message_passing_mock_,
                RegisterEventNotificationExistenceChangedCallback(impl::QualityType::kASIL_QM, fake_element_fq_id_, _))
        .Times(1);
    // ... when PrepareOffer is called
    std::ignore = skeleton_event_->PrepareOffer(std::nullopt);
}

TEST_F(SkeletonEventPrepareOfferFixture,
       UnregisterEventNotificationCallbacksForAsilBTriggersMessagePassingUnregistration)
{
    InitialiseSkeletonEvent(fake_element_fq_id_,
                            fake_event_name_,
                            max_samples_,
                            max_subscribers_,
                            kEnforceMaxSamples,
                            QualityType::kASIL_B);

    // Expect that UnregisterEventNotificationExistenceChangedCallback is called once per quality type with correct ASIL
    // level and element ID
    EXPECT_CALL(message_passing_mock_,
                UnregisterEventNotificationExistenceChangedCallback(impl::QualityType::kASIL_B, fake_element_fq_id_))
        .Times(1);
    EXPECT_CALL(message_passing_mock_,
                UnregisterEventNotificationExistenceChangedCallback(impl::QualityType::kASIL_QM, fake_element_fq_id_))
        .Times(1);
    // ... when PrepareStopOffer is called
    skeleton_event_->PrepareStopOffer();
}

TEST_F(SkeletonEventPrepareOfferFixture,
       WhenGetterEnabledAndTracingDisabledForAsilBEventQmAndAsilBTransactionLogsAreRegistered)
{
    // Given an offered ASIL-B skeleton event with the getter enabled and tracing disabled
    InitialiseSkeletonEvent(fake_element_fq_id_,
                            fake_event_name_,
                            max_samples_,
                            max_subscribers_,
                            kEnforceMaxSamples,
                            QualityType::kASIL_B,
                            kDisabledTracingData,
                            kFieldGetterEnabled);

    // When Skeleton Event is Offered
    std::ignore = skeleton_event_->PrepareOffer(std::nullopt);

    // Then a TransactionLog is registered on both the QM and ASIL-B TransactionLogSets
    ASSERT_TRUE(GetSkeletonTransactionLog(QualityType::kASIL_QM).has_value());
    ASSERT_TRUE(GetSkeletonTransactionLog(QualityType::kASIL_B).has_value());
}

TEST_F(SkeletonEventPrepareOfferFixture, WhenGetterEnabledAndTracingDisabledForQmEventOnlyQmTransactionLogIsRegistered)
{
    // Given an offered QM-only skeleton event with the getter enabled and tracing disabled
    InitialiseSkeletonEvent(fake_element_fq_id_,
                            fake_event_name_,
                            max_samples_,
                            max_subscribers_,
                            kEnforceMaxSamples,
                            QualityType::kASIL_QM,
                            kDisabledTracingData,
                            kFieldGetterEnabled);

    // When Skeleton Event is Offered
    std::ignore = skeleton_event_->PrepareOffer(std::nullopt);

    // Then no ASIL-B EventControl exists( The ASIL-B TransactionLog would be registered in the ASIL-B TransactionLogSet
    // which is
    // stored in the EventControl, since there is no event control no TransactionLog is Registered)
    ASSERT_EQ(GetEventControl(fake_element_fq_id_, QualityType::kASIL_B), nullptr);
    // Then a TransactionLog is registered on the QM TransactionLogSet only
    ASSERT_TRUE(GetSkeletonTransactionLog(QualityType::kASIL_QM).has_value());
}

TEST_F(SkeletonEventPrepareOfferFixture, WhenGetterAndTracingDisabledForAsilBEventNoTransactionLogsAreRegistered)
{
    // Given an offered ASIL-B skeleton event with the getter disabled and tracing disabled
    InitialiseSkeletonEvent(fake_element_fq_id_,
                            fake_event_name_,
                            max_samples_,
                            max_subscribers_,
                            kEnforceMaxSamples,
                            QualityType::kASIL_B,
                            kDisabledTracingData,
                            kFieldGetterDisabled);

    // When Skeleton Event is Offered
    std::ignore = skeleton_event_->PrepareOffer(std::nullopt);

    // Then no TransactionLog is registered on either the QM or ASIL-B TransactionLogSets
    ASSERT_FALSE(GetSkeletonTransactionLog(QualityType::kASIL_QM).has_value());
    ASSERT_FALSE(GetSkeletonTransactionLog(QualityType::kASIL_B).has_value());
}

TEST_F(SkeletonEventPrepareOfferFixture, WhenGetterAndTracingDisabledForQmEventNoTransactionLogsAreRegistered)
{
    // Given an offered QM-only skeleton event with the getter disabled and tracing disabled
    InitialiseSkeletonEvent(fake_element_fq_id_,
                            fake_event_name_,
                            max_samples_,
                            max_subscribers_,
                            kEnforceMaxSamples,
                            QualityType::kASIL_QM,
                            kDisabledTracingData,
                            kFieldGetterDisabled);

    // When Skeleton Event Offer
    std::ignore = skeleton_event_->PrepareOffer(std::nullopt);

    // Then no ASIL-B EventControl exists ( The ASIL-B TransactionLog would be registered in the ASIL-B
    // TransactionLogSet which is
    // stored in the EventControl, since there is no event control no TransactionLog is Registered )
    ASSERT_EQ(GetEventControl(fake_element_fq_id_, QualityType::kASIL_B), nullptr);
    // Then no TransactionLog is registered on the QM TransactionLogSet
    ASSERT_FALSE(GetSkeletonTransactionLog(QualityType::kASIL_QM).has_value());
}

using SkeletonEventPrepareStopOfferFixture = SkeletonEventFixture;

TEST_F(SkeletonEventPrepareStopOfferFixture, PrepareStopOfferUnregistersAsilBTransactionLogFromAsilBTransactionLogSet)
{
    // Given a skeleton event in an offered ASIL-B service with the getter enabled and tracing disabled
    InitialiseSkeletonEvent(fake_element_fq_id_,
                            fake_event_name_,
                            max_samples_,
                            max_subscribers_,
                            kEnforceMaxSamples,
                            QualityType::kASIL_B,
                            kDisabledTracingData,
                            kFieldGetterEnabled);

    // When the Skeleton Event is Offered
    std::ignore = skeleton_event_->PrepareOffer(std::nullopt);

    // Then a TransactionLog is registered on the ASIL-B EventControl's own transaction_log_set_
    ASSERT_TRUE(GetSkeletonTransactionLog(QualityType::kASIL_B).has_value());

    // When calling PrepareStopOffer
    skeleton_event_->PrepareStopOffer();

    // Then the ASIL-B TransactionLog is unregistered from the ASIL-B EventControl's own transaction_log_set_
    ASSERT_FALSE(GetSkeletonTransactionLog(QualityType::kASIL_B).has_value());
}

}  // namespace
}  // namespace score::mw::com::impl::lola
