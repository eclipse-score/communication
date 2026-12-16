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
#include <gtest/gtest.h>
#include <score/utility.hpp>

#include "score/message_passing/client_server_communication.h"
#include "score/message_passing/qnx_dispatch/qnx_dispatch_server.h"

#include "score/message_passing/resource_manager_fixture_base.h"

#include <array>
#include <chrono>
#include <future>
#include <optional>

namespace score::message_passing
{
namespace
{

using namespace ::testing;

using QnxDispatchMockedServerFixture = ResourceManagerFixtureBase;

TEST_F(QnxDispatchMockedServerFixture, ServerOpenConnectClientInfoFailure)
{
    const std::size_t index = kServerIndex;
    ResourceManagerMockHelper& helper = helpers_[index];

    WithEngineRunning();

    ServiceProtocolConfig protocol_config{"fake_path", 0U, 0U, 0U};
    IServerFactory::ServerConfig server_config{};
    detail::QnxDispatchServer server{engine_, protocol_config, server_config};

    auto connect_callback = [this](IServerConnection&) -> void* {
        return nullptr;
    };

    ExpectServerAttached();
    EXPECT_CALL(*channel_, ConnectClientInfo)
        .WillOnce(Return(score::cpp::make_unexpected(score::os::Error::createFromErrno(EINVAL))));

    ExpectConnectionOpen();
    ASSERT_TRUE(server.StartListening(connect_callback, DisconnectCallback{}, MessageCallback{}, MessageCallback{})
                    .has_value());

    helper.HelperInsertIoOpen(score::cpp::blank{});
    EXPECT_EQ(helper.promises_.open.get_future().get(), EINVAL);

    ExpectServerDetached();
    server.StopListening();
}

TEST_F(QnxDispatchMockedServerFixture, ServerOpenConnectOcbAttachFailure)
{
    ::testing::Test::RecordProperty("lobster-tracing", "MessagePassing.OsIpcFaultHandling");
    ::testing::Test::RecordProperty("given", "QNX dispatch server listening with ``MockOs``");
    const std::size_t index = kServerIndex;
    ResourceManagerMockHelper& helper = helpers_[index];

    WithEngineRunning();

    ServiceProtocolConfig protocol_config{"fake_path", 0U, 0U, 0U};
    IServerFactory::ServerConfig server_config{};
    detail::QnxDispatchServer server{engine_, protocol_config, server_config};

    auto connect_callback = [this](IServerConnection&) -> void* {
        return nullptr;
    };

    ExpectServerAttached();
    ASSERT_TRUE(server.StartListening(connect_callback, DisconnectCallback{}, MessageCallback{}, MessageCallback{})
                    .has_value());

    ::testing::Test::RecordProperty(
        "when", "client open triggers ``ConnectClientInfo`` success but ``iofunc_ocb_attach`` returns ``EIO``");
    EXPECT_CALL(*channel_, ConnectClientInfo).Times(1);
    EXPECT_CALL(*iofunc_, iofunc_ocb_attach).WillOnce(Return(score::cpp::make_unexpected(EIO)));
    ExpectConnectionOpen();
    helper.HelperInsertIoOpen(score::cpp::blank{});
    ::testing::Test::RecordProperty("then", "server reports the open failure with error code ``EIO``");
    EXPECT_EQ(helper.promises_.open.get_future().get(), EIO);

    ExpectServerDetached();
    server.StopListening();
}

class QnxDispatchReplyFixture : public ResourceManagerFixtureBase
{
  protected:
    static constexpr std::chrono::seconds kTimeout{5};
    static constexpr std::array<std::uint8_t, 3U> kFirstMessage{1U, 2U, 3U};
    static constexpr std::array<std::uint8_t, 3U> kSecondMessage{4U, 5U, 6U};

