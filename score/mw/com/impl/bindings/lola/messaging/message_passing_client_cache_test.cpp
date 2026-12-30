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

#include "score/mw/com/impl/bindings/lola/messaging/message_passing_client_cache.h"
#include "score/message_passing/mock/client_connection_mock.h"
#include "score/message_passing/mock/client_factory_mock.h"

#include <score/utility.hpp>

#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <chrono>
#include <future>
#include <memory>

namespace score::mw::com::impl::lola
{
namespace
{
using namespace message_passing;

class MessagePassingClientCacheTest : public ::testing::TestWithParam<ClientQualityType>
{
  public:
    static constexpr pid_t pid_{21};
    static constexpr pid_t pid2_{42};

    score::cpp::pmr::unique_ptr<::testing::NiceMock<ClientConnectionMock>> client_connection_mock_{
        score::cpp::pmr::make_unique<::testing::NiceMock<ClientConnectionMock>>(
            score::cpp::pmr::new_delete_resource())};
    ClientFactoryMock client_factory_mock_{};
    MessagePassingClientCache client_cache_{GetParam(), client_factory_mock_};
};

INSTANTIATE_TEST_SUITE_P(ClientQualityType,
                         MessagePassingClientCacheTest,
                         ::testing::Values(ClientQualityType::kASIL_QM,
                                           ClientQualityType::kASIL_B,
                                           ClientQualityType::kASIL_QMfromB));

TEST_P(MessagePassingClientCacheTest, GetMessagePassingClientCreatesNewClientConnection)
{
    // Given an empty MessagePassingClientCache
    // and factory that returns new ClientConnectionMock
    // Expect that factory will be invoked to create of a new client connection
    EXPECT_CALL(client_factory_mock_, Create(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(client_connection_mock_))));

    // When GetMessagePassingClient is called
    client_cache_.GetMessagePassingClient(pid_);
}

TEST_P(MessagePassingClientCacheTest, GetMessagePassingClientCreatesNewClientConnectionIsNonReadyState)
{
    // Given an empty MessagePassingClientCache
    // and client connection mock in non-ready state
    EXPECT_CALL(*client_connection_mock_, GetState())
        .WillRepeatedly(::testing::Return(IClientConnection::State::kStarting));

    // and factory that returns the client connection mock
    // Expect that factory will be invoked to create of a new client connection
    EXPECT_CALL(client_factory_mock_, Create(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(client_connection_mock_))));

    // When GetMessagePassingClient is called
    auto client_connection = client_cache_.GetMessagePassingClient(pid_);
}

TEST_P(MessagePassingClientCacheTest, GetMessagePassingClientCreatesNewClientConnectionIsStoppedState)
{
    // Given an empty MessagePassingClientCache
    // expect that GetState is called at the client connection, which will return kStopped
    EXPECT_CALL(*client_connection_mock_, GetState()).WillOnce(::testing::Return(IClientConnection::State::kStopped));
    // and expect that GetStopReason is called at the client connection, which will return kIoError
    EXPECT_CALL(*client_connection_mock_, GetStopReason())
        .WillOnce(::testing::Return(IClientConnection::StopReason::kIoError));

    // Expect that factory will be invoked to create a new client connection
    // and factory returns the client connection mock expecting the above
    // (the order is changed because ByMoveWrapper invalidates the original unique_ptr)
    EXPECT_CALL(client_factory_mock_, Create(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(client_connection_mock_))));

    // When GetMessagePassingClient is called
    auto client_connection = client_cache_.GetMessagePassingClient(pid_);

    // then the returned shared_ptr is valid
    EXPECT_TRUE(client_connection);
}

