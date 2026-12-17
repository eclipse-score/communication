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
#include "score/mw/com/impl/bindings/lola/slot_collector.h"

#include "score/mw/com/impl/bindings/lola/consumer_event_data_control_local_view.h"
#include "score/mw/com/impl/bindings/lola/provider_event_data_control_local_view.h"
#include "score/mw/com/impl/bindings/lola/test_doubles/fake_memory_resource.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

namespace score::mw::com::impl::lola
{

namespace
{

constexpr std::size_t kMaxSlots{5U};

using namespace ::score::memory::shared;
using ::testing::Eq;
class SlotCollectorWithFakeMem : public ::testing::Test
{
  protected:
    SlotIndexType AllocateSlot(const EventSlotStatus::EventTimeStamp timestamp = 1)
    {
        const auto allocated_slot = provider_event_data_control_local_.AllocateNextSlot();
        EXPECT_TRUE(allocated_slot.has_value());
        provider_event_data_control_local_.EventReady(allocated_slot.value(), timestamp);
        return allocated_slot.value();
    }

    std::size_t CalculateNumberOfCollectedSlots(const SlotCollector::SlotIndices& indices)
    {
        return static_cast<std::size_t>(std::distance(indices.begin, indices.end));
    }

    FakeMemoryResource fake_memory_resource_;
    EventDataControl event_data_control_{kMaxSlots, fake_memory_resource_};
    TransactionLog transaction_log_{kMaxSlots, fake_memory_resource_};
    ConsumerEventDataControlLocalView<> consumer_event_data_control_local_{event_data_control_,
                                                                           TransactionLogLocalView{transaction_log_}};
    ProviderEventDataControlLocalView<> provider_event_data_control_local_{event_data_control_};
};

TEST_F(SlotCollectorWithFakeMem, TestProperEventAcquisition)
{
    AllocateSlot();
    SlotCollector slot_collector{consumer_event_data_control_local_, 1U};
    EXPECT_THAT(slot_collector.GetNumNewSamplesAvailable(), Eq(1));

    const std::size_t max_count{1};
    const auto slot_indices = slot_collector.GetNewSamplesSlotIndices(max_count);

    EXPECT_THAT(CalculateNumberOfCollectedSlots(slot_indices), Eq(1));
    EXPECT_THAT(*slot_indices.begin, Eq(0));
}

TEST_F(SlotCollectorWithFakeMem, ReceiveEventsInOrder)
{
    EventSlotStatus::EventTimeStamp send_time{1};
    const std::size_t num_values_to_send{3};
    for (std::size_t i = 0; i < num_values_to_send; ++i)
    {
        AllocateSlot(send_time);
        send_time++;
    }

    SlotCollector slot_collector{consumer_event_data_control_local_, 3U};
    EXPECT_THAT(slot_collector.GetNumNewSamplesAvailable(), Eq(3));

    const std::size_t max_count{3};
    const auto slot_indices = slot_collector.GetNewSamplesSlotIndices(max_count);

    EXPECT_THAT(CalculateNumberOfCollectedSlots(slot_indices), Eq(3));

    SlotIndexType current_slot_index = 0;
    for (auto it = slot_indices.begin; it != slot_indices.end; ++it)
    {
        EXPECT_EQ(*it, current_slot_index);
        current_slot_index++;
    }

    EXPECT_THAT(slot_collector.GetNumNewSamplesAvailable(), Eq(0));
    const std::size_t new_max_count{15};
    const auto no_new_sample = slot_collector.GetNewSamplesSlotIndices(new_max_count);
    EXPECT_THAT(CalculateNumberOfCollectedSlots(no_new_sample), Eq(0));
}

TEST_F(SlotCollectorWithFakeMem, DoNotReceiveEventsFromThePast)
{
    SlotCollector slot_collector{consumer_event_data_control_local_, 2U};

    AllocateSlot(17);
    EXPECT_THAT(slot_collector.GetNumNewSamplesAvailable(), Eq(1));

    const std::size_t max_count{37};
    const auto slot_indices = slot_collector.GetNewSamplesSlotIndices(max_count);

    EXPECT_THAT(CalculateNumberOfCollectedSlots(slot_indices), Eq(1));

    AllocateSlot(1);

    EXPECT_THAT(slot_collector.GetNumNewSamplesAvailable(), Eq(0));
    const std::size_t new_max_count{38};
    const auto no_new_sample = slot_collector.GetNewSamplesSlotIndices(new_max_count);
    EXPECT_THAT(CalculateNumberOfCollectedSlots(no_new_sample), Eq(0));
}

TEST_F(SlotCollectorWithFakeMem, FiltersSamplesAtOrBeforeTheCurrentOfferBoundary)
{
    const auto old_slot = AllocateSlot(1U);
    const auto boundary_slot = AllocateSlot(2U);
    const auto current_slot = AllocateSlot(3U);
    event_data_control_.last_offer_timestamp_.store(2U);

    SlotCollector collector{consumer_event_data_control_local_, 3U};
    EXPECT_EQ(collector.GetNumNewSamplesAvailable(), 1U);
    const auto slots = collector.GetNewSamplesSlotIndices(3U);
    ASSERT_EQ(CalculateNumberOfCollectedSlots(slots), 1U);
    EXPECT_EQ(*slots.begin, current_slot);
    consumer_event_data_control_local_.DereferenceEvent(current_slot);
    EXPECT_EQ(consumer_event_data_control_local_[old_slot].GetReferenceCount(), 0U);
    EXPECT_EQ(consumer_event_data_control_local_[boundary_slot].GetReferenceCount(), 0U);
}

TEST_F(SlotCollectorWithFakeMem, AppliesChangedOfferBoundaryToAnExistingCollector)
{
    SlotCollector collector{consumer_event_data_control_local_, 3U};
    AllocateSlot(1U);
    AllocateSlot(2U);
    event_data_control_.last_offer_timestamp_.store(2U);
    EXPECT_EQ(collector.GetNumNewSamplesAvailable(), 0U);
    EXPECT_EQ(CalculateNumberOfCollectedSlots(collector.GetNewSamplesSlotIndices(3U)), 0U);

    const auto new_slot = AllocateSlot(3U);
    EXPECT_EQ(collector.GetNumNewSamplesAvailable(), 1U);
    const auto slots = collector.GetNewSamplesSlotIndices(3U);
    ASSERT_EQ(CalculateNumberOfCollectedSlots(slots), 1U);
    EXPECT_EQ(*slots.begin, new_slot);
    consumer_event_data_control_local_.DereferenceEvent(new_slot);

    event_data_control_.last_offer_timestamp_.store(3U);
    EXPECT_EQ(collector.GetNumNewSamplesAvailable(), 0U);
}

using SlotCollectorWithFakeMemDeathTest = SlotCollectorWithFakeMem;
TEST_F(SlotCollectorWithFakeMemDeathTest, CreatingSlotCollectorWith0MaxSlotsTerminates)
{
    // Given an EventDataControl and registered TransactionLog

    // When creating a SlotCollector with max_slots of 0
    // Then the program terminates
    EXPECT_DEATH(SlotCollector(consumer_event_data_control_local_, 0U), ".*");
}

}  // namespace
}  // namespace score::mw::com::impl::lola
