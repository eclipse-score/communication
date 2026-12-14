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

#include "score/message_passing/client_connection.h"
#include "score/message_passing/resource_manager_fixture_base.h"

#include <score/assert.hpp>

#include <array>
#include <atomic>
#include <chrono>
#include <future>
#include <iostream>
#include <limits>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

namespace score::message_passing
{
namespace
{

using namespace ::testing;

constexpr std::uint16_t kIomgrStickySelect = _IOMGR_PRIVATE_BASE;
constexpr std::uint16_t kIomgrInvalidCode = _IOMGR_PRIVATE_BASE + 1U;

constexpr std::int32_t kTestCoid = 4;

class ResourceManagerServerMock : public QnxDispatchEngine::ResourceManagerServer
{
  public:
    ResourceManagerServerMock(std::shared_ptr<QnxDispatchEngine> engine)
        : QnxDispatchEngine::ResourceManagerServer(std::move(engine))
    {
    }

    MOCK_METHOD(std::int32_t, ProcessConnect, (resmgr_context_t*, io_open_t*), (noexcept, override));
};

class ResourceManagerConnectionMock : public QnxDispatchEngine::ResourceManagerConnection
{
  public:
    MOCK_METHOD(bool, ProcessInput, (std::uint8_t code, score::cpp::span<const std::uint8_t>), (noexcept, override));
    MOCK_METHOD(void, ProcessDisconnect, (), (noexcept, override));
    MOCK_METHOD(bool, HasSomethingToRead, (), (noexcept, override));
    MOCK_METHOD(std::int32_t, ProcessReadRequest, (resmgr_context_t*), (noexcept, override));
};

class QnxDispatchEngineTestFixture : public ResourceManagerFixtureBase
{
  public:
    void SetUp() override
    {
        ResourceManagerFixtureBase::SetUp();
    }

    void TearDown() override
    {
        if (server_)
        {
            ExpectServerDetached();
            server_->Stop();
        }
        ResourceManagerFixtureBase::TearDown();
    }

    void WithEngineRunningAndServerAttached(LoggingCallback logger = {})
    {
        WithEngineRunning(std::move(logger));
        ExpectServerAttached();
        server_.emplace(engine_);
        QnxDispatchEngine::QnxResourcePath path{"fake_path"};
        EXPECT_TRUE(server_->Start(path));
    }

    void WithEngineRunningAndServerAttachedAndConnectionAccepted(LoggingCallback logger = {})
    {
        WithEngineRunningAndServerAttached(std::move(logger));
        ExpectConnectionOpen();
        ExpectConnectionAccepted();
        EXPECT_CALL(*server_, ProcessConnect)
            .Times(1)
            .WillOnce([this](resmgr_context_t* const ctp, io_open_t* const msg) {
                EXPECT_TRUE(server_helper_.HelperIsLocked());
                score::cpp::ignore = engine_->AttachConnection(ctp, msg, *server_, connection_);
                return EOK;
            });

        server_helper_.HelperInsertIoOpen(score::cpp::blank{});
        EXPECT_EQ(server_helper_.promises_.open.get_future().get(), EOK);
        server_helper_.promises_.open = std::promise<std::int32_t>();  // reset
        EXPECT_FALSE(server_helper_.HelperIsLocked());
    }