TEST_P(MessagePassingClientCacheTest,
       GetMessagePassingClientCreatesDistinctClientConnectionsProvidedDifferentTargetNodeIds)
{
    // Given an empty MessagePassingClientCache
    // and factory that returns new ClientConnectionMock each time
    // Expect that factory will be invoked to create of a new client connection
    EXPECT_CALL(client_factory_mock_, Create(::testing::_, ::testing::_))
        .WillOnce(
            ::testing::Return(::testing::ByMove(score::cpp::pmr::make_unique<::testing::NiceMock<ClientConnectionMock>>(
                score::cpp::pmr::new_delete_resource()))))
        .WillOnce(
            ::testing::Return(::testing::ByMove(score::cpp::pmr::make_unique<::testing::NiceMock<ClientConnectionMock>>(
                score::cpp::pmr::new_delete_resource()))));

    // When GetMessagePassingClient is called with different target node ids
    auto client1 = client_cache_.GetMessagePassingClient(pid_);
    auto client2 = client_cache_.GetMessagePassingClient(pid2_);

    // Expect different client connections returned
    EXPECT_NE(client1, client2);
}

TEST_P(MessagePassingClientCacheTest, GetMessagePassingClientReturnsSameClientConectionForSameTargetNodeId)
{
    // Given an empty MessagePassingClientCache
    // and factory that returns new ClientConnectionMock in kReady state
    EXPECT_CALL(*client_connection_mock_, GetState())
        .WillRepeatedly(::testing::Return(IClientConnection::State::kReady));
    // Expect that factory will be invoked once to create of a new client connection
    EXPECT_CALL(client_factory_mock_, Create(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(client_connection_mock_))));

    // When GetMessagePassingClient is called twice with the same target node id
    auto client = client_cache_.GetMessagePassingClient(pid_);
    auto client_2 = client_cache_.GetMessagePassingClient(pid_);

    // Expect both results to point at the same object
    EXPECT_EQ(client, client_2);
}

TEST_P(MessagePassingClientCacheTest, RemoveMessagePassingClientRemovesClientInStoppedState)
{
    // Given an empty MessagePassingClientCache
    // and client connection mock that returns stopped state after creation
    EXPECT_CALL(*client_connection_mock_, GetState())
        // to avoid multiple calls to GetState() after creation
        .WillOnce(::testing::Return(IClientConnection::State::kReady))
        .WillOnce(::testing::Return(IClientConnection::State::kStopped));

    // and factory that returns the ClientConnectionMock
    EXPECT_CALL(client_factory_mock_, Create(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(client_connection_mock_))));

    // and a new client connection is created
    auto cl1 = client_cache_.GetMessagePassingClient(pid_);

    // When RemoveMessagePassingClient with called with the same target node id
    client_cache_.RemoveMessagePassingClient(pid_);

    // Expect factory's .Create() to be called
    EXPECT_CALL(client_factory_mock_, Create(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(
            score::cpp::pmr::make_unique<ClientConnectionMock>(score::cpp::pmr::new_delete_resource()))));

    // When GetMessagePassingClient is called with the same target node id
    client_cache_.GetMessagePassingClient(pid_);
}

TEST_P(MessagePassingClientCacheTest, RemoveMessagePassingClientRemovingNonExistentClientDoesntLeadToAbort)
{
    // Given an empty MessagePassingClientCache
    // When RemoveMessagePassingClient is called with previously unused target node id
    // Expect no termination
    client_cache_.RemoveMessagePassingClient(pid_);
}

TEST_P(MessagePassingClientCacheTest, RemoveMessagePassingClientDoesNotStopAlreadyStoppedClient)
{
    // Given a cached client connection, which is already in kStopped state when removing
    EXPECT_CALL(*client_connection_mock_, GetState())
        .WillOnce(::testing::Return(IClientConnection::State::kReady))  // during creation
        .WillRepeatedly(::testing::Return(IClientConnection::State::kStopped));
    EXPECT_CALL(client_factory_mock_, Create(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(client_connection_mock_))));
    auto client = client_cache_.GetMessagePassingClient(pid_);

    // Expect that Stop() is not called
    auto& mock = static_cast<ClientConnectionMock&>(*client);
    EXPECT_CALL(mock, Stop()).Times(0);

    // When RemoveMessagePassingClient is called
    client_cache_.RemoveMessagePassingClient(pid_);

    // Then the client is not cached anymore
    EXPECT_EQ(client_cache_.GetCachedMessagePassingClient(pid_), nullptr);
}

