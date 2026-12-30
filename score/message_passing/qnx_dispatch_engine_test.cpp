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

#include "score/message_passing/qnx_dispatch/qnx_dispatch_client_factory.h"
#include "score/message_passing/resource_manager_fixture_base.h"

#include <array>
#include <limits>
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
        EXPECT_CALL(connection_, ProcessDisconnect).Times(1);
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

TEST_F(QnxDispatchEngineDeathTest, ServerStop_DetachFailure)
{
    EXPECT_DEATH(
        {
            WithEngineRunningAndServerAttached(GetCerrLogger());
            EXPECT_CALL(*dispatch_, resmgr_detach).WillOnce(Return(kFakeOsError));
            server_->Stop();
        },
        "QnxDispatchEngine: resmgr_detach failed");
}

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

TEST_F(QnxDispatchEngineTestFixture, EngineCreation_ServerDisabled)
{
    EXPECT_CALL(*iofunc_, iofunc_func_init).Times(1);
    testing::Sequence s;
    ExpectClientRunnerStarted(s);

    EngineConfig config{score::cpp::pmr::get_default_resource()};
    config.server_thread_count = 0U;
    QnxDispatchEngine engine(std::move(config), MoveMockOsResources());

    std::shared_ptr<QnxDispatchEngine> non_owning_engine(&engine, [](QnxDispatchEngine*) {});
    StrictMock<ResourceManagerServerMock> server{non_owning_engine};
    QnxDispatchEngine::QnxResourcePath path{"fake_path"};
    // StartServer must fail without touching resmgr_attach, since the server thread was never started
    EXPECT_FALSE(server.Start(path));

    EXPECT_CALL(*timer_, TimerDestroy).Times(1);
    ExpectClientRunnerStopped();
}

TEST_F(QnxDispatchEngineTestFixture, EngineCreation_ClientDisabled)
{
    EXPECT_CALL(*iofunc_, iofunc_func_init).Times(1);
    testing::Sequence s;
    ExpectServerRunnerStarted(s);

    EngineConfig config{score::cpp::pmr::get_default_resource()};
    config.client_enabled = false;
    QnxDispatchEngine engine(std::move(config), MoveMockOsResources());

    ExpectServerRunnerStopped();
}

TEST_F(QnxDispatchEngineDeathTest, ClientFactory_RejectsEngineWithoutClientWorker)
{
    EXPECT_DEATH(
        {
            EngineConfig config{};
            config.client_enabled = false;
            auto engine = score::cpp::pmr::make_shared<QnxDispatchEngine>(config.memory_resource, std::move(config));
            QnxDispatchClientFactory factory{std::move(engine)};
        },
        "QnxDispatchClientFactory: client functionality is disabled");
}

TEST_F(QnxDispatchEngineDeathTest, EngineCreation_InvalidConfig)
{
    EngineConfig config{score::cpp::pmr::get_default_resource()};
    config.client_enabled = false;
    config.server_thread_count = 0U;

    std::optional<QnxDispatchEngine> engine;
    EXPECT_DEATH(engine.emplace(std::move(config), MoveMockOsResources()), "invalid configuration");
}

TEST_F(QnxDispatchEngineDeathTest, PosixEndpoint_RegisterNotOnClientCallbackThread)
{
    ExpectEngineConstructed();
    QnxDispatchEngine engine(score::cpp::pmr::get_default_resource(), MoveMockOsResources());

    ISharedResourceEngine::PosixEndpointEntry posix_endpoint;
    EXPECT_DEATH(engine.RegisterPosixEndpoint(posix_endpoint), "");

    // For non-death fork:
    ExpectEngineDestructed();
}

TEST_F(QnxDispatchEngineDeathTest, PosixEndpoint_UnregisterNotOnClientCallbackThread)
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
    ExpectConnectionAccepted();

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

    EXPECT_CALL(connection, ProcessDisconnect).Times(1);
    ExpectServerDetached();
    server_->Stop();
    server_.reset();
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

TEST_F(QnxDispatchEngineTestFixture, BlockingCallPermittedOnForeignThread)
{
    WithEngineRunning();

    EXPECT_FALSE(engine_->IsOnClientCallbackThread());
    EXPECT_TRUE(engine_->TryBeginBlockingCall());
    engine_->EndBlockingCall();
}

TEST_F(QnxDispatchEngineTestFixture, BlockingCallRefusedOnClientCallbackThread)
{
    WithEngineRunning();

    struct Observation
    {
        bool on_client_callback_thread{false};
        std::int32_t error_code{0};
        std::promise<void> done;
    } observation;
    ISharedResourceEngine::CommandQueueEntry command;
    engine_->EnqueueCommand(
        command,
        ISharedResourceEngine::TimePoint{},
        [this, &observation](auto) noexcept {
            observation.on_client_callback_thread = engine_->IsOnClientCallbackThread();
            const auto result = engine_->TryBeginBlockingCall();
            observation.error_code = result.has_value() ? 0 : result.error().GetOsDependentErrorCode();
            observation.done.set_value();
        },
        this);
    observation.done.get_future().wait();

    EXPECT_TRUE(observation.on_client_callback_thread);
    EXPECT_EQ(observation.error_code, EDEADLK);
}

TEST_F(QnxDispatchEngineTestFixture, BlockingCallRefusedOnTheOnlyServerThread)
{
    WithEngineRunningAndServerAttachedAndConnectionAccepted();

    EXPECT_CALL(*iofunc_, iofunc_write_verify)
        .Times(AnyNumber())
        .WillRepeatedly(Invoke(&server_helper_, &ResourceManagerMockHelper::iofunc_write_verify));

    bool on_client_callback_thread{true};
    std::int32_t error_code{0};
    EXPECT_CALL(connection_, ProcessInput)
        .Times(1)
        .WillOnce([&](const std::uint8_t, const score::cpp::span<const std::uint8_t>) noexcept {
            on_client_callback_thread = engine_->IsOnClientCallbackThread();
            const auto result = engine_->TryBeginBlockingCall();
            error_code = result.has_value() ? 0 : result.error().GetOsDependentErrorCode();
            return true;
        });

    server_helper_.HelperInsertIoWrite(score::cpp::blank{}, _IO_XTYPE_NONE, 4UL, 4UL);
    EXPECT_EQ(server_helper_.promises_.write.get_future().get(), EOK);

    EXPECT_FALSE(on_client_callback_thread);
    EXPECT_EQ(error_code, EDEADLK);
}

}  // namespace
}  // namespace score::message_passing