    std::optional<StrictMock<ResourceManagerServerMock>> server_;
    StrictMock<ResourceManagerConnectionMock> connection_;
    ResourceManagerMockHelper& server_helper_{helpers_[kServerIndex]};
};

using QnxDispatchEngineDeathTest = QnxDispatchEngineTestFixture;

TEST_F(QnxDispatchEngineDeathTest, EngineCreation_AttachTimerPulse)
{
    ExpectEngineInConstructionForDeathTests();

    EXPECT_CALL(*dispatch_, pulse_attach(_, _, QnxDispatchEngine::kTimerPulseCode, _, _))
        .Times(AnyNumber())
        .WillOnce(Return(kFakeOsError));

    std::optional<QnxDispatchEngine> engine;
    EXPECT_DEATH(engine.emplace(score::cpp::pmr::get_default_resource(), MoveMockOsResources()),
                 "Unable to attach timer pulse code");
}

TEST_F(QnxDispatchEngineDeathTest, EngineCreation_CreateTimer)
{
    ExpectEngineInConstructionForDeathTests();

    EXPECT_CALL(*dispatch_, pulse_attach(_, _, QnxDispatchEngine::kTimerPulseCode, _, _)).Times(AnyNumber());
    EXPECT_CALL(*dispatch_, pulse_attach(_, _, QnxDispatchEngine::kSelectPulseCode, _, _)).Times(AnyNumber());
    EXPECT_CALL(*dispatch_, pulse_attach(_, _, _PULSE_CODE_COIDDEATH, _, _)).Times(AnyNumber());

    EXPECT_CALL(*timer_, TimerCreate).Times(AnyNumber()).WillOnce(Return(kFakeOsError));

    std::optional<QnxDispatchEngine> engine;
    EXPECT_DEATH(engine.emplace(score::cpp::pmr::get_default_resource(), MoveMockOsResources()),
                 "Unable to create timer");
}

TEST_F(QnxDispatchEngineDeathTest, EngineCreation_SetUpResourceManager)
{
    ExpectEngineInConstructionForDeathTests();

    EXPECT_CALL(*dispatch_, pulse_attach(_, _, QnxDispatchEngine::kTimerPulseCode, _, _)).Times(AnyNumber());
    EXPECT_CALL(*dispatch_, pulse_attach(_, _, QnxDispatchEngine::kSelectPulseCode, _, _)).Times(AnyNumber());
    EXPECT_CALL(*dispatch_, pulse_attach(_, _, _PULSE_CODE_COIDDEATH, _, _)).Times(AnyNumber());
    EXPECT_CALL(*timer_, TimerCreate).Times(AnyNumber());

    EXPECT_CALL(*dispatch_, resmgr_attach(_, _, IsNull(), _, _, _, _, _))
        .Times(AnyNumber())
        .WillOnce(Return(kFakeOsError));

    std::optional<QnxDispatchEngine> engine;
    EXPECT_DEATH(engine.emplace(score::cpp::pmr::get_default_resource(), MoveMockOsResources()),
                 "Unable to set up resource manager operations");
}

TEST_F(QnxDispatchEngineTestFixture, EngineCreationAndDestruction)
{
    ExpectEngineConstructed();
    QnxDispatchEngine engine(score::cpp::pmr::get_default_resource(), MoveMockOsResources());

    // Check that dispatch_block error does not break dispatch loop
    server_helper_.HelperInsertDispatchBlockError(ENOMEM);

    ExpectEngineDestructed();
}

class QnxDispatchEngineMessageSizeTest : public QnxDispatchEngineTestFixture,
                                         public WithParamInterface<std::pair<std::uint32_t, std::uint32_t>>
{
};

TEST_P(QnxDispatchEngineMessageSizeTest, ConfiguresFullReceiveExtentBeforeContextAllocation)
{
    const auto [payload_size, receive_size] = GetParam();
    ExpectEngineConstructed(receive_size);
    EngineConfig config{};
    config.max_message_size = payload_size;
    QnxDispatchEngine engine(std::move(config), MoveMockOsResources());
    ExpectEngineDestructed();
}

constexpr auto kWriteOverhead = static_cast<std::uint32_t>(sizeof(io_write_t) + sizeof(std::uint8_t));
constexpr auto kMaxReceiveSize = static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max());

INSTANTIATE_TEST_SUITE_P(PayloadSizes,
                         QnxDispatchEngineMessageSizeTest,
                         Values(std::make_pair(0U, 2088U),
                                std::make_pair(2048U, 2088U),
                                std::make_pair(2088U - kWriteOverhead, 2088U),
                                std::make_pair(2089U - kWriteOverhead, 2089U),
                                std::make_pair(6000U, 6000U + kWriteOverhead),
                                std::make_pair(kMaxReceiveSize - kWriteOverhead, kMaxReceiveSize)));

TEST_F(QnxDispatchEngineDeathTest, EngineCreation_ReceiveSizeOverflow)
{
    EngineConfig config{};
    config.max_message_size = kMaxReceiveSize - kWriteOverhead + 1U;
    std::optional<QnxDispatchEngine> engine;
    EXPECT_DEATH(engine.emplace(std::move(config), MoveMockOsResources()),
                 "max_message_size exceeds the QNX receive size limit");
}

TEST_F(QnxDispatchEngineDeathTest, EngineCreation_MaximumUnsignedPayload)
{
    EngineConfig config{};
    config.max_message_size = std::numeric_limits<std::uint32_t>::max();
    std::optional<QnxDispatchEngine> engine;
    EXPECT_DEATH(engine.emplace(std::move(config), MoveMockOsResources()),
                 "max_message_size exceeds the QNX receive size limit");
}

TEST_F(QnxDispatchEngineDeathTest, PosixEndpoint_RegisterNotOnCallbackThread)
{
    ExpectEngineConstructed();
    QnxDispatchEngine engine(score::cpp::pmr::get_default_resource(), MoveMockOsResources());

    ISharedResourceEngine::PosixEndpointEntry posix_endpoint;
    EXPECT_DEATH(engine.RegisterPosixEndpoint(posix_endpoint), "");

    // For non-death fork:
    ExpectEngineDestructed();
}

TEST_F(QnxDispatchEngineDeathTest, PosixEndpoint_UnregisterNotOnCallbackThread)
{
    ExpectEngineConstructed();
    QnxDispatchEngine engine(score::cpp::pmr::get_default_resource(), MoveMockOsResources());

    ISharedResourceEngine::PosixEndpointEntry posix_endpoint;
    EXPECT_DEATH(engine.UnregisterPosixEndpoint(posix_endpoint), "");

    // For non-death fork:
    ExpectEngineDestructed();
}

TEST_F(QnxDispatchEngineTestFixture, ServerStart_Unsuccessful)
{
    WithEngineRunning();

    EXPECT_CALL(*dispatch_, resmgr_attach(_, _, NotNull(), _, _, _, _, _)).Times(1).WillOnce(Return(kFakeOsError));

    StrictMock<ResourceManagerServerMock> server{engine_};
    QnxDispatchEngine::QnxResourcePath path{"fake_path"};
    EXPECT_FALSE(server.Start(path));
}

TEST_F(QnxDispatchEngineTestFixture, ServerStartStop)
{
    WithEngineRunning();

    StrictMock<ResourceManagerServerMock> server{engine_};
    QnxDispatchEngine::QnxResourcePath path{"fake_path"};

    // shall be ignored by engine
    server.Stop();

    EXPECT_CALL(*dispatch_, resmgr_attach(_, _, NotNull(), _, _, _, _, _))
        .Times(1)
        .WillOnce(Return(kFakeResmgrServerId));
    EXPECT_CALL(*iofunc_, iofunc_attr_init).Times(1);
    EXPECT_TRUE(server.Start(path));

    EXPECT_CALL(*dispatch_, resmgr_detach(_, kFakeResmgrServerId, static_cast<std::uint32_t>(_RESMGR_DETACH_CLOSE)));
    server.Stop();
}

TEST_F(QnxDispatchEngineTestFixture, ServerOpenCheckFailure)
{
    WithEngineRunningAndServerAttached();

    ExpectConnectionOpen();
    server_helper_.HelperInsertIoOpen(score::cpp::unexpected{ENOMEM});
    EXPECT_EQ(server_helper_.promises_.open.get_future().get(), ENOMEM);
    EXPECT_FALSE(server_helper_.HelperIsLocked());
}

TEST_F(QnxDispatchEngineTestFixture, ServerOpenCheckSuccess)
{
    WithEngineRunningAndServerAttached();

    ExpectConnectionOpen();
    EXPECT_CALL(*server_, ProcessConnect).Times(1).WillOnce([this](auto&&...) {
        EXPECT_TRUE(server_helper_.HelperIsLocked());
        return EOK;
    });

    server_helper_.HelperInsertIoOpen(score::cpp::blank{});
    EXPECT_EQ(server_helper_.promises_.open.get_future().get(), EOK);
    EXPECT_FALSE(server_helper_.HelperIsLocked());
}

TEST_F(QnxDispatchEngineTestFixture, ServerOpenCheckSuccessConnectionAttached)
{
    WithEngineRunningAndServerAttached();

    ExpectConnectionOpen();
    EXPECT_CALL(*iofunc_, iofunc_ocb_attach).Times(1);

    StrictMock<ResourceManagerConnectionMock> connection;

    EXPECT_CALL(*server_, ProcessConnect)
        .Times(1)
        .WillOnce([this, &connection](resmgr_context_t* const ctp, io_open_t* const msg) {
            EXPECT_TRUE(server_helper_.HelperIsLocked());
            score::cpp::ignore = engine_->AttachConnection(ctp, msg, *server_, connection);
            return EOK;
        });

    server_helper_.HelperInsertIoOpen(score::cpp::blank{});
    EXPECT_EQ(server_helper_.promises_.open.get_future().get(), EOK);
    EXPECT_FALSE(server_helper_.HelperIsLocked());
}

TEST_F(QnxDispatchEngineTestFixture, ServerWriteChecksFailure)
{
    ::testing::Test::RecordProperty("lobster-tracing", "MessagePassing.BE_MessageTooBig");
    ::testing::Test::RecordProperty("given", "QNX dispatch engine with server attached and connection accepted");
    WithEngineRunningAndServerAttachedAndConnectionAccepted();

    EXPECT_CALL(*iofunc_, iofunc_write_verify)
        .Times(AnyNumber())
        .WillRepeatedly(Invoke(&server_helper_, &ResourceManagerMockHelper::iofunc_write_verify));

    ::testing::Test::RecordProperty(
        "when", "write requests arrive with invalid xtype, zero nbytes, or size exceeding protocol limit");
    // iofunc_write_verify unexpected
    server_helper_.HelperInsertIoWrite(score::cpp::unexpected{ENOMEM});
    ::testing::Test::RecordProperty(
        "then", "engine rejects each with ``ENOMEM``, ``ENOSYS``, ``EBADMSG``, or ``EMSGSIZE`` respectively");
    EXPECT_EQ(server_helper_.promises_.write.get_future().get(), ENOMEM);
    server_helper_.promises_.write = std::promise<std::int32_t>();  // reset

    // unsupported write request type
    server_helper_.HelperInsertIoWrite(score::cpp::blank{}, _IO_XTYPE_READDIR);
    EXPECT_EQ(server_helper_.promises_.write.get_future().get(), ENOSYS);
    server_helper_.promises_.write = std::promise<std::int32_t>();  // reset

    // too small write request size
    server_helper_.HelperInsertIoWrite(score::cpp::blank{}, _IO_XTYPE_NONE, 0UL, 4UL);
    EXPECT_EQ(server_helper_.promises_.write.get_future().get(), EBADMSG);
    server_helper_.promises_.write = std::promise<std::int32_t>();  // reset

    // too large write request size
    server_helper_.HelperInsertIoWrite(score::cpp::blank{}, _IO_XTYPE_NONE, 8UL, 4UL);
    EXPECT_EQ(server_helper_.promises_.write.get_future().get(), EMSGSIZE);
}

TEST_F(QnxDispatchEngineTestFixture, ServerWriteChecksSuccess)
{
    WithEngineRunningAndServerAttachedAndConnectionAccepted();

    EXPECT_CALL(*iofunc_, iofunc_write_verify)
        .Times(AnyNumber())
        .WillRepeatedly(Invoke(&server_helper_, &ResourceManagerMockHelper::iofunc_write_verify));

    EXPECT_CALL(connection_, ProcessInput)
        .Times(1)
        .WillOnce([](const std::uint8_t code, const score::cpp::span<const std::uint8_t> message) noexcept {
            EXPECT_EQ(code, 1U);
            EXPECT_EQ(message.size(), 3U);
            return true;
        });

    server_helper_.HelperInsertIoWrite(score::cpp::blank{}, _IO_XTYPE_NONE, 4UL, 4UL);
    EXPECT_EQ(server_helper_.promises_.write.get_future().get(), EOK);
}

TEST_F(QnxDispatchEngineTestFixture, ServerReadChecksFailure)
{
    WithEngineRunningAndServerAttachedAndConnectionAccepted();

    EXPECT_CALL(*iofunc_, iofunc_read_verify)
        .Times(AnyNumber())
        .WillRepeatedly(Invoke(&server_helper_, &ResourceManagerMockHelper::iofunc_read_verify));

    // iofunc_reaf_verify unexpected
    server_helper_.HelperInsertIoRead(score::cpp::unexpected{ENOMEM});
    EXPECT_EQ(server_helper_.promises_.read.get_future().get(), ENOMEM);
    server_helper_.promises_.read = std::promise<std::int32_t>();  // reset

    // unsupported read request type
    server_helper_.HelperInsertIoRead(score::cpp::blank{}, _IO_XTYPE_READDIR);
    EXPECT_EQ(server_helper_.promises_.read.get_future().get(), ENOSYS);
    server_helper_.promises_.read = std::promise<std::int32_t>();  // reset

    // too small read request size
    server_helper_.HelperInsertIoRead(score::cpp::blank{}, _IO_XTYPE_NONE, 0UL);
    EXPECT_EQ(server_helper_.promises_.read.get_future().get(), _RESMGR_NPARTS(0));
}

TEST_F(QnxDispatchEngineTestFixture, ServerReadChecksSuccess)
{
    WithEngineRunningAndServerAttachedAndConnectionAccepted();

    EXPECT_CALL(*iofunc_, iofunc_read_verify)
        .Times(AnyNumber())
        .WillRepeatedly(Invoke(&server_helper_, &ResourceManagerMockHelper::iofunc_read_verify));

    EXPECT_CALL(connection_, ProcessReadRequest).Times(1).WillOnce([](auto) noexcept {
        return _RESMGR_NPARTS(1);
    });

    server_helper_.HelperInsertIoRead(score::cpp::blank{}, _IO_XTYPE_NONE, 4UL);
    EXPECT_EQ(server_helper_.promises_.read.get_future().get(), _RESMGR_NPARTS(1));
}

TEST_F(QnxDispatchEngineTestFixture, ServerIoMsgSuccessScenarios)
{
    WithEngineRunningAndServerAttachedAndConnectionAccepted();
    {
        struct select_msg_t
        {
            _io_msg hdr;
            sigevent select_event;
            sigevent ping_event;
        };

        InSequence is;
        EXPECT_CALL(*dispatch_, resmgr_msgget).WillOnce(Return(sizeof(select_msg_t)));
        EXPECT_CALL(connection_, HasSomethingToRead).WillOnce(Return(false));

        EXPECT_CALL(*dispatch_, resmgr_msgget).WillOnce(Return(sizeof(select_msg_t)));
        EXPECT_CALL(connection_, HasSomethingToRead).WillOnce(Return(true));
        EXPECT_CALL(*channel_, MsgDeliverEvent).Times(1);
    }
    server_helper_.HelperInsertIoMsg(kIomgrStickySelect);
    EXPECT_EQ(server_helper_.promises_.msg.get_future().get(), EOK);
    server_helper_.promises_.msg = std::promise<std::int32_t>();  // reset

    server_helper_.HelperInsertIoMsg(kIomgrStickySelect);
    EXPECT_EQ(server_helper_.promises_.msg.get_future().get(), EOK);
}

TEST_F(QnxDispatchEngineTestFixture, ServerIoMsgFailureScenarios)
{
    WithEngineRunningAndServerAttachedAndConnectionAccepted();

    EXPECT_CALL(*dispatch_, resmgr_msgget)
        .WillOnce(Return(score::cpp::make_unexpected(score::os::Error::createFromErrno(EFAULT))))
        .WillOnce(Return(1U));

    server_helper_.HelperInsertIoMsg(kIomgrInvalidCode);
    EXPECT_EQ(server_helper_.promises_.msg.get_future().get(), ENOSYS);
    server_helper_.promises_.msg = std::promise<std::int32_t>();  // reset

    server_helper_.HelperInsertIoMsg(kIomgrStickySelect);
    EXPECT_EQ(server_helper_.promises_.msg.get_future().get(), EFAULT);
    server_helper_.promises_.msg = std::promise<std::int32_t>();  // reset

    server_helper_.HelperInsertIoMsg(kIomgrStickySelect);
    EXPECT_EQ(server_helper_.promises_.msg.get_future().get(), EBADMSG);
}

TEST_F(QnxDispatchEngineTestFixture, PosixEndpoint)
{
    WithEngineRunning();

    EXPECT_CALL(*channel_, MsgRegisterEvent).Times(2);
    EXPECT_CALL(*channel_, MsgSend).Times(1);
    EXPECT_CALL(*channel_, MsgUnregisterEvent).Times(2);

    // use the engine-provided way to run the code on the requirered thread
    ISharedResourceEngine::CommandQueueEntry command;
    std::promise<void> done;
    engine_->EnqueueCommand(
        command,
        ISharedResourceEngine::TimePoint{},
        [this, &done](auto) noexcept {
            ISharedResourceEngine::PosixEndpointEntry posix_endpoint{};
            posix_endpoint.disconnect = [&done]() {
                done.set_value();
            };
            engine_->RegisterPosixEndpoint(posix_endpoint);
            engine_->UnregisterPosixEndpoint(posix_endpoint);
        },
        this);
    done.get_future().wait();
}

TEST_F(QnxDispatchEngineTestFixture, PosixEndpointUnregistersEventsReturnedByRegistration)
{
    WithEngineRunning();

    // like the QNX kernel, MsgRegisterEvent() turns the sigevent into a handle in place;
    // MsgUnregisterEvent() only accepts that handle, not a sigevent rebuilt from the original values
    constexpr std::array<unsigned, 2U> kEventHandles{0x11U, 0x22U};
    std::size_t registered_count{0U};
    std::vector<sigevent> unregistered_events{};
    EXPECT_CALL(*channel_, MsgRegisterEvent)
        .Times(2)
        .WillRepeatedly([&kEventHandles, &registered_count](sigevent* const ev, auto) {
            ev->sigev_notify |= SIGEV_FLAG_HANDLE;
            ev->sigev_handle = kEventHandles.at(registered_count++);
            return score::cpp::expected_blank<score::os::Error>{};
        });
    EXPECT_CALL(*channel_, MsgSend).Times(1);
    EXPECT_CALL(*channel_, MsgUnregisterEvent).Times(2).WillRepeatedly([&unregistered_events](sigevent* const ev) {
        unregistered_events.push_back(*ev);
        return score::cpp::expected_blank<score::os::Error>{};
    });

    // use the engine-provided way to run the code on the requirered thread
    ISharedResourceEngine::CommandQueueEntry command;
    std::promise<void> done;
    engine_->EnqueueCommand(
        command,
        ISharedResourceEngine::TimePoint{},
        [this, &done](auto) noexcept {
            ISharedResourceEngine::PosixEndpointEntry posix_endpoint{};
            posix_endpoint.fd = kTestCoid;
            posix_endpoint.disconnect = [&done]() {
                done.set_value();
            };
            engine_->RegisterPosixEndpoint(posix_endpoint);
            engine_->UnregisterPosixEndpoint(posix_endpoint);
        },
        this);
    done.get_future().wait();

    ASSERT_EQ(unregistered_events.size(), kEventHandles.size());
    for (std::size_t i = 0U; i < kEventHandles.size(); ++i)
    {
        EXPECT_NE(unregistered_events[i].sigev_notify & SIGEV_FLAG_HANDLE, 0);
        EXPECT_EQ(unregistered_events[i].sigev_handle, kEventHandles[i]);
    }
}

TEST_F(QnxDispatchEngineTestFixture, PosixEndpointEventFailures)
{
    std::int32_t register_error_counter{0};
    std::int32_t send_error_counter{0};
    LoggingCallback logger = [&register_error_counter, &send_error_counter](LogSeverity severity,
                                                                            LogItems items) -> void {
        if ((severity == LogSeverity::kError) && (items.size() > 2U) &&
            std::holds_alternative<std::string_view>(items[2]))
        {
            const auto& desc = std::get<std::string_view>(items[2]);
            if (desc.find("MsgRegisterEvent") != desc.npos)
            {
                ++register_error_counter;
            }
            if (desc.find("MsgSend") != desc.npos)
            {
                ++send_error_counter;
            }
        }
    };

    WithEngineRunning(std::move(logger));

    EXPECT_CALL(*channel_, MsgRegisterEvent).Times(2).WillRepeatedly(Return(kFakeOsError));
    EXPECT_CALL(*channel_, MsgSend).Times(1).WillOnce(Return(kFakeOsError));
    // events that failed to register are not unregistered
    EXPECT_CALL(*channel_, MsgUnregisterEvent).Times(0);

    // use the engine-provided way to run the code on the requirered thread
    ISharedResourceEngine::CommandQueueEntry command;
    std::promise<void> done;
    engine_->EnqueueCommand(
        command,
        ISharedResourceEngine::TimePoint{},
        [this, &done](auto) noexcept {
            ISharedResourceEngine::PosixEndpointEntry posix_endpoint{};
            posix_endpoint.fd = kTestCoid;
            posix_endpoint.disconnect = [&done]() {
                done.set_value();
            };
            engine_->RegisterPosixEndpoint(posix_endpoint);
            engine_->UnregisterPosixEndpoint(posix_endpoint);
        },
        this);
    done.get_future().wait();

    EXPECT_EQ(register_error_counter, 2);
    EXPECT_EQ(send_error_counter, 1);
}

TEST_F(QnxDispatchEngineTestFixture, PosixEndpointUnregisterEventFailures)
{
    std::int32_t unregister_error_counter{0};
    LoggingCallback logger = [&unregister_error_counter](LogSeverity severity, LogItems items) -> void {
        if ((severity == LogSeverity::kError) && (items.size() > 2U) &&
            std::holds_alternative<std::string_view>(items[2]))
        {
            const auto& desc = std::get<std::string_view>(items[2]);
            if (desc.find("MsgUnregisterEvent") != desc.npos)
            {
                ++unregister_error_counter;
            }
        }
    };

    WithEngineRunning(std::move(logger));

    EXPECT_CALL(*channel_, MsgRegisterEvent).Times(2);
    EXPECT_CALL(*channel_, MsgSend).Times(1);
    EXPECT_CALL(*channel_, MsgUnregisterEvent).Times(2).WillRepeatedly(Return(kFakeOsError));

    // use the engine-provided way to run the code on the requirered thread
    ISharedResourceEngine::CommandQueueEntry command;
    std::promise<void> done;
    engine_->EnqueueCommand(
        command,
        ISharedResourceEngine::TimePoint{},
        [this, &done](auto) noexcept {
            ISharedResourceEngine::PosixEndpointEntry posix_endpoint{};
            posix_endpoint.fd = kTestCoid;
            posix_endpoint.disconnect = [&done]() {
                done.set_value();
            };
            engine_->RegisterPosixEndpoint(posix_endpoint);
            engine_->UnregisterPosixEndpoint(posix_endpoint);
        },
        this);
    done.get_future().wait();

    EXPECT_EQ(unregister_error_counter, 2);
}

TEST_F(QnxDispatchEngineTestFixture, PosixEndpointCoidDeathPulse)
{
    ::testing::Test::RecordProperty("lobster-tracing", "MessagePassing.OsIpcFaultHandling");
    ::testing::Test::RecordProperty("given", "QNX dispatch engine running with a registered POSIX endpoint");
    ResourceManagerMockHelper& client_helper = helpers_[kClientIndex];

    std::int32_t obsolete_counter{0};
    std::int32_t crash_counter{0};
    LoggingCallback logger = [&obsolete_counter, &crash_counter](LogSeverity severity, LogItems items) -> void {
        if ((severity == LogSeverity::kDebug) && (!items.empty()) && std::holds_alternative<std::string_view>(items[0]))
        {
            const auto& desc = std::get<std::string_view>(items[0]);
            if (desc.find("obsolete") != desc.npos)
            {
                ++obsolete_counter;
            }
            if (desc.find("crash") != desc.npos)
            {
                ++crash_counter;
            }
        }
    };

    WithEngineRunning(std::move(logger));

    EXPECT_CALL(*channel_, MsgRegisterEvent).Times(2);
    EXPECT_CALL(*channel_, MsgSend).Times(1);
    EXPECT_CALL(*channel_, MsgUnregisterEvent).Times(2);

    EXPECT_CALL(*channel_, ConnectServerInfo)
        .WillOnce(Return(kTestCoid))
        .WillOnce(Return(kTestCoid))
        .WillOnce(Return(kTestCoid + 1));

    std::promise<void> done;
    ISharedResourceEngine::PosixEndpointEntry posix_endpoint{};
    posix_endpoint.fd = kTestCoid;
    posix_endpoint.input = [&engine = *engine_, &posix_endpoint]() {
        std::cerr << "posix_endpoint.input" << std::endl;
        engine.UnregisterPosixEndpoint(posix_endpoint);
    };
    posix_endpoint.disconnect = [&done]() {
        done.set_value();
    };

    // use the engine-provided way to run the code on the requirered thread
    ISharedResourceEngine::CommandQueueEntry command;
    engine_->EnqueueCommand(
        command,
        ISharedResourceEngine::TimePoint{},
        [&engine = *engine_, &posix_endpoint](auto) noexcept {
            engine.RegisterPosixEndpoint(posix_endpoint);
        },
        this);

    // death pulses for unregistered endpoints are ignored
    ::testing::Test::RecordProperty("when", "a death pulse arrives indicating the connected peer's coid is dead");
    client_helper.HelperInsertPulse(_PULSE_CODE_COIDDEATH, kTestCoid + 1);
    client_helper.promises_.pulse.get_future().wait();
    EXPECT_EQ(obsolete_counter, 0);
    EXPECT_EQ(crash_counter, 0);
    client_helper.promises_.pulse = std::promise<void>();  // reset

    // death pulses for the connections existing for QNX kernel
    // (ConnectServerInfo returns the same coid) are considered obsolete
    // (connections are newer than pulses)
    client_helper.HelperInsertPulse(_PULSE_CODE_COIDDEATH, kTestCoid);
    client_helper.promises_.pulse.get_future().wait();
    EXPECT_EQ(obsolete_counter, 1);
    EXPECT_EQ(crash_counter, 0);
    client_helper.promises_.pulse = std::promise<void>();  // reset

    // death pulses for the connections not existing for QNX kernel
    // (ConnectServerInfo returns the "next" coid) are considered the result of server crash
    // and lead to input callback that would cause connection closure
    client_helper.HelperInsertPulse(_PULSE_CODE_COIDDEATH, kTestCoid);
    client_helper.promises_.pulse.get_future().wait();
    EXPECT_EQ(obsolete_counter, 1);
    EXPECT_EQ(crash_counter, 1);

    ::testing::Test::RecordProperty("then", "engine invokes the disconnect callback and logs the crash event");
    done.get_future().wait();
}

TEST_F(QnxDispatchEngineTestFixture, SendProtocolMessageFailure)
{
    WithEngineRunning();

    EXPECT_CALL(*sysuio_, writev).Times(1).WillOnce(Return(kFakeOsError));

    constexpr std::int32_t kFakeFd{-1};
    constexpr std::uint8_t kFakeCode{0U};
    const score::cpp::span<const std::uint8_t> kFakeMessage{};
    EXPECT_FALSE(engine_->SendProtocolMessage(kFakeFd, kFakeCode, kFakeMessage));
}

TEST_F(QnxDispatchEngineTestFixture, ReceiveProtocolMessageFailure)
{
    ::testing::Test::RecordProperty("lobster-tracing", "MessagePassing.OsIpcFaultHandling");
    ::testing::Test::RecordProperty("given", "QNX dispatch engine running with ``MockOs``");
    WithEngineRunning();

    EXPECT_CALL(*unistd_, read).Times(2).WillOnce(Return(kFakeOsError)).WillOnce(Return(0));

    constexpr std::int32_t kFakeFd{-1};
    std::uint8_t code{};

    ::testing::Test::RecordProperty("when", "``read`` returns an OS error or zero bytes");
    const auto os_error_result = engine_->ReceiveProtocolMessage(kFakeFd, code);
    ::testing::Test::RecordProperty("then", "``ReceiveProtocolMessage`` returns ``EINVAL`` or ``EPIPE`` respectively");
    EXPECT_FALSE(os_error_result);
    EXPECT_EQ(os_error_result.error().GetOsDependentErrorCode(), EINVAL);

    const auto zero_read_result = engine_->ReceiveProtocolMessage(kFakeFd, code);
    EXPECT_FALSE(zero_read_result);
    EXPECT_EQ(zero_read_result.error().GetOsDependentErrorCode(), EPIPE);
}

TEST_F(QnxDispatchEngineTestFixture, CleanupNonOwner)
{
    WithEngineRunning();

    // purposedly does nothing
    engine_->CleanUpOwner(nullptr);

    // purposedly cleans nothing on a callback thread
    engine_->CleanUpOwner(this);
}

void stderr_handler(const score::cpp::handler_parameters& param)
{
    std::cerr << "In " << param.file << ":" << param.line << " " << param.function << " condition " << param.condition
              << " >> " << param.message << std::endl;
}

// the message of a select request with a ping event, as the server handlers below receive it
struct SelectMessage
{
    _io_msg hdr;
    sigevent select_event;
    sigevent ping_event;
};

TEST_F(QnxDispatchEngineTestFixture, ClientStopOnServerThreadDuringCoidDeathPulseKeepsEndpointForClientThread)
{
    ::testing::Test::RecordProperty("lobster-tracing", "MessagePassing.OsIpcFaultHandling");
    ::testing::Test::RecordProperty(
        "given",
        "a ready client connection and a death pulse for its server, handled by the client thread and held just before "
        "the endpoint's input callback");
    ::testing::Test::RecordProperty("when", "a server handler of the same engine stops the client connection");
    ::testing::Test::RecordProperty(
        "then",
        "the endpoint stays registered until the client thread has used it, and the connection reaches kStopped");

    // The client thread logs "crash pulse" after it has found the endpoint and before it calls its input callback.
    // There it waits until the server thread has returned from Stop().
    std::promise<void> in_window{};
    std::promise<void> stop_returned{};
    auto stop_returned_future = stop_returned.get_future();
    std::atomic<bool> client_thread_in_window{false};
    LoggingCallback logger = [&in_window, &stop_returned_future, &client_thread_in_window](LogSeverity severity,
                                                                                           LogItems items) -> void {
        if ((severity == LogSeverity::kDebug) && (!items.empty()) &&
            std::holds_alternative<std::string_view>(items[0]) &&
            (std::get<std::string_view>(items[0]).find("crash pulse") != std::string_view::npos))
        {
            client_thread_in_window = true;
            in_window.set_value();
            stop_returned_future.wait();
            client_thread_in_window = false;
        }
    };
    WithEngineRunningAndServerAttachedAndConnectionAccepted(std::move(logger));

    // Given a ready client connection, whose endpoint the client thread has registered
    EXPECT_CALL(*fcntl_, open(_, _)).WillOnce(Return(kTestCoid));
    EXPECT_CALL(*channel_, MsgRegisterEvent).Times(2);
    EXPECT_CALL(*channel_, MsgSend).Times(1);
    EXPECT_CALL(*channel_, MsgUnregisterEvent).Times(2).WillRepeatedly([&client_thread_in_window](auto) {
        EXPECT_FALSE(client_thread_in_window) << "endpoint unregistered while the client thread is about to use it";
        return score::cpp::expected_blank<score::os::Error>{};
    });
    EXPECT_CALL(*unistd_, read).Times(AtMost(1)).WillRepeatedly(Return(0));
    EXPECT_CALL(*unistd_, close(kTestCoid)).Times(1);

    std::promise<void> ready{};
    std::promise<void> stopped{};
    detail::ClientConnection connection{engine_,
                                        ServiceProtocolConfig{"fake_client_path", 8U, 8U, 8U},
                                        IClientFactory::ClientConfig{0U, 0U, false, false, false}};
    connection.Start(
        [&ready, &stopped](IClientConnection::State state) noexcept {
            if (state == IClientConnection::State::kReady)
            {
                ready.set_value();
            }
            if (state == IClientConnection::State::kStopped)
            {
                stopped.set_value();
            }
        },
        IClientConnection::NotifyCallback{});
    ready.get_future().wait();

    // and a death pulse for its server, held by the client thread just before the endpoint's input callback
    EXPECT_CALL(*channel_, ConnectServerInfo).WillOnce(Return(kTestCoid + 1));
    helpers_[kClientIndex].HelperInsertPulse(_PULSE_CODE_COIDDEATH, kTestCoid);
    ASSERT_EQ(in_window.get_future().wait_for(std::chrono::seconds{5}), std::future_status::ready)
        << "the client thread did not reach the death pulse handler";

    // When a server handler of the same engine stops the client connection
    EXPECT_CALL(*dispatch_, resmgr_msgget).WillOnce(Return(sizeof(SelectMessage)));
    EXPECT_CALL(connection_, HasSomethingToRead).WillOnce([&connection, &stop_returned]() {
        connection.Stop();
        stop_returned.set_value();
        return false;
    });
    server_helper_.HelperInsertIoMsg(kIomgrStickySelect);
    EXPECT_EQ(server_helper_.promises_.msg.get_future().get(), EOK);

    // Then the client thread has used the endpoint, and the connection is stopped
    stopped.get_future().wait();
    EXPECT_EQ(connection.GetState(), IClientConnection::State::kStopped);
}

TEST_F(QnxDispatchEngineDeathTest, CleanUpOwnerOnServerThreadIsRefused)
{
    ::testing::Test::RecordProperty("given", "a running engine with an accepted server connection");
    ::testing::Test::RecordProperty("when", "a server handler of the same engine cleans up an owner");
    ::testing::Test::RecordProperty("then",
                                    "the engine refuses: the server thread must not wait for the client thread");
    EXPECT_DEATH(
        {
            // installed in the death test's child only, so that it does not change other tests in this binary
            score::cpp::set_assertion_handler(stderr_handler);
            WithEngineRunningAndServerAttachedAndConnectionAccepted();
            std::int32_t owner{0};
            EXPECT_CALL(*dispatch_, resmgr_msgget).WillOnce(Return(sizeof(SelectMessage)));
            EXPECT_CALL(connection_, HasSomethingToRead).WillOnce([&engine = *engine_, &owner]() {
                engine.CleanUpOwner(&owner);
                return false;
            });
            server_helper_.HelperInsertIoMsg(kIomgrStickySelect);
            score::cpp::ignore = server_helper_.promises_.msg.get_future().get();
        },
        "server_runner_\\.IsMyThread");
}

TEST_F(QnxDispatchEngineTestFixture, ClientStartOnServerThreadRegistersEndpointOnClientThread)
{
    // The QNX client factory does not offer a synchronous connect in callbacks (SupportsSyncConnectInCallback() is
    // false); this test only proves that the endpoint registration is routed to the client thread.
    ::testing::Test::RecordProperty("given", "a client connection configured for a synchronous first connect");
    ::testing::Test::RecordProperty("when", "a server handler of the same engine starts it");
    ::testing::Test::RecordProperty("then", "the client thread registers its POSIX endpoint, not the server thread");
    WithEngineRunningAndServerAttachedAndConnectionAccepted();

    // the client thread's id
    struct Probe
    {
        std::thread::id thread;
        std::promise<void> done;
    } probe{};
    ISharedResourceEngine::CommandQueueEntry command;
    engine_->EnqueueCommand(
        command,
        ISharedResourceEngine::TimePoint{},
        [&probe](auto) noexcept {
            probe.thread = std::this_thread::get_id();
            probe.done.set_value();
        },
        this);
    probe.done.get_future().wait();

    struct Registrations
    {
        std::vector<std::thread::id> threads;
        std::promise<void> done;
    } registrations{};
    EXPECT_CALL(*fcntl_, open(_, _)).WillOnce(Return(kTestCoid));
    EXPECT_CALL(*channel_, MsgRegisterEvent).Times(2).WillRepeatedly([&registrations](auto&&...) {
        registrations.threads.push_back(std::this_thread::get_id());
        if (registrations.threads.size() == 2U)
        {
            registrations.done.set_value();
        }
        return score::cpp::expected_blank<score::os::Error>{};
    });
    EXPECT_CALL(*channel_, MsgSend).Times(1);
    EXPECT_CALL(*channel_, MsgUnregisterEvent).Times(2);
    EXPECT_CALL(*unistd_, close(kTestCoid)).Times(1);

    // Given a client connection configured for a synchronous first connect
    std::promise<void> stopped{};
    detail::ClientConnection connection{engine_,
                                        ServiceProtocolConfig{"fake_client_path", 8U, 8U, 8U},
                                        IClientFactory::ClientConfig{0U, 0U, false, false, true}};

    // When a server handler of the same engine starts it
    EXPECT_CALL(*dispatch_, resmgr_msgget).WillOnce(Return(sizeof(SelectMessage)));
    EXPECT_CALL(connection_, HasSomethingToRead).WillOnce([&connection, &stopped]() {
        connection.Start(
            [&stopped](IClientConnection::State state) noexcept {
                if (state == IClientConnection::State::kStopped)
                {
                    stopped.set_value();
                }
            },
            IClientConnection::NotifyCallback{});
        return false;
    });
    server_helper_.HelperInsertIoMsg(kIomgrStickySelect);
    EXPECT_EQ(server_helper_.promises_.msg.get_future().get(), EOK);

    // Then the client thread registers the endpoint
    registrations.done.get_future().wait();
    EXPECT_EQ(registrations.threads[0], probe.thread);
    EXPECT_EQ(registrations.threads[1], probe.thread);

    connection.Stop();
    stopped.get_future().wait();
}

TEST_F(QnxDispatchEngineTestFixture, ClientSendWaitReplyOnServerThreadIsRefused)
{
    ::testing::Test::RecordProperty("given", "a ready client connection on an engine with a server");
    ::testing::Test::RecordProperty("when", "a server handler of the same engine calls ``SendWaitReply``");
    ::testing::Test::RecordProperty("then", "the call returns ``EAGAIN`` without sending, so no engine thread waits");
    WithEngineRunningAndServerAttachedAndConnectionAccepted();

    EXPECT_CALL(*fcntl_, open(_, _)).WillOnce(Return(kTestCoid));
    EXPECT_CALL(*channel_, MsgRegisterEvent).Times(2);
    EXPECT_CALL(*channel_, MsgSend).Times(1);
    EXPECT_CALL(*channel_, MsgUnregisterEvent).Times(2);
    EXPECT_CALL(*unistd_, close(kTestCoid)).Times(1);
    // a send would fail at once, so that a wrong answer cannot wait for a reply
    EXPECT_CALL(*sysuio_, writev).Times(0);
    ON_CALL(*sysuio_, writev).WillByDefault(Return(kFakeOsError));

    // Given a ready client connection
    std::promise<void> ready{};
    std::promise<void> stopped{};
    detail::ClientConnection connection{engine_,
                                        ServiceProtocolConfig{"fake_client_path", 8U, 8U, 8U},
                                        IClientFactory::ClientConfig{0U, 0U, false, false, false}};
    connection.Start(
        [&ready, &stopped](IClientConnection::State state) noexcept {
            if (state == IClientConnection::State::kReady)
            {
                ready.set_value();
            }
            if (state == IClientConnection::State::kStopped)
            {
                stopped.set_value();
            }
        },
        IClientConnection::NotifyCallback{});
    ready.get_future().wait();

    // When a server handler of the same engine calls SendWaitReply
    std::int32_t error_code{0};
    EXPECT_CALL(*dispatch_, resmgr_msgget).WillOnce(Return(sizeof(SelectMessage)));
    EXPECT_CALL(connection_, HasSomethingToRead).WillOnce([&connection, &error_code]() {
        std::array<std::uint8_t, 1U> message{};
        std::array<std::uint8_t, 8U> reply{};
        const auto result = connection.SendWaitReply(message, reply);
        error_code = result.has_value() ? 0 : result.error().GetOsDependentErrorCode();
        return false;
    });
    server_helper_.HelperInsertIoMsg(kIomgrStickySelect);
    EXPECT_EQ(server_helper_.promises_.msg.get_future().get(), EOK);

    // Then the call is refused with EAGAIN
    EXPECT_EQ(error_code, EAGAIN);

    connection.Stop();
    stopped.get_future().wait();
}

// Destroying a connection that has not stopped is a contract violation: only a connection in kStopped "can be safely
// destructed" (IClientConnection::State). These tests check how the destructor diagnoses it on the server thread.
class ClientDestroyedOnServerThreadFixture : public QnxDispatchEngineTestFixture
{
  protected:
    // starts a client connection, waits until it is ready, then destroys it in a server handler of the same engine
    void DestroyReadyClientOnServerThread(bool& on_server_thread, bool& destroyed)
    {
        EXPECT_CALL(*fcntl_, open(_, _)).WillOnce(Return(kTestCoid));
        EXPECT_CALL(*channel_, MsgRegisterEvent).Times(2);
        EXPECT_CALL(*channel_, MsgSend).Times(1);
        EXPECT_CALL(*channel_, MsgUnregisterEvent).Times(2);
        EXPECT_CALL(*unistd_, close(kTestCoid)).Times(1);
        std::promise<void> ready{};
        std::optional<detail::ClientConnection> connection{std::in_place,
                                                           engine_,
                                                           ServiceProtocolConfig{"fake_client_path", 8U, 8U, 8U},
                                                           IClientFactory::ClientConfig{0U, 0U, false, false, false}};
        connection->Start(
            [&ready](IClientConnection::State state) noexcept {
                if (state == IClientConnection::State::kReady)
                {
                    ready.set_value();
                }
            },
            IClientConnection::NotifyCallback{});
        ready.get_future().wait();

        EXPECT_CALL(*dispatch_, resmgr_msgget).WillOnce(Return(sizeof(SelectMessage)));
        EXPECT_CALL(connection_, HasSomethingToRead).WillOnce([this, &connection, &on_server_thread, &destroyed]() {
            on_server_thread = engine_->IsOnCallbackThread() && !engine_->IsOnClientThread();
            connection.reset();
            destroyed = true;
            return false;
        });
        server_helper_.HelperInsertIoMsg(kIomgrStickySelect);
        EXPECT_EQ(server_helper_.promises_.msg.get_future().get(), EOK);
    }
};

#if defined(SCORE_LANGUAGE_FUTURECPP_ASSERT_LEVEL_DEBUG)
using ClientDestroyedOnServerThreadDeathTest = ClientDestroyedOnServerThreadFixture;

TEST_F(ClientDestroyedOnServerThreadDeathTest, DestructorAssertsInDebugBuilds)
{
    ::testing::Test::RecordProperty("given", "a ready client connection and a free client thread");
    ::testing::Test::RecordProperty("when", "a server handler of the same engine destroys it before it has stopped");
    ::testing::Test::RecordProperty("then", "the destructor's debug assertion stops the process");
    EXPECT_DEATH(
        {
            // installed in the death test's child only, so that it does not change other tests in this binary
            score::cpp::set_assertion_handler(stderr_handler);
            WithEngineRunningAndServerAttachedAndConnectionAccepted();
            // not read here: the assertion message "on_other_engine_thread" already shows the server-thread case
            bool on_server_thread{false};
            bool destroyed{false};
            DestroyReadyClientOnServerThread(on_server_thread, destroyed);
        },
        "on_other_engine_thread");
}
#else
TEST_F(ClientDestroyedOnServerThreadFixture, DestructorLogsAnErrorWithoutDebugAssertions)
{
    ::testing::Test::RecordProperty("given", "a ready client connection and a free client thread");
    ::testing::Test::RecordProperty("when", "a server handler of the same engine destroys it before it has stopped");
    ::testing::Test::RecordProperty("then", "the destructor completes on the server thread and logs an error");
    std::atomic<bool> error_logged{false};
    WithEngineRunningAndServerAttachedAndConnectionAccepted([&error_logged](LogSeverity severity, LogItems items) {
        if ((severity == LogSeverity::kError) && (!items.empty()) &&
            std::holds_alternative<std::string_view>(items[0]) &&
            (std::get<std::string_view>(items[0]).find("~ClientConnection waits") != std::string_view::npos))
        {
            error_logged = true;
        }
    });
    bool on_server_thread{false};
    bool destroyed{false};
    DestroyReadyClientOnServerThread(on_server_thread, destroyed);
    EXPECT_TRUE(on_server_thread);
    EXPECT_TRUE(destroyed);
    EXPECT_TRUE(error_logged);
}
#endif

}  // namespace
}  // namespace score::message_passing