TEST_P(MessagePassingClientCacheTest, RemoveMessagePassingClientStopsClientAndRemovesItWhenStoppedImmediately)
{
    // Given a cached client connection, which is in kReady state and is stopped right after Stop() is called
    EXPECT_CALL(*client_connection_mock_, GetState())
        .WillOnce(::testing::Return(IClientConnection::State::kReady))           // during creation
        .WillOnce(::testing::Return(IClientConnection::State::kReady))           // check before stopping
        .WillRepeatedly(::testing::Return(IClientConnection::State::kStopped));  // check after Stop()
    EXPECT_CALL(client_factory_mock_, Create(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(client_connection_mock_))));
    auto client = client_cache_.GetMessagePassingClient(pid_);

    // Expect that Stop() is called once
    auto& mock = static_cast<ClientConnectionMock&>(*client);
    EXPECT_CALL(mock, Stop()).Times(1);

    // When RemoveMessagePassingClient is called
    client_cache_.RemoveMessagePassingClient(pid_);

    // Then the client is not cached anymore
    EXPECT_EQ(client_cache_.GetCachedMessagePassingClient(pid_), nullptr);
}

TEST_P(MessagePassingClientCacheTest, RemoveMessagePassingClientKeepsClientInStoppingState)
{
    // Given a cached client connection, which stays in kStopping state after Stop() is called
    EXPECT_CALL(*client_connection_mock_, GetState())
        .WillOnce(::testing::Return(IClientConnection::State::kReady))  // during creation
        .WillRepeatedly(::testing::Return(IClientConnection::State::kStopping));
    EXPECT_CALL(client_factory_mock_, Create(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(client_connection_mock_))));
    auto client = client_cache_.GetMessagePassingClient(pid_);

    // Expect that Stop() is called once and no termination happens
    auto& mock = static_cast<ClientConnectionMock&>(*client);
    EXPECT_CALL(mock, Stop()).Times(1);

    // When RemoveMessagePassingClient is called
    client_cache_.RemoveMessagePassingClient(pid_);

    // Then the client is still cached (and will be evicted by the next GetMessagePassingClient call once it has
    // stopped)
    EXPECT_EQ(client_cache_.GetCachedMessagePassingClient(pid_), client);
}

TEST_P(MessagePassingClientCacheTest, RemoveMessagePassingClientRemovesOtherClientThatHasStoppedSince)
{
    RecordProperty("Description",
                   "Checks that a client left in kStopping by RemoveMessagePassingClient() is removed by a later "
                   "RemoveMessagePassingClient() call for another node once it has stopped, so that a stop that "
                   "completes on the message passing client thread does not leave one cached client per peer.");
    RecordProperty("TestType", "Unit Test");

    // Given a cached client connection, which stays in kStopping when it is removed
    std::atomic<IClientConnection::State> state{IClientConnection::State::kReady};
    EXPECT_CALL(*client_connection_mock_, GetState()).WillRepeatedly([&state]() {
        return state.load();
    });
    EXPECT_CALL(*client_connection_mock_, Stop()).WillOnce([&state]() {
        state = IClientConnection::State::kStopping;
    });
    // and a cached client connection for another node
    auto other_connection =
        score::cpp::pmr::make_unique<::testing::NiceMock<ClientConnectionMock>>(score::cpp::pmr::new_delete_resource());
    ON_CALL(*other_connection, GetState()).WillByDefault(::testing::Return(IClientConnection::State::kReady));
    EXPECT_CALL(client_factory_mock_, Create(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(client_connection_mock_))))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(other_connection))));
    score::cpp::ignore = client_cache_.GetMessagePassingClient(pid_);
    score::cpp::ignore = client_cache_.GetMessagePassingClient(pid2_);
    client_cache_.RemoveMessagePassingClient(pid_);

    // When it has stopped and the other node is removed
    state = IClientConnection::State::kStopped;
    client_cache_.RemoveMessagePassingClient(pid2_);

    // Then the stopped client is no longer cached
    EXPECT_EQ(client_cache_.GetCachedMessagePassingClient(pid_), nullptr);
}

