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
#include "score/mw/com/impl/bindings/lola/service_discovery/client/lazy_inotify_instance.h"

#include "score/os/utils/inotify/inotify_instance_mock.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <cerrno>
#include <chrono>
#include <future>
#include <memory>

namespace score::mw::com::impl::lola
{
namespace
{

using os::Error;
using os::Inotify;
using os::InotifyEvent;
using os::InotifyInstance;
using os::InotifyInstanceMock;
using os::InotifyWatchDescriptor;
using ::testing::_;
using ::testing::Return;
using ::testing::StrictMock;

class LazyInotifyInstanceTest : public ::testing::Test
{
  protected:
    /// @brief Hands out mock_ to the first factory call; fails the test if called more than once.
    LazyInotifyInstance::Factory Factory()
    {
        return [this]() -> std::unique_ptr<InotifyInstance> {
            EXPECT_FALSE(factory_called_) << "the real instance must only be constructed once";
            factory_called_ = true;
            return std::move(mock_);
        };
    }

    bool factory_called_{false};
    std::unique_ptr<InotifyInstance> mock_{std::make_unique<StrictMock<InotifyInstanceMock>>()};
    StrictMock<InotifyInstanceMock>* const mock_ptr_{static_cast<StrictMock<InotifyInstanceMock>*>(mock_.get())};
};

TEST_F(LazyInotifyInstanceTest, DoesNotConstructRealInstanceBeforeFirstAddWatch)
{
    const LazyInotifyInstance sut{Factory()};

    EXPECT_FALSE(factory_called_);
}

TEST_F(LazyInotifyInstanceTest, IsValidBeforeFirstAddWatch)
{
    const LazyInotifyInstance sut{Factory()};

    EXPECT_TRUE(sut.IsValid().has_value());
}

TEST_F(LazyInotifyInstanceTest, ConstructsRealInstanceOnFirstAddWatchOnly)
{
    EXPECT_CALL(*mock_ptr_, AddWatch(_, _)).WillOnce(Return(InotifyWatchDescriptor{1}));

    LazyInotifyInstance sut{Factory()};
    EXPECT_TRUE(sut.AddWatch("/tmp", Inotify::EventMask::kInCreate).has_value());
    EXPECT_TRUE(factory_called_);

    // A second AddWatch() must reuse the same real instance instead of calling the factory again.
    EXPECT_CALL(*mock_ptr_, AddWatch(_, _)).WillOnce(Return(InotifyWatchDescriptor{2}));
    EXPECT_TRUE(sut.AddWatch("/tmp", Inotify::EventMask::kInCreate).has_value());
}

TEST_F(LazyInotifyInstanceTest, DelegatesToRealInstanceAfterFirstAddWatch)
{
    EXPECT_CALL(*mock_ptr_, AddWatch(_, _)).WillOnce(Return(InotifyWatchDescriptor{1}));
    EXPECT_CALL(*mock_ptr_, IsValid()).WillOnce(Return(score::cpp::expected_blank<Error>{}));
    EXPECT_CALL(*mock_ptr_, RemoveWatch(InotifyWatchDescriptor{1}))
        .WillOnce(Return(score::cpp::expected_blank<Error>{}));
    EXPECT_CALL(*mock_ptr_, Close());

    LazyInotifyInstance sut{Factory()};
    ASSERT_TRUE(sut.AddWatch("/tmp", Inotify::EventMask::kInCreate).has_value());

    EXPECT_TRUE(sut.IsValid().has_value());
    EXPECT_TRUE(sut.RemoveWatch(InotifyWatchDescriptor{1}).has_value());
    sut.Close();
}

TEST_F(LazyInotifyInstanceTest, RemoveWatchFailsBeforeFirstAddWatch)
{
    LazyInotifyInstance sut{Factory()};

    EXPECT_FALSE(sut.RemoveWatch(InotifyWatchDescriptor{1}).has_value());
    EXPECT_FALSE(factory_called_);
}

TEST_F(LazyInotifyInstanceTest, ReadBlocksUntilFirstAddWatchThenDelegates)
{
    std::promise<void> read_called{};
    EXPECT_CALL(*mock_ptr_, AddWatch(_, _)).WillOnce(Return(InotifyWatchDescriptor{1}));
    EXPECT_CALL(*mock_ptr_, IsValid()).WillRepeatedly(Return(score::cpp::expected_blank<Error>{}));
    EXPECT_CALL(*mock_ptr_, Read()).WillOnce([&read_called] {
        read_called.set_value();
        return score::cpp::static_vector<InotifyEvent, InotifyInstance::max_events>{};
    });

    LazyInotifyInstance sut{Factory()};
    auto read_result = std::async(std::launch::async, [&sut] {
        return sut.Read();
    });

    // Read() must still be blocked: nothing has called AddWatch() yet.
    EXPECT_EQ(read_result.wait_for(std::chrono::milliseconds{50}), std::future_status::timeout);

    ASSERT_TRUE(sut.AddWatch("/tmp", Inotify::EventMask::kInCreate).has_value());
    read_called.get_future().wait();
    EXPECT_TRUE(read_result.get().has_value());
}

TEST_F(LazyInotifyInstanceTest, CloseBeforeFirstAddWatchUnblocksReadWithoutConstructingRealInstance)
{
    LazyInotifyInstance sut{Factory()};
    auto read_result = std::async(std::launch::async, [&sut] {
        return sut.Read();
    });

    EXPECT_EQ(read_result.wait_for(std::chrono::milliseconds{50}), std::future_status::timeout);

    sut.Close();

    const auto result = read_result.get();
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), Error::Code::kOperationWasInterruptedBySignal);
    EXPECT_FALSE(factory_called_);
}

