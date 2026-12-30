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
#include "score/memory/shared/shared_memory_test_resources.h"

#include "gtest/gtest.h"

#include <array>
#include <memory>

using ::testing::_;
using ::testing::AtMost;
using ::testing::InSequence;
using ::testing::Return;
using ::testing::StrEq;

using Mman = ::score::os::Mman;
using Fcntl = score::os::Fcntl;
using Error = score::os::Error;

namespace score::memory::shared::test
{

using ControlBlock = SharedMemoryResourceTestAttorney::ControlBlock;

namespace
{

// Counts the invocations of the initialization callback and reports them to a mock, so that tests can check at which
// point of the mocked OS call sequence the callback runs.
struct InitializeCallbackProbe
{
    std::int32_t calls{0};
    ::testing::MockFunction<void()> checkpoint{};
};

SharedMemoryResource::InitializeCallback MakeInitializeCallback(InitializeCallbackProbe& probe)
{
    return [&probe](std::shared_ptr<ManagedMemoryResource>) {
        ++probe.calls;
        probe.checkpoint.Call();
    };
}

}  // namespace

using SharedMemoryResourceCreateOrOpenTest = SharedMemoryResourceTest;
TEST_F(SharedMemoryResourceCreateOrOpenTest, OpeningAlreadyCreatedSharedMemorySucceeds)
{
    InSequence sequence{};
    constexpr std::int32_t file_descriptor = 5;
    constexpr bool is_read_write = true;

    // We can successfully open the shared memory when it already exists
    expectSharedMemorySuccessfullyOpened(file_descriptor, is_read_write);

    // When creating or opening a shared memory region with CreateOrOpen
    auto resource_result = SharedMemoryResourceTestAttorney::CreateOrOpen(
        TestValues::sharedMemorySegmentPath, TestValues::some_share_memory_size, emptyInitCallback);
    ASSERT_TRUE(resource_result.has_value());
}

TEST_F(SharedMemoryResourceCreateOrOpenTest, SharedMemoryCreatedUnderTheSameLockWhenItDoesNotAlreadyExist)
{
    InSequence sequence{};
    constexpr std::int32_t file_descriptor = 5;
    constexpr std::int32_t lock_file_descriptor = 10;
    constexpr bool is_read_write = true;
    InitializeCallbackProbe probe{};

    // Given that we acquire the lock file exactly once
    expectCreateLockFileReturns(TestValues::sharedMemorySegmentLockPath, lock_file_descriptor);

    // And the shared memory region doesn't exist
    expectShmOpenReturns(TestValues::sharedMemorySegmentPath,
                         score::cpp::make_unexpected(Error::createFromErrno(ENOENT)),
                         is_read_write);

    // Then we create the shared memory region without releasing the lock file in between
    // the data region, where mmap shall place the mapping (which would in reality ALWAYS PAGE aligned) should be
    // max-aligned
    alignas(alignof(std::max_align_t)) std::array<std::uint8_t, 500U> dataRegion{};
    expectSharedMemoryCreatedWithHeldLock(file_descriptor, dataRegion.data());

    // and call the initialization callback exactly once
    EXPECT_CALL(probe.checkpoint, Call()).Times(1);

    // and only afterwards release the lock file
    EXPECT_CALL(*unistd_mock_, close(lock_file_descriptor));
    EXPECT_CALL(*unistd_mock_, unlink(StrEq(TestValues::sharedMemorySegmentLockPath)));

    // and the memory region is safely unmapped on destruction
    EXPECT_CALL(*mman_mock_, munmap(_, _));
    EXPECT_CALL(*unistd_mock_, close(file_descriptor));

    // When creating or opening a shared memory region with CreateOrOpen
    auto resource_result = SharedMemoryResourceTestAttorney::CreateOrOpen(
        TestValues::sharedMemorySegmentPath, TestValues::some_share_memory_size, MakeInitializeCallback(probe));
    ASSERT_TRUE(resource_result.has_value());

    // Then our initialization callback was invoked exactly once
    EXPECT_EQ(probe.calls, 1);
    auto* controlBlock = reinterpret_cast<ControlBlock*>(dataRegion.data());
    // and the SharedMemoryResource has already allocated the bytes for the control block plus eventually some
    // padding, to make sure that user-data allocation starts at a worst-case aligned address.
    // (see SharedMemoryResource::initializeControlBlock())
    EXPECT_GE(controlBlock->alreadyAllocatedBytes, sizeof(ControlBlock));
    EXPECT_LT(controlBlock->alreadyAllocatedBytes, (sizeof(ControlBlock) + alignof(std::max_align_t)));
}

TEST_F(SharedMemoryResourceCreateOrOpenTest, CreateOrOpenOpensRegionCreatedByLockUnawareProcessBetweenOpenAndCreate)
{
    InSequence sequence{};
    constexpr std::int32_t file_descriptor = 5;
    constexpr std::int32_t lock_file_descriptor = 10;
    constexpr bool is_read_write = true;
    InitializeCallbackProbe probe{};

    // Given that we acquire the lock file exactly once
    expectCreateLockFileReturns(TestValues::sharedMemorySegmentLockPath, lock_file_descriptor);

    // And the shared memory region doesn't exist when we first try to open it
    expectShmOpenReturns(TestValues::sharedMemorySegmentPath,
                         score::cpp::make_unexpected(Error::createFromErrno(ENOENT)),
                         is_read_write);

    // But a process which does not respect the lock file has created it when we try to create it
    expectShmOpenWithCreateFlagReturns(TestValues::sharedMemorySegmentPath,
                                       score::cpp::make_unexpected(Error::createFromErrno(EEXIST)));

    // Then we open it exactly once more while still holding the lock file
    expectSharedMemoryOpenedWithHeldLock(file_descriptor, is_read_write);

    // and afterwards release the lock file
    EXPECT_CALL(*unistd_mock_, close(lock_file_descriptor));
    EXPECT_CALL(*unistd_mock_, unlink(StrEq(TestValues::sharedMemorySegmentLockPath)));

    // and the memory region is safely unmapped on destruction
    EXPECT_CALL(*mman_mock_, munmap(_, _));
    EXPECT_CALL(*unistd_mock_, close(file_descriptor));

    // When creating or opening a shared memory region with CreateOrOpen
    auto resource_result = SharedMemoryResourceTestAttorney::CreateOrOpen(
        TestValues::sharedMemorySegmentPath, TestValues::some_share_memory_size, MakeInitializeCallback(probe));
    ASSERT_TRUE(resource_result.has_value());

    // And the initialization callback will not be called
    EXPECT_EQ(probe.calls, 0);
}

TEST_F(SharedMemoryResourceCreateOrOpenTest, CreateOrOpenReturnsNoSuchFileWhenRegionStillMissingAfterObjectExists)
{
    InSequence sequence{};
    constexpr std::int32_t lock_file_descriptor = 10;
    constexpr bool is_read_write = true;
    InitializeCallbackProbe probe{};

    // Given that we acquire the lock file exactly once
    expectCreateLockFileReturns(TestValues::sharedMemorySegmentLockPath, lock_file_descriptor);

    // And the shared memory region doesn't exist when we first try to open it
    expectShmOpenReturns(TestValues::sharedMemorySegmentPath,
                         score::cpp::make_unexpected(Error::createFromErrno(ENOENT)),
                         is_read_write);

    // And the creation fails because the shared memory region exists
    expectShmOpenWithCreateFlagReturns(TestValues::sharedMemorySegmentPath,
                                       score::cpp::make_unexpected(Error::createFromErrno(EEXIST)));

    // But it is gone again when we open it the second time
    expectShmOpenReturns(TestValues::sharedMemorySegmentPath,
                         score::cpp::make_unexpected(Error::createFromErrno(ENOENT)),
                         is_read_write);

    // Then the lock file is released and no further attempt is made
    EXPECT_CALL(*unistd_mock_, close(lock_file_descriptor));
    EXPECT_CALL(*unistd_mock_, unlink(StrEq(TestValues::sharedMemorySegmentLockPath)));

    // When creating or opening a shared memory region with CreateOrOpen
    auto resource_result = SharedMemoryResourceTestAttorney::CreateOrOpen(
        TestValues::sharedMemorySegmentPath, TestValues::some_share_memory_size, MakeInitializeCallback(probe));

    // Then the error of the second open attempt is returned
    ASSERT_FALSE(resource_result.has_value());
    EXPECT_EQ(resource_result.error(), Error::Code::kNoSuchFileOrDirectory);
    EXPECT_EQ(probe.calls, 0);
}

TEST_F(SharedMemoryResourceCreateOrOpenTest, CreateOrOpenReturnsErrorOfSecondOpenAttemptAfterObjectExists)
{
    InSequence sequence{};
    constexpr std::int32_t lock_file_descriptor = 10;
    constexpr bool is_read_write = true;
    InitializeCallbackProbe probe{};

    // Given that we acquire the lock file exactly once
    expectCreateLockFileReturns(TestValues::sharedMemorySegmentLockPath, lock_file_descriptor);

    // And the shared memory region doesn't exist when we first try to open it
    expectShmOpenReturns(TestValues::sharedMemorySegmentPath,
                         score::cpp::make_unexpected(Error::createFromErrno(ENOENT)),
                         is_read_write);

    // And the creation fails because the shared memory region exists
    expectShmOpenWithCreateFlagReturns(TestValues::sharedMemorySegmentPath,
                                       score::cpp::make_unexpected(Error::createFromErrno(EEXIST)));

    // But we are not allowed to open it
    expectShmOpenReturns(TestValues::sharedMemorySegmentPath,
                         score::cpp::make_unexpected(Error::createFromErrno(EACCES)),
                         is_read_write);

    // Then the lock file is released
    EXPECT_CALL(*unistd_mock_, close(lock_file_descriptor));
    EXPECT_CALL(*unistd_mock_, unlink(StrEq(TestValues::sharedMemorySegmentLockPath)));

    // When creating or opening a shared memory region with CreateOrOpen
    auto resource_result = SharedMemoryResourceTestAttorney::CreateOrOpen(
        TestValues::sharedMemorySegmentPath, TestValues::some_share_memory_size, MakeInitializeCallback(probe));

    // Then the error of the second open attempt is returned
    ASSERT_FALSE(resource_result.has_value());
    EXPECT_EQ(resource_result.error(), Error::Code::kPermissionDenied);
    EXPECT_EQ(probe.calls, 0);
}

TEST_F(SharedMemoryResourceCreateOrOpenTest, CreateOrOpenWaitsForLockHeldByAnotherProcessAndThenCreates)
{
    InSequence sequence{};
    constexpr std::int32_t file_descriptor = 5;
    constexpr std::int32_t lock_file_descriptor = 10;
    constexpr bool is_read_write = true;
    InitializeCallbackProbe probe{};

    // Given that another process holds the lock file when we try to acquire it
    expectCreateLockFileReturns(TestValues::sharedMemorySegmentLockPath,
                                score::cpp::make_unexpected(Error::createFromErrno(EEXIST)));

    // and it releases the lock file after a while without having created the shared memory region
    expectOpenLockFileReturns(TestValues::sharedMemorySegmentLockPath, score::cpp::blank{});
    expectOpenLockFileReturns(TestValues::sharedMemorySegmentLockPath,
                              score::cpp::make_unexpected(Error::createFromErrno(ENOENT)));

    // Then we acquire the lock file
    expectCreateLockFileReturns(TestValues::sharedMemorySegmentLockPath, lock_file_descriptor);

    // find no shared memory region and create it under the same lock
    expectShmOpenReturns(TestValues::sharedMemorySegmentPath,
                         score::cpp::make_unexpected(Error::createFromErrno(ENOENT)),
                         is_read_write);
    alignas(alignof(std::max_align_t)) std::array<std::uint8_t, 500U> dataRegion{};
    expectSharedMemoryCreatedWithHeldLock(file_descriptor, dataRegion.data());
    EXPECT_CALL(probe.checkpoint, Call()).Times(1);
    EXPECT_CALL(*unistd_mock_, close(lock_file_descriptor));
    EXPECT_CALL(*unistd_mock_, unlink(StrEq(TestValues::sharedMemorySegmentLockPath)));

    // and the memory region is safely unmapped on destruction
    EXPECT_CALL(*mman_mock_, munmap(_, _));
    EXPECT_CALL(*unistd_mock_, close(file_descriptor));

    // When creating or opening a shared memory region with CreateOrOpen
    auto resource_result = SharedMemoryResourceTestAttorney::CreateOrOpen(
        TestValues::sharedMemorySegmentPath, TestValues::some_share_memory_size, MakeInitializeCallback(probe));
    ASSERT_TRUE(resource_result.has_value());

    // And the initialization callback was invoked exactly once
    EXPECT_EQ(probe.calls, 1);
}

TEST_F(SharedMemoryResourceCreateOrOpenTest, CreateOrOpenWaitsForLockHeldByCreatorAndThenOpens)
{
    InSequence sequence{};
    constexpr std::int32_t file_descriptor = 5;
    constexpr std::int32_t lock_file_descriptor = 10;
    constexpr bool is_read_write = true;
    InitializeCallbackProbe probe{};

    // Given that another process holds the lock file because it is creating the shared memory region
    expectCreateLockFileReturns(TestValues::sharedMemorySegmentLockPath,
                                score::cpp::make_unexpected(Error::createFromErrno(EEXIST)));

    // and it releases the lock file after it has created the shared memory region
    expectOpenLockFileReturns(TestValues::sharedMemorySegmentLockPath, score::cpp::blank{});
    expectOpenLockFileReturns(TestValues::sharedMemorySegmentLockPath,
                              score::cpp::make_unexpected(Error::createFromErrno(ENOENT)));

    // Then we acquire the lock file and open the shared memory region without creating it
    expectCreateLockFileReturns(TestValues::sharedMemorySegmentLockPath, lock_file_descriptor);
    expectSharedMemoryOpenedWithHeldLock(file_descriptor, is_read_write);
    EXPECT_CALL(*unistd_mock_, close(lock_file_descriptor));
    EXPECT_CALL(*unistd_mock_, unlink(StrEq(TestValues::sharedMemorySegmentLockPath)));

    // and the memory region is safely unmapped on destruction
    EXPECT_CALL(*mman_mock_, munmap(_, _));
    EXPECT_CALL(*unistd_mock_, close(file_descriptor));

    // When creating or opening a shared memory region with CreateOrOpen
    auto resource_result = SharedMemoryResourceTestAttorney::CreateOrOpen(
        TestValues::sharedMemorySegmentPath, TestValues::some_share_memory_size, MakeInitializeCallback(probe));
    ASSERT_TRUE(resource_result.has_value());

    // And the initialization callback was not invoked
    EXPECT_EQ(probe.calls, 0);
}

using SharedMemoryResourceCreateOrOpenDeathTest = SharedMemoryResourceCreateOrOpenTest;
TEST_F(SharedMemoryResourceCreateOrOpenDeathTest, OpeningSharedMemoryWithUnknownErrorTerminates)
{
    InSequence sequence{};
    constexpr bool is_death_test = true;

    // Given that we successfully acquire the lock file
    constexpr std::int32_t lock_file_descriptor = 10;
    expectCreateLockFileReturns(TestValues::sharedMemorySegmentLockPath, lock_file_descriptor, is_death_test);

    // And we get an unknown error when trying to open the shared memory region
    expectShmOpenReturns(TestValues::sharedMemorySegmentPath,
                         score::cpp::make_unexpected(Error::createFromErrno(EOF)),
                         true,
                         is_death_test);

    // Then the program terminates when creating or opening a shared memory region with CreateOrOpen
    EXPECT_DEATH(SharedMemoryResourceTestAttorney::CreateOrOpen(
                     TestValues::sharedMemorySegmentPath, TestValues::some_share_memory_size, emptyInitCallback),
                 ".*");
}

TEST_F(SharedMemoryResourceCreateOrOpenDeathTest, CreateOrOpenTerminatesProcessIfLockfileIsAlwaysThere)
{
    InSequence sequence{};
    constexpr bool is_death_test = true;

    // Given that lock file creation fails (another process holds it)
    expectCreateLockFileReturns(TestValues::sharedMemorySegmentLockPath,
                                score::cpp::make_unexpected(Error::createFromErrno(EEXIST)),
                                is_death_test);
    // And the lock file is always present (never goes away)
    expectOpenLockFileReturns(TestValues::sharedMemorySegmentLockPath, score::cpp::blank{}, is_death_test);

    // Then the program terminates when creating or opening a shared memory region with CreateOrOpen
    EXPECT_DEATH(SharedMemoryResourceTestAttorney::CreateOrOpen(
                     TestValues::sharedMemorySegmentPath, TestValues::some_share_memory_size, emptyInitCallback),
                 ".*");
}

}  // namespace score::memory::shared::test
