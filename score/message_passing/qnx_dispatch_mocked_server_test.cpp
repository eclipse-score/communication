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

#include "score/message_passing/client_server_communication.h"
#include "score/message_passing/qnx_dispatch/qnx_dispatch_server.h"

#include "score/message_passing/resource_manager_fixture_base.h"

#include <score/utility.hpp>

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

/// A server started through the interface with its connect callback only: the other callbacks are the defaults of
/// IServer::StartListening (empty), and the accepted connection has plain UserData, so the server's own callbacks
/// would serve it.
class QnxDispatchServerDefaultCallbacksFixture : public QnxDispatchMockedServerFixture
{
  protected:
    // the engine is running (WithEngineRunning) before the server is constructed
    void ListenWithConnectCallbackOnlyAndAcceptConnection(detail::QnxDispatchServer& server)
    {
        ExpectServerAttached();
        IServer& server_interface = server;
        ASSERT_TRUE(server_interface
                        .StartListening([](IServerConnection&) -> score::cpp::expected<UserData, score::os::Error> {
                            return UserData{std::uintptr_t{0U}};
                        })
                        .has_value());

        EXPECT_CALL(*channel_, ConnectClientInfo).Times(1);
        ExpectConnectionOpen();
        ExpectConnectionAccepted();
        helper().HelperInsertIoOpen(score::cpp::blank{});
        ASSERT_EQ(helper().promises_.open.get_future().get(), EOK);
    }

    void WriteMessage(const detail::ClientToServer code)
    {
        EXPECT_CALL(*iofunc_, iofunc_write_verify)
            .Times(1)
            .WillOnce(Invoke(&helper(), &ResourceManagerMockHelper::iofunc_write_verify));
        helper().HelperInsertIoWrite(score::cpp::blank{}, _IO_XTYPE_NONE, 4UL, 4UL, score::cpp::to_underlying(code));
        EXPECT_EQ(helper().promises_.write.get_future().get(), EOK);
    }

    void CloseConnectionAndStopListening(detail::QnxDispatchServer& server)
    {
        EXPECT_CALL(*channel_, MsgDeliverEvent).Times(1);
        EXPECT_CALL(*iofunc_, iofunc_attr_lock)
            .Times(1)
            .WillOnce(Invoke(&helper(), &ResourceManagerMockHelper::iofunc_attr_lock));
        EXPECT_CALL(*iofunc_, iofunc_ocb_detach).Times(1);
        EXPECT_CALL(*iofunc_, iofunc_attr_unlock)
            .Times(1)
            .WillOnce(Invoke(&helper(), &ResourceManagerMockHelper::iofunc_attr_unlock));
        helper().HelperInsertIoClose();
        EXPECT_EQ(helper().promises_.close.get_future().get(), EOK);

        ExpectServerDetached();
        server.StopListening();
    }

    ResourceManagerMockHelper& helper()
    {
        return helpers_[kServerIndex];
    }

    ServiceProtocolConfig protocol_config_{"fake_path", 0U, 0U, 0U};
    IServerFactory::ServerConfig server_config_{};
};

TEST_F(QnxDispatchServerDefaultCallbacksFixture, CloseWithoutDisconnectCallback)
{
    ::testing::Test::RecordProperty("given",
                                    "QNX dispatch server listening with ``MockOs`` and only a ``ConnectCallback`` "
                                    "(the other callbacks are the defaults of ``StartListening``), one accepted "
                                    "connection with plain ``UserData``");
    ::testing::Test::RecordProperty("when", "the client closes the connection");
    ::testing::Test::RecordProperty("then", "the server releases the connection without calling the empty callback");
    WithEngineRunning();
    detail::QnxDispatchServer server{engine_, protocol_config_, server_config_};
    ASSERT_NO_FATAL_FAILURE(ListenWithConnectCallbackOnlyAndAcceptConnection(server));

    CloseConnectionAndStopListening(server);
}

TEST_F(QnxDispatchServerDefaultCallbacksFixture, SendWithoutSentCallback)
{
    ::testing::Test::RecordProperty("given",
                                    "QNX dispatch server listening with ``MockOs`` and only a ``ConnectCallback``, "
                                    "one accepted connection with plain ``UserData``");
    ::testing::Test::RecordProperty("when", "the client sends a one-way message");
    ::testing::Test::RecordProperty("then",
                                    "the server does not call the empty callback, and the write is acknowledged (the "
                                    "engine discards the refusal)");
    WithEngineRunning();
    detail::QnxDispatchServer server{engine_, protocol_config_, server_config_};
    ASSERT_NO_FATAL_FAILURE(ListenWithConnectCallbackOnlyAndAcceptConnection(server));

    WriteMessage(detail::ClientToServer::SEND);

    CloseConnectionAndStopListening(server);
}

TEST_F(QnxDispatchServerDefaultCallbacksFixture, RequestWithoutSentWithReplyCallback)
{
    ::testing::Test::RecordProperty("given",
                                    "QNX dispatch server listening with ``MockOs`` and only a ``ConnectCallback``, "
                                    "one accepted connection with plain ``UserData``");
    ::testing::Test::RecordProperty("when", "the client sends a request");
    ::testing::Test::RecordProperty("then",
                                    "the server does not call the empty callback, and the write is acknowledged (the "
                                    "engine discards the refusal)");
    WithEngineRunning();
    detail::QnxDispatchServer server{engine_, protocol_config_, server_config_};
    ASSERT_NO_FATAL_FAILURE(ListenWithConnectCallbackOnlyAndAcceptConnection(server));

    WriteMessage(detail::ClientToServer::REQUEST);

    CloseConnectionAndStopListening(server);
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

}  // namespace
}  // namespace score::message_passing
