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
#include "score/mw/com/impl/bindings/lola/provider_event_data_control_local_view.h"
#include "score/mw/com/impl/bindings/lola/control_slot_types.h"
#include "score/mw/com/impl/bindings/lola/event_data_control.h"
#include "score/mw/com/impl/bindings/lola/event_slot_status.h"
#include "score/mw/com/impl/bindings/lola/test_doubles/fake_memory_resource.h"

#include "score/concurrency/atomic_indirector.h"
#include "score/concurrency/atomic_mock.h"

#include <score/utility.hpp>

#include <gtest/gtest.h>

#include <chrono>
#include <limits>
#include <random>
#include <thread>
#include <vector>

namespace score::mw::com::impl::lola
{

namespace
{

using ::testing::_;
using ::testing::Return;

constexpr std::size_t kMaxSlots{5U};

constexpr auto kSlotIsInWriting = std::numeric_limits<EventSlotStatus::SubscriberCount>::max();

std::size_t RandomNumberBetween(std::size_t lower, std::size_t upper)
{
    std::mt19937_64 random_number_generator{};
    auto time_seed = std::chrono::high_resolution_clock::now().time_since_epoch().count();
    std::seed_seq sequence_seed{uint32_t(time_seed & 0xffffffff), std::uint32_t(time_seed >> 32)};
    random_number_generator.seed(sequence_seed);
    std::uniform_int_distribution<std::size_t> number_distribution(lower, upper);
    return number_distribution(random_number_generator);
}

class ProviderEventDataControlLocalViewFixture : public ::testing::Test
{
  public:
    static void SetUpTestSuite()
    {
        // we are annotating this requirement coverage for SSR-6225206 on test-suite level, as all
        // test cases within this suite verify the slot-allocation/usage algo defined in SSR-6225206
        RecordProperty("Verifies", "SSR-6225206");
        RecordProperty("Description", "Ensures correct slot allocation algorithm");
        RecordProperty("TestType", "Requirements-based test");
        RecordProperty("Priority", "1");
        RecordProperty("DerivationTechnique", "Analysis of requirements");
    }

    void TearDown() override
    {
        concurrency::AtomicIndirectorMock<EventSlotStatus::value_type>::SetMockObject(nullptr);
    }

    ProviderEventDataControlLocalViewFixture& GivenAProviderEventDataControlLocalViewUsingRealAtomics(
        const SlotIndexType max_slots)
    {
        event_data_control_ = std::make_unique<EventDataControl>(max_slots, memory_);
        unit_ = std::make_unique<ProviderEventDataControlLocalView<>>(*event_data_control_);

        return *this;
    }

    ProviderEventDataControlLocalViewFixture& GivenAProviderEventDataControlLocalViewUsingMockedAtomics(
        const SlotIndexType max_slots)
    {
        event_data_control_ = std::make_unique<EventDataControl>(max_slots, memory_);

        atomic_mock_ = std::make_unique<concurrency::AtomicMock<EventSlotStatus::value_type>>();
        concurrency::AtomicIndirectorMock<EventSlotStatus::value_type>::SetMockObject(atomic_mock_.get());

        unit_mock_ = std::make_unique<ProviderEventDataControlLocalView<concurrency::AtomicIndirectorMock>>(
            *event_data_control_);

        return *this;
    }

    SlotIndexType WithAnAllocatedSlot(EventSlotStatus::EventTimeStamp timestamp = 1)
    {
        SCORE_LANGUAGE_FUTURECPP_ASSERT(unit_ != nullptr);
        auto slot = unit_->AllocateNextSlot();
        EXPECT_TRUE(slot.has_value());
        unit_->EventReady(slot.value(), timestamp);
        return slot.value();
    }

    FakeMemoryResource memory_{};
    std::unique_ptr<concurrency::AtomicMock<EventSlotStatus::value_type>> atomic_mock_{nullptr};