TEST_P(MessagePassingClientCacheTest, RemoveMessagePassingClientDestroysRemovedClientsWithoutBlockingOtherCacheUsers)
{
    RecordProperty("Description",
                   "Checks that the clients that RemoveMessagePassingClient() removes, the requested one and another "
                   "stopped one, are destroyed after the cache lock is released, as in GetMessagePassingClient().");
    RecordProperty("TestType", "Unit Test");

    // Given two cached client connections that have stopped
    auto other_connection =
        score::cpp::pmr::make_unique<::testing::NiceMock<ClientConnectionMock>>(score::cpp::pmr::new_delete_resource());
    EXPECT_CALL(*client_connection_mock_, GetState())
        .WillRepeatedly(::testing::Return(IClientConnection::State::kStopped));
    EXPECT_CALL(*other_connection, GetState()).WillRepeatedly(::testing::Return(IClientConnection::State::kStopped));

    // and whose destructors wait until another thread has used the cache (the timeout only guards against a hang)
    std::array<std::future<void>, 2> other_cache_users{};
    std::array<std::future_status, 2> other_cache_user_status{std::future_status::deferred,
                                                              std::future_status::deferred};
    const auto use_cache_from_other_thread = [this, &other_cache_users, &other_cache_user_status](std::size_t index) {
        return [this, &other_cache_users, &other_cache_user_status, index]() {
            other_cache_users.at(index) = std::async(std::launch::async, [this]() {
                score::cpp::ignore = client_cache_.GetCachedMessagePassingClient(pid2_);
            });
            other_cache_user_status.at(index) = other_cache_users.at(index).wait_for(std::chrono::seconds{3});
        };
    };
    EXPECT_CALL(*client_connection_mock_, Destruct()).WillOnce(use_cache_from_other_thread(0U));
    EXPECT_CALL(*other_connection, Destruct()).WillOnce(use_cache_from_other_thread(1U));
    EXPECT_CALL(client_factory_mock_, Create(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(client_connection_mock_))))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(other_connection))));
    score::cpp::ignore = client_cache_.GetMessagePassingClient(pid_);
    score::cpp::ignore = client_cache_.GetMessagePassingClient(pid2_);

    // When RemoveMessagePassingClient is called for the second one, which also removes the first one
    client_cache_.RemoveMessagePassingClient(pid2_);

    // Then the other threads could use the cache while both connections were being destroyed
    EXPECT_EQ(other_cache_user_status.at(0U), std::future_status::ready);
    EXPECT_EQ(other_cache_user_status.at(1U), std::future_status::ready);
}

TEST_P(MessagePassingClientCacheTest, GetMessagePassingClientEvictsStoppedClient)
{
    // Given a cached client connection that transitions to kStopped state
    EXPECT_CALL(*client_connection_mock_, GetState())
        .WillOnce(::testing::Return(IClientConnection::State::kReady))    // during CreateNewClient polling
        .WillOnce(::testing::Return(IClientConnection::State::kStopped))  // during eviction check
        ;
    EXPECT_CALL(*client_connection_mock_, GetStopReason())
        .WillOnce(::testing::Return(IClientConnection::StopReason::kIoError));
    EXPECT_CALL(*client_connection_mock_, Stop()).Times(0);

    EXPECT_CALL(client_factory_mock_, Create(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(client_connection_mock_))));

    auto client1 = client_cache_.GetMessagePassingClient(pid_);

    // When GetMessagePassingClient is called again for the same node_id
    // Expect the factory to be called again (stale client was evicted)
    auto fresh_connection =
        score::cpp::pmr::make_unique<::testing::NiceMock<ClientConnectionMock>>(score::cpp::pmr::new_delete_resource());
    auto* fresh_connection_ptr = fresh_connection.get();
    EXPECT_CALL(client_factory_mock_, Create(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(fresh_connection))));

    auto client2 = client_cache_.GetMessagePassingClient(pid_);

    // Then the returned client is the new one, not the stale one
    EXPECT_NE(client1, client2);
    EXPECT_EQ(client2.get(), fresh_connection_ptr);
}