TEST_F(LazyInotifyInstanceTest, ReadAfterCloseBeforeFirstAddWatchReturnsImmediately)
{
    LazyInotifyInstance sut{Factory()};
    sut.Close();

    const auto result = sut.Read();
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), Error::Code::kOperationWasInterruptedBySignal);
}

TEST_F(LazyInotifyInstanceTest, AddWatchAfterCloseFailsWithoutConstructingRealInstance)
{
    LazyInotifyInstance sut{Factory()};
    sut.Close();

    const auto result = sut.AddWatch("/tmp", Inotify::EventMask::kInCreate);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), Error::Code::kBadFileDescriptor);
    EXPECT_FALSE(factory_called_);
}

TEST_F(LazyInotifyInstanceTest, AddWatchPropagatesErrorOfRealInstance)
{
    EXPECT_CALL(*mock_ptr_, AddWatch(_, _))
        .WillOnce(Return(score::cpp::make_unexpected(Error::createFromErrno(EINVAL))));

    LazyInotifyInstance sut{Factory()};
    const auto result = sut.AddWatch("/tmp", Inotify::EventMask::kInCreate);

    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), Error::Code::kInvalidArgument);
}

TEST_F(LazyInotifyInstanceTest, ReadBlocksUntilCloseInsteadOfBusyFailingWhenRealInstanceIsInvalid)
{
    EXPECT_CALL(*mock_ptr_, AddWatch(_, _))
        .WillOnce(Return(score::cpp::make_unexpected(Error::createFromErrno(EINVAL))));
    EXPECT_CALL(*mock_ptr_, IsValid())
        .WillRepeatedly(Return(score::cpp::make_unexpected(Error::createFromErrno(EBADF))));
    EXPECT_CALL(*mock_ptr_, Close());

    LazyInotifyInstance sut{Factory()};
    ASSERT_FALSE(sut.AddWatch("/tmp", Inotify::EventMask::kInCreate).has_value());

    auto read_result = std::async(std::launch::async, [&sut] {
        return sut.Read();
    });

    // Read() must not busy-fail: a failed construction of the real instance cannot be retried before Close().
    EXPECT_EQ(read_result.wait_for(std::chrono::milliseconds{50}), std::future_status::timeout);

    sut.Close();

    const auto result = read_result.get();
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), Error::Code::kOperationWasInterruptedBySignal);
}

TEST_F(LazyInotifyInstanceTest, ReadAfterCloseReturnsImmediatelyWhenRealInstanceIsInvalid)
{
    EXPECT_CALL(*mock_ptr_, AddWatch(_, _))
        .WillOnce(Return(score::cpp::make_unexpected(Error::createFromErrno(EINVAL))));
    EXPECT_CALL(*mock_ptr_, IsValid())
        .WillRepeatedly(Return(score::cpp::make_unexpected(Error::createFromErrno(EBADF))));
    EXPECT_CALL(*mock_ptr_, Close());

    LazyInotifyInstance sut{Factory()};
    ASSERT_FALSE(sut.AddWatch("/tmp", Inotify::EventMask::kInCreate).has_value());
    sut.Close();

    const auto result = sut.Read();
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), Error::Code::kOperationWasInterruptedBySignal);
}

TEST_F(LazyInotifyInstanceTest, CloseIsNotBlockedByReadInProgressOnRealInstance)
{
    using ReadResult =
        score::cpp::expected<score::cpp::static_vector<InotifyEvent, InotifyInstance::max_events>, Error>;
    std::promise<void> read_entered{};
    std::promise<void> close_called{};
    auto close_called_future = close_called.get_future();
    EXPECT_CALL(*mock_ptr_, AddWatch(_, _)).WillOnce(Return(InotifyWatchDescriptor{1}));
    EXPECT_CALL(*mock_ptr_, IsValid()).WillRepeatedly(Return(score::cpp::expected_blank<Error>{}));
    EXPECT_CALL(*mock_ptr_, Read()).WillOnce([&read_entered, &close_called_future]() -> ReadResult {
        read_entered.set_value();
        close_called_future.wait();
        return score::cpp::make_unexpected(Error::createFromErrno(EINTR));
    });
    EXPECT_CALL(*mock_ptr_, Close()).WillOnce([&close_called] {
        close_called.set_value();
    });

    LazyInotifyInstance sut{Factory()};
    ASSERT_TRUE(sut.AddWatch("/tmp", Inotify::EventMask::kInCreate).has_value());
    auto read_result = std::async(std::launch::async, [&sut] {
        return sut.Read();
    });
    read_entered.get_future().wait();

    sut.Close();

    EXPECT_FALSE(read_result.get().has_value());
}

}  // namespace
}  // namespace score::mw::com::impl::lola