    void SetUp() override
    {
        ResourceManagerFixtureBase::SetUp();
        WithEngineRunning();
        server_.emplace(
            engine_, ServiceProtocolConfig{"fake_path", 3U, 3U, 3U}, IServerFactory::ServerConfig{0U, 0U, 1U});
        ExpectServerAttached();
        EXPECT_CALL(*channel_, ConnectClientInfo).Times(1);
        EXPECT_CALL(*channel_, MsgDeliverEvent).Times(AnyNumber()).WillRepeatedly(Return(score::cpp::blank{}));
        ExpectConnectionOpen();
        ExpectConnectionAccepted();
        ASSERT_TRUE(server_
                        ->StartListening(
                            [this](IServerConnection& connection) -> std::uintptr_t {
                                connection_ = &connection;
                                return 0U;
                            },
                            [](IServerConnection&) {},
                            MessageCallback{},
                            [](IServerConnection&, score::cpp::span<const std::uint8_t>) -> score::cpp::blank {
                                return {};
                            })
                        .has_value());
        auto opened = helpers_[kServerIndex].promises_.open.get_future();
        helpers_[kServerIndex].HelperInsertIoOpen(score::cpp::blank{});
        ASSERT_EQ(opened.wait_for(kTimeout), std::future_status::ready);
        ASSERT_EQ(opened.get(), EOK);
        Request();
    }

    void TearDown() override
    {
        ReleaseRead();
        if (read_result_.valid())
        {
            FinishRead();
        }
        ExpectServerDetached();
        server_->StopListening();
        server_.reset();
        ResourceManagerFixtureBase::TearDown();
    }

    void Request()
    {
        EXPECT_CALL(*iofunc_, iofunc_write_verify).WillOnce(Return(score::cpp::blank{}));
        auto written = helpers_[kServerIndex].promises_.write.get_future();
        helpers_[kServerIndex].HelperInsertIoWrite(score::cpp::blank{}, _IO_XTYPE_NONE, 4U, 4U);
        ASSERT_EQ(written.wait_for(kTimeout), std::future_status::ready);
        EXPECT_EQ(written.get(), EOK);
        helpers_[kServerIndex].promises_.write = std::promise<std::int32_t>{};
    }

    void StartRead()
    {
        EXPECT_CALL(*iofunc_, iofunc_read_verify).WillOnce(Return(score::cpp::blank{}));
        read_result_ = helpers_[kServerIndex].promises_.read.get_future();
        helpers_[kServerIndex].HelperInsertIoRead(score::cpp::blank{}, _IO_XTYPE_NONE, 4U);
    }

    void FinishRead()
    {
        ASSERT_EQ(read_result_.wait_for(kTimeout), std::future_status::ready);
        EXPECT_EQ(read_result_.get(), _RESMGR_NOREPLY);
        helpers_[kServerIndex].promises_.read = std::promise<std::int32_t>{};
    }

    void ReadMessage(const detail::ServerToClient code, const score::cpp::span<const std::uint8_t> message)
    {
        EXPECT_CALL(*channel_, MsgReplyv)
            .WillOnce(
                [code, message](
                    auto, auto, const iov_t* const io, auto parts) -> score::cpp::expected_blank<score::os::Error> {
                    EXPECT_EQ(parts, 2U);
                    EXPECT_EQ(io[0].iov_len, 1U);
                    EXPECT_EQ(*static_cast<const std::uint8_t*>(io[0].iov_base), score::cpp::to_underlying(code));
                    const score::cpp::span<const std::uint8_t> payload{static_cast<const std::uint8_t*>(io[1].iov_base),
                                                                       io[1].iov_len};
                    EXPECT_THAT(payload, ElementsAreArray(message));
                    return {};
                });
        StartRead();
        FinishRead();
    }

    void ReleaseRead()
    {
        if (!read_released_)
        {
            read_released_ = true;
            release_read_.set_value();
        }
    }