TEST_P(MessagePassingClientCacheTest, GetMessagePassingClientKeepsStoppingClient)
{
    RecordProperty("Description",
                   "Checks that a cached connection in kStopping is neither stopped again nor destroyed, as its "
                   "destructor would wait for kStopped, which the message passing callback thread completes.");
    RecordProperty("TestType", "Unit Test");

    // Given a cached client connection that transitions to kStopping state
    EXPECT_CALL(*client_connection_mock_, GetState())
        .WillOnce(::testing::Return(IClientConnection::State::kReady))            // during the wait for the new client
        .WillRepeatedly(::testing::Return(IClientConnection::State::kStopping));  // afterwards
    // Expect it is neither stopped again nor replaced
    EXPECT_CALL(*client_connection_mock_, Stop()).Times(0);
    EXPECT_CALL(client_factory_mock_, Create(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(client_connection_mock_))));

    auto client1 = client_cache_.GetMessagePassingClient(pid_);
    std::weak_ptr<IClientConnection> stopping_client{client1};
    client1.reset();

    // When GetMessagePassingClient is called again for the same node_id
    auto client2 = client_cache_.GetMessagePassingClient(pid_);

    // Then the stopping client is returned and still alive
    EXPECT_EQ(client2, stopping_client.lock());
}

TEST_P(MessagePassingClientCacheTest, GetMessagePassingClientDoesNotEvictReadyClient)
{
    // Given a cached client connection in kReady state
    EXPECT_CALL(*client_connection_mock_, GetState())
        .WillRepeatedly(::testing::Return(IClientConnection::State::kReady));

    // Expect factory is called only once
    EXPECT_CALL(client_factory_mock_, Create(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(client_connection_mock_))));

    auto client1 = client_cache_.GetMessagePassingClient(pid_);
    auto client2 = client_cache_.GetMessagePassingClient(pid_);

    // Then the same client is returned both times
    EXPECT_EQ(client1, client2);
}

TEST_P(MessagePassingClientCacheTest, GetMessagePassingClientStopsStartingClientAndReplacesItOnceStopped)
{
    RecordProperty("Description",
                   "Checks that a cached connection stuck in kStarting is stopped, kept until it has stopped, and then "
                   "replaced, so that the cache never destroys a connection that has not stopped.");
    RecordProperty("TestType", "Unit Test");

    // Given a cached client connection that is stuck in kStarting state
    // (CreateNewClient returned a client that was still connecting)
    std::atomic<IClientConnection::State> state{IClientConnection::State::kStarting};
    EXPECT_CALL(*client_connection_mock_, GetState()).WillRepeatedly([&state]() {
        return state.load();
    });
    EXPECT_CALL(*client_connection_mock_, GetStopReason())
        .WillRepeatedly(::testing::Return(IClientConnection::StopReason::kNone));
    // Stop() moves it to kStopping
    EXPECT_CALL(*client_connection_mock_, Stop()).WillOnce([&state]() {
        state = IClientConnection::State::kStopping;
    });

    EXPECT_CALL(client_factory_mock_, Create(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(client_connection_mock_))));

    auto client1 = client_cache_.GetMessagePassingClient(pid_);

    // When GetMessagePassingClient is called again for the same node_id
    auto client2 = client_cache_.GetMessagePassingClient(pid_);

    // Then the stuck client is stopped but returned, not destroyed
    EXPECT_EQ(client1, client2);

    // and once it has stopped, the next call replaces it
    state = IClientConnection::State::kStopped;
    auto fresh_connection =
        score::cpp::pmr::make_unique<::testing::NiceMock<ClientConnectionMock>>(score::cpp::pmr::new_delete_resource());
    auto* fresh_connection_ptr = fresh_connection.get();
    EXPECT_CALL(client_factory_mock_, Create(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(fresh_connection))));

    auto client3 = client_cache_.GetMessagePassingClient(pid_);

    EXPECT_NE(client1, client3);
    EXPECT_EQ(client3.get(), fresh_connection_ptr);
}