    std::unique_ptr<EventDataControl> event_data_control_{nullptr};
    std::unique_ptr<ProviderEventDataControlLocalView<>> unit_{nullptr};
    std::unique_ptr<ProviderEventDataControlLocalView<concurrency::AtomicIndirectorMock>> unit_mock_{nullptr};
};

TEST_F(ProviderEventDataControlLocalViewFixture, OfferTimestampAccessUsesSharedControlData)
{
    GivenAProviderEventDataControlLocalViewUsingRealAtomics(kMaxSlots);
    EXPECT_EQ(unit_->GetLastOfferTimestamp(), EventSlotStatus::INVALID_TIMESTAMP);

    unit_->SetLastOfferTimestamp(42U);
    EXPECT_EQ(event_data_control_->last_offer_timestamp_.load(), 42U);

    event_data_control_->last_offer_timestamp_.store(43U);
    EXPECT_EQ(unit_->GetLastOfferTimestamp(), 43U);
}

TEST_F(ProviderEventDataControlLocalViewFixture, CanAllocateOneSlotWithoutContention)
{
    RecordProperty("Verifies", "SCR-5899076");
    RecordProperty("Description", "Ensures that a slot can be allocated");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    // Given an initialized EventDataControl structure
    GivenAProviderEventDataControlLocalViewUsingRealAtomics(kMaxSlots);

    // When allocating a slot
    auto slot = unit_->AllocateNextSlot();

    EXPECT_TRUE(slot.has_value());
    // The expected (first) slot is returned
    EXPECT_EQ(slot.value(), 0);
}

TEST_F(ProviderEventDataControlLocalViewFixture, WillAllocateSecondSlotIfFirstOneIsInWriting)
{
    RecordProperty("Verifies", "SCR-5899076");
    RecordProperty("Description", "Ensures that a slot can be allocated");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    // Given an initialized EventDataControl structure
    score::cpp::ignore = GivenAProviderEventDataControlLocalViewUsingMockedAtomics(kMaxSlots);

    // And an atomic mimicking two relevant slots where ...
    EXPECT_CALL(*atomic_mock_, load(_))
        // ... first slot is in-writing status during next iteration in FindOldestUnusedSlot() and therefore won't be
        // chosen
        .WillOnce([] {
            EventSlotStatus event_slot_status_in_writing{};
            event_slot_status_in_writing.SetReferenceCount(kSlotIsInWriting);
            return static_cast<EventSlotStatus::value_type>(event_slot_status_in_writing);
        })
        // ... second slot is unreferenced and is therefore chosen
        .WillOnce([] {
            EventSlotStatus invalid_event_slot_status{};
            return static_cast<EventSlotStatus::value_type>(invalid_event_slot_status);
        });

    // and expecting that compare_exchange_weak will return that the slot was allocated successfully
    EXPECT_CALL(*atomic_mock_, compare_exchange_strong(_, _, _)).WillOnce(Return(true));

    // When allocating a slot
    const auto slot = unit_mock_->AllocateNextSlot();

    // The expected (second) slot is returned
    ASSERT_TRUE(slot.has_value());
    EXPECT_EQ(slot.value(), 1);
}

TEST_F(ProviderEventDataControlLocalViewFixture, CanAllocateSlotIfRetryingLessThanMaximumRetriesDueToContention)
{
    // Given an initialized EventDataControl structure
    score::cpp::ignore = GivenAProviderEventDataControlLocalViewUsingMockedAtomics(kMaxSlots);

    // Expecting that all slots are initially invalid when checked in FindOldestUnusedSlot() meaning they are candidates
    // for allocation
    EXPECT_CALL(*atomic_mock_, load(_)).WillRepeatedly([] {
        EventSlotStatus invalid_event_slot_status{};
        return static_cast<EventSlotStatus::value_type>(invalid_event_slot_status);
    });

    // and expecting that compare_exchange_weak will return that the slot could not be allocated due to another thread
    // modifying the atomic concurrently
    EXPECT_CALL(*atomic_mock_, compare_exchange_strong(_, _, _))
        .WillOnce(Return(false))
        // but that the next try will succeed
        .WillOnce(Return(true));

    // When allocating a slot
    const auto slot = unit_mock_->AllocateNextSlot();

    // Then a valid slot is returned (we don't check the value of the slot here since it depends on the mocked behavior
    // of load, but it would normally be the first slot which is 0)
    EXPECT_TRUE(slot.has_value());
}

TEST_F(ProviderEventDataControlLocalViewFixture, CannotAllocateSlotIfExceedingMaximumRetriesDueToContention)
{
    GivenAProviderEventDataControlLocalViewUsingMockedAtomics(kMaxSlots);

    //  and given that load returns that the slot is currently unused
    const EventSlotStatus::EventTimeStamp time_stamp{1};
    const EventSlotStatus event_slot_status_ready_for_writing{time_stamp, 0U};
    EXPECT_CALL(*atomic_mock_, load(_))
        .WillRepeatedly(Return(static_cast<EventSlotStatus::value_type>(event_slot_status_ready_for_writing)));

    // but that compare_exchange_weak returns false due to another thread modifying the atomic concurrently
    EXPECT_CALL(*atomic_mock_, compare_exchange_weak(_, _, _)).WillRepeatedly(Return(false));

    // When trying to allocate a slot
    const auto slot = unit_mock_->AllocateNextSlot();

    // Then an empty optional is returned
    EXPECT_FALSE(slot.has_value());
}

TEST_F(ProviderEventDataControlLocalViewFixture, CanAllocateMultipleSlotWithoutContention)
{
    // Given an initialized EventDataControl structure where already a slot is allocated
    GivenAProviderEventDataControlLocalViewUsingRealAtomics(kMaxSlots);
    unit_->AllocateNextSlot();

    // When allocating a slot
    const auto slot = unit_->AllocateNextSlot();

    // Then the second possible slot is returned
    EXPECT_EQ(slot.value(), 1);
}

TEST_F(ProviderEventDataControlLocalViewFixture, DiscardedElementOnWritingWillBeInvalid)
{
    // Given an initialized EventDataControl structure where already a slot is allocated
    GivenAProviderEventDataControlLocalViewUsingRealAtomics(kMaxSlots);
    auto slot = unit_->AllocateNextSlot();

    // When discarding that slot
    unit_->Discard(slot.value());

    // Then the slot is marked as invalid
    EXPECT_TRUE((*unit_)[slot.value()].IsInvalid());
}

TEST_F(ProviderEventDataControlLocalViewFixture, DiscardedElementAfterWritingIsNotTouched)
{
    // Given an initialized EventDataControl structure where already a slot is written
    GivenAProviderEventDataControlLocalViewUsingRealAtomics(kMaxSlots);
    const auto slot = unit_->AllocateNextSlot();
    unit_->EventReady(slot.value(), 0x42);

    // When discarding that slot
    unit_->Discard(slot.value());

    // Then the slot is not touched
    EXPECT_EQ((*unit_)[slot.value()].GetTimeStamp(), 0x42);
    EXPECT_EQ((*unit_)[slot.value()].GetReferenceCount(), 0);
}

TEST_F(ProviderEventDataControlLocalViewFixture, CanNotAllocateSlotIfAllSlotsAllocated)
{
    // Given an initialized EventDataControl structure where all slots are allocated
    GivenAProviderEventDataControlLocalViewUsingRealAtomics(kMaxSlots);
    for (auto counter = 0; counter < 5; ++counter)
    {
        unit_->AllocateNextSlot();
    }

    // When trying to allocate another slot
    const auto slot = unit_->AllocateNextSlot();

    // Then this is not possible
    EXPECT_FALSE(slot.has_value());
}

TEST_F(ProviderEventDataControlLocalViewFixture, CanAllocateSlotAfterOneSlotReady)
{
    // Given an initialized EventDataControl structure where all slots are allocated
    GivenAProviderEventDataControlLocalViewUsingRealAtomics(kMaxSlots);
    for (auto counter = 0U; counter < 5U; ++counter)
    {
        unit_->AllocateNextSlot();
    }

    // When trying freeing one slot and trying to allocate another one
    unit_->EventReady(3, 1);
    const auto slot = unit_->AllocateNextSlot();

    // Then the freed slot is allocated
    EXPECT_EQ(slot.value(), 3);
}

TEST_F(ProviderEventDataControlLocalViewFixture, CanAllocateOldestSlotAfterOneSlotReady)
{
    // Given an initialized EventDataControl structure where all slots are allocated
    GivenAProviderEventDataControlLocalViewUsingRealAtomics(kMaxSlots);
    for (auto counter = 0U; counter < 5U; ++counter)
    {
        unit_->AllocateNextSlot();
    }

    // When trying freeing multiple slots and trying to allocate another one
    unit_->EventReady(4, 3);
    unit_->EventReady(2, 2);
    const auto slot = unit_->AllocateNextSlot();

    // Then the oldest (lowest timestamp) slot is allocated
    EXPECT_EQ(slot.value(), 2);
}

// Initially we had a 'randomized allocate or free logic'.
// But because of our excessive retry-logic (Ticket-188373) in case of slot exhaustion,
// this lead to huge test runtimes/timeouts.
// So we now favor an alternating allocate/free approach, which avoids this issue
TEST_F(ProviderEventDataControlLocalViewFixture, MultithreadedSlotAllocationDeallocation)
{
    // Given an empty EventDataControl
    GivenAProviderEventDataControlLocalViewUsingRealAtomics(kMaxSlots);

    std::atomic<EventSlotStatus::EventTimeStamp> time_stamp{1};
    auto fuzzer = [this, &time_stamp]() {
        // Worker that alternates between slot allocation and deallocation, ensuring an increasing time stamp
        std::vector<SlotIndexType> allocated_events{};
        bool allocate{false};
        for (int i = 0; i < 1000; i++)
        {
            if ((allocate = !allocate))
            {
                const auto slot = unit_->AllocateNextSlot();
                if (slot.has_value())
                {
                    allocated_events.push_back(slot.value());
                }
            }
            else
            {
                if (!allocated_events.empty())
                {
                    const auto index = RandomNumberBetween(0, allocated_events.size() - 1);
                    unit_->EventReady(allocated_events[index], ++time_stamp);
                }
            }
        }
    };

    // When accessing it randomly from multiple threads
    std::vector<std::thread> thread_pool{};
    for (int i = 0; i < 10; i++)
    {
        thread_pool.emplace_back(fuzzer);
    }

    for (auto& thread : thread_pool)
    {
        thread.join();
    }

    // Then no race-condition or memory corruption occurs
}

TEST_F(ProviderEventDataControlLocalViewFixture, AllocatedSlotsCanBeCleanedUp)
{
    RecordProperty("Description", "Tests that all allocated slots can be cleaned up at once.");

    // Given an initialized EventDataControl structure, with allocated slots
    GivenAProviderEventDataControlLocalViewUsingRealAtomics(kMaxSlots);
    const auto first_slot = unit_->AllocateNextSlot();
    const auto second_slot = unit_->AllocateNextSlot();

    // When cleaning up allocations
    unit_->RemoveAllocationsForWriting();

    // Then the allocated slots are no longer in writing
    EXPECT_FALSE((*unit_)[first_slot.value()].IsInWriting());
    EXPECT_FALSE((*unit_)[second_slot.value()].IsInWriting());
}

using EventDataControlDeathTest = ProviderEventDataControlLocalViewFixture;
TEST_F(EventDataControlDeathTest, FailingToCleanUpSlotDueToOtherThreadModifyingAtomicTerminates)
{
    GivenAProviderEventDataControlLocalViewUsingMockedAtomics(kMaxSlots);

    // and given that load returns that the slot is in writing
    EventSlotStatus event_slot_status_in_writing{};
    event_slot_status_in_writing.SetReferenceCount(kSlotIsInWriting);
    ON_CALL(*atomic_mock_, load(_))
        .WillByDefault(Return(static_cast<EventSlotStatus::value_type>(event_slot_status_in_writing)));

    // and that compare_exchange_weak returns false due to another thread modifying the atomic concurrently
    ON_CALL(*atomic_mock_, compare_exchange_weak(_, _, _)).WillByDefault(Return(false));

    // When cleaning up allocations
    // Then the program terminates
    EXPECT_DEATH(unit_mock_->RemoveAllocationsForWriting(), ".*");
}

}  // namespace
}  // namespace score::mw::com::impl::lola