    std::optional<detail::QnxDispatchServer> server_;
    IServerConnection* connection_{nullptr};
    std::future<std::int32_t> read_result_;
    std::promise<void> read_entered_;
    std::promise<void> release_read_;
    std::shared_future<void> read_release_{release_read_.get_future()};
    bool read_released_{false};
};

TEST_F(QnxDispatchReplyFixture, PendingEmptyReplySurvivesNotificationRetirement)
{
    ASSERT_TRUE(connection_->Notify(kFirstMessage).has_value());
    ASSERT_TRUE(connection_->Reply({}).has_value());
    Request();
    auto rejected = connection_->Reply(kSecondMessage);
    ASSERT_FALSE(rejected.has_value());
    EXPECT_EQ(rejected.error().GetOsDependentErrorCode(), ENOBUFS);

    ReadMessage(detail::ServerToClient::NOTIFY, kFirstMessage);
    rejected = connection_->Reply(kSecondMessage);
    ASSERT_FALSE(rejected.has_value());
    EXPECT_EQ(rejected.error().GetOsDependentErrorCode(), ENOBUFS);
    ReadMessage(detail::ServerToClient::REPLY, {});

    ASSERT_TRUE(connection_->Reply(kSecondMessage).has_value());
    ReadMessage(detail::ServerToClient::REPLY, kSecondMessage);
}

TEST_F(QnxDispatchReplyFixture, ReplySlotIsReleasedAfterNativeReadFailure)
{
    ASSERT_TRUE(connection_->Reply(kFirstMessage).has_value());
    EXPECT_CALL(*channel_, MsgReplyv)
        .WillOnce(Return(score::cpp::make_unexpected(score::os::Error::createFromErrno(EIO))));
    StartRead();
    FinishRead();

    Request();
    ASSERT_TRUE(connection_->Reply(kSecondMessage).has_value());
    ReadMessage(detail::ServerToClient::REPLY, kSecondMessage);
}

TEST_F(QnxDispatchReplyFixture, ConcurrentReplyCannotModifyPayloadDuringNativeRead)
{
    ASSERT_TRUE(connection_->Reply(kFirstMessage).has_value());
    Request();
    auto entered = read_entered_.get_future();
    EXPECT_CALL(*channel_, MsgReplyv)
        .WillOnce([this](auto, auto, const iov_t* const io, auto) -> score::cpp::expected_blank<score::os::Error> {
            const score::cpp::span<const std::uint8_t> borrowed{static_cast<const std::uint8_t*>(io[1].iov_base),
                                                                io[1].iov_len};
            EXPECT_THAT(borrowed, ElementsAreArray(kFirstMessage));
            read_entered_.set_value();
            EXPECT_EQ(read_release_.wait_for(kTimeout), std::future_status::ready);
            EXPECT_THAT(borrowed, ElementsAreArray(kFirstMessage));
            return {};
        });
    StartRead();
    const bool reading = entered.wait_for(kTimeout) == std::future_status::ready;
    if (!reading)
    {
        ReleaseRead();
    }
    ASSERT_TRUE(reading);

    std::promise<void> reply_entered;
    auto replying = reply_entered.get_future();
    auto second_reply = std::async(std::launch::async, [this, &reply_entered]() {
        reply_entered.set_value();
        return connection_->Reply(kSecondMessage);
    });
    const bool reply_started = replying.wait_for(kTimeout) == std::future_status::ready;
    if (reply_started)
    {
        EXPECT_EQ(second_reply.wait_for(std::chrono::milliseconds{100}), std::future_status::timeout);
    }
    ReleaseRead();
    EXPECT_TRUE(reply_started);
    FinishRead();
    ASSERT_EQ(second_reply.wait_for(kTimeout), std::future_status::ready);
    EXPECT_TRUE(second_reply.get().has_value());
    ReadMessage(detail::ServerToClient::REPLY, kSecondMessage);
}

}  // namespace
}  // namespace score::message_passing