TEST_P(MessagePassingClientCacheTest, GetMessagePassingClientReplacesStartingClientAtOnceWhenItsStopCompletes)
{
    RecordProperty("Description",
                   "Checks that a cached connection stuck in kStarting, whose Stop() completes on the calling thread "
                   "(the message passing client thread), is replaced in the same lookup, so no send is lost.");
    RecordProperty("TestType", "Unit Test");

    // Given a cached client connection that is stuck in kStarting state, and whose Stop() completes at once
    std::atomic<IClientConnection::State> state{IClientConnection::State::kStarting};
    EXPECT_CALL(*client_connection_mock_, GetState()).WillRepeatedly([&state]() {
        return state.load();
    });
    EXPECT_CALL(*client_connection_mock_, GetStopReason())
        .WillRepeatedly(::testing::Return(IClientConnection::StopReason::kUserRequested));
    EXPECT_CALL(*client_connection_mock_, Stop()).WillOnce([&state]() {
        state = IClientConnection::State::kStopped;
    });
    auto fresh_connection =
        score::cpp::pmr::make_unique<::testing::NiceMock<ClientConnectionMock>>(score::cpp::pmr::new_delete_resource());
    auto* fresh_connection_ptr = fresh_connection.get();
    EXPECT_CALL(client_factory_mock_, Create(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(client_connection_mock_))))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(fresh_connection))));
    auto client1 = client_cache_.GetMessagePassingClient(pid_);

    // When GetMessagePassingClient is called again for the same node_id
    auto client2 = client_cache_.GetMessagePassingClient(pid_);

    // Then the stopped client is replaced in the same lookup
    EXPECT_NE(client1, client2);
    EXPECT_EQ(client2.get(), fresh_connection_ptr);
}

TEST_P(MessagePassingClientCacheTest, GetMessagePassingClientDestroysEvictedClientWithoutBlockingOtherCacheUsers)
{
    RecordProperty("Description",
                   "Checks that an evicted connection is destroyed after the cache lock is released. Its destructor "
                   "can wait for the message passing callback thread, which may itself be waiting for that lock.");
    RecordProperty("TestType", "Unit Test");

    // Given a cached client connection that has stopped
    EXPECT_CALL(*client_connection_mock_, GetState())
        .WillRepeatedly(::testing::Return(IClientConnection::State::kStopped));

    // and whose destructor waits until another thread has used the cache (the timeout only guards against a hang)
    std::future<void> other_cache_user{};
    std::future_status other_cache_user_status{std::future_status::deferred};
    EXPECT_CALL(*client_connection_mock_, Destruct()).WillOnce([this, &other_cache_user, &other_cache_user_status]() {
        other_cache_user = std::async(std::launch::async, [this]() {
            score::cpp::ignore = client_cache_.GetCachedMessagePassingClient(pid2_);
        });
        other_cache_user_status = other_cache_user.wait_for(std::chrono::seconds{3});
    });
    EXPECT_CALL(client_factory_mock_, Create(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(client_connection_mock_))))
        .WillOnce(
            ::testing::Return(::testing::ByMove(score::cpp::pmr::make_unique<::testing::NiceMock<ClientConnectionMock>>(
                score::cpp::pmr::new_delete_resource()))));
    score::cpp::ignore = client_cache_.GetMessagePassingClient(pid_);

    // When GetMessagePassingClient is called again for the same node_id and evicts that connection
    score::cpp::ignore = client_cache_.GetMessagePassingClient(pid_);

    // Then the other thread could use the cache while the evicted connection was being destroyed
    EXPECT_EQ(other_cache_user_status, std::future_status::ready);
}

TEST_P(MessagePassingClientCacheTest, GetCachedMessagePassingClientReturnsNullWhenNoClientExists)
{
    EXPECT_CALL(client_factory_mock_, Create(::testing::_, ::testing::_)).Times(0);

    auto client = client_cache_.GetCachedMessagePassingClient(pid_);

    EXPECT_EQ(client, nullptr);
}

TEST_P(MessagePassingClientCacheTest, GetCachedMessagePassingClientReturnsExistingNonReadyClient)
{
    EXPECT_CALL(*client_connection_mock_, GetState())
        .WillRepeatedly(::testing::Return(IClientConnection::State::kStarting));
    EXPECT_CALL(client_factory_mock_, Create(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(client_connection_mock_))));

    auto client1 = client_cache_.GetMessagePassingClient(pid_);

    EXPECT_CALL(client_factory_mock_, Create(::testing::_, ::testing::_)).Times(0);
    auto client2 = client_cache_.GetCachedMessagePassingClient(pid_);

    EXPECT_EQ(client1, client2);
}

class SyncConnectClientFactoryMock : public ClientFactoryMock
{
  public:
    bool SupportsSyncConnectInCallback() const noexcept override
    {
        return true;
    }
};

TEST_P(MessagePassingClientCacheTest, GetMessagePassingClientConnectsOnCallbackThreadByDefault)
{
    RecordProperty("Description",
                   "Checks that a connection is not established on the calling thread if the factory does not support "
                   "that in a callback.");
    RecordProperty("TestType", "Unit Test");

    // Given a factory that does not support a synchronous connect in a callback
    // Expect that the connection is created without it
    EXPECT_CALL(client_factory_mock_,
                Create(::testing::_, ::testing::Field(&IClientFactory::ClientConfig::sync_first_connect, false)))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(client_connection_mock_))));

    // When GetMessagePassingClient is called
    score::cpp::ignore = client_cache_.GetMessagePassingClient(pid_);
}

TEST_P(MessagePassingClientCacheTest, GetMessagePassingClientDoesNotWaitAfterSyncConnect)
{
    RecordProperty("Description",
                   "Checks that a connection is established on the calling thread if the factory supports that in a "
                   "callback, and that the cache then does not wait for a connection that is tried again later.");
    RecordProperty("TestType", "Unit Test");

    // Given a factory that supports a synchronous connect in a callback
    SyncConnectClientFactoryMock client_factory_mock{};
    MessagePassingClientCache client_cache{GetParam(), client_factory_mock};

    // and a connection that is still in kStarting after Start(), as its first attempt has failed
    // Expect that its state is checked only once
    EXPECT_CALL(*client_connection_mock_, GetState())
        .Times(1)
        .WillRepeatedly(::testing::Return(IClientConnection::State::kStarting));
    auto* const client_connection_ptr = client_connection_mock_.get();
    EXPECT_CALL(client_factory_mock,
                Create(::testing::_, ::testing::Field(&IClientFactory::ClientConfig::sync_first_connect, true)))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(client_connection_mock_))));

    // When GetMessagePassingClient is called
    const auto client = client_cache.GetMessagePassingClient(pid_);

    // Then the connection is returned
    EXPECT_EQ(client.get(), client_connection_ptr);
}

}  // namespace
}  // namespace score::mw::com::impl::lola
