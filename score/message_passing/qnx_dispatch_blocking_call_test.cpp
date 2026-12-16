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
#include <gtest/gtest.h>

#include "score/message_passing/qnx_dispatch/qnx_dispatch_client_factory.h"
#include "score/message_passing/qnx_dispatch/qnx_dispatch_engine.h"
#include "score/message_passing/qnx_dispatch/qnx_dispatch_server_factory.h"

#include "score/message_passing/i_server_connection.h"

#include <unistd.h>

#include <array>
#include <atomic>
#include <chrono>
#include <functional>
#include <future>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace score::message_passing
{
namespace
{

using namespace ::testing;

constexpr std::chrono::seconds kTimeout{5};
constexpr std::uint32_t kMaxMessageSize = 8U;
constexpr std::uint8_t kOuterRequest = 1U;
constexpr std::uint8_t kInnerRequest = 2U;

using Bytes = std::vector<std::uint8_t>;

Bytes StatusBytes(std::initializer_list<std::int32_t> statuses)
{
    Bytes bytes;
    for (const auto status : statuses)
    {
        bytes.push_back(static_cast<std::uint8_t>(status));
    }
    return bytes;
}

void ReplyWithStatus(IServerConnection& connection, std::initializer_list<std::int32_t> statuses)
{
    const Bytes reply = StatusBytes(statuses);
    EXPECT_TRUE(connection.Reply(score::cpp::span<const std::uint8_t>{reply.data(), reply.size()}).has_value());
}

class Gate
{
  public:
    void Open()
    {
        if (!opened_.exchange(true))
        {
            promise_.set_value();
        }
    }

    bool Wait() const
    {
        return future_.wait_for(kTimeout) == std::future_status::ready;
    }

  private:
    std::atomic<bool> opened_{false};
    std::promise<void> promise_{};
    std::shared_future<void> future_{promise_.get_future()};
};

class Client
{
  public:
    struct CallResult
    {
        std::int32_t error;
        Bytes reply;
    };

    Client(QnxDispatchClientFactory& factory,
           const std::string& identifier,
           IClientConnection::NotifyCallback notify_callback)
        : ready_{}, ready_future_{ready_.get_future()}, ready_signaled_{false}, connection_{}
    {
        const ServiceProtocolConfig protocol_config{identifier, kMaxMessageSize, kMaxMessageSize, kMaxMessageSize};
        connection_ = factory.Create(protocol_config, IClientFactory::ClientConfig{1U, 1U, false, true, false});
        connection_->Start(
            [this](const IClientConnection::State state) {
                if ((state == IClientConnection::State::kReady) && !ready_signaled_.exchange(true))
                {
                    ready_.set_value();
                }
            },
            std::move(notify_callback));
    }

    bool WaitReady()
    {
        return ready_future_.wait_for(kTimeout) == std::future_status::ready;
    }

    CallResult Call(const score::cpp::span<const std::uint8_t> message)
    {
        std::array<std::uint8_t, kMaxMessageSize> reply_buffer{};
        const auto reply = connection_->SendWaitReply(message, reply_buffer);
        if (!reply.has_value())
        {
            return {reply.error().GetOsDependentErrorCode(), {}};
        }
        return {0, Bytes(reply.value().begin(), reply.value().end())};
    }

    CallResult Call(const Bytes& message)
    {
        return Call(score::cpp::span<const std::uint8_t>{message.data(), message.size()});
    }

    bool Send(const Bytes& message)
    {
        return connection_->Send(score::cpp::span<const std::uint8_t>{message.data(), message.size()}).has_value();
    }

  private:
    std::promise<void> ready_;
    std::future<void> ready_future_;
    std::atomic<bool> ready_signaled_;
    score::cpp::pmr::unique_ptr<IClientConnection> connection_;
};

// a server on its own engine, plus a client factory on the same engine for the calls made from its callbacks
class Service
{
  public:
    using Handler = std::function<void(IServerConnection&, score::cpp::span<const std::uint8_t>)>;

    Service(std::string identifier, const std::uint32_t server_thread_count)
        : identifier_{std::move(identifier)},
          protocol_config_{identifier_, kMaxMessageSize, kMaxMessageSize, kMaxMessageSize},
          engine_{MakeEngine(server_thread_count)},
          server_factory_{engine_},
          client_factory_{engine_},
          on_request_{},
          on_send_{},
          server_{}
    {
    }

    ~Service()
    {
        StopListening();
    }

    Service(const Service&) = delete;
    Service(Service&&) = delete;
    Service& operator=(const Service&) = delete;
    Service& operator=(Service&&) = delete;

    void Listen(Handler on_request, Handler on_send = {}, ConnectCallback connect_callback = {})
    {
        on_request_ = std::move(on_request);
        on_send_ = std::move(on_send);
        server_ = server_factory_.Create(protocol_config_, IServerFactory::ServerConfig{0U, 0U, 1U});
        ASSERT_TRUE(server_);

        if (connect_callback.empty())
        {
            connect_callback = [](IServerConnection&) -> std::uintptr_t {
                return 0U;
            };
        }
        auto disconnect_callback = [](IServerConnection&) {};
        auto sent_callback = [this](IServerConnection& connection,
                                    score::cpp::span<const std::uint8_t> message) -> score::cpp::blank {
            if (on_send_)
            {
                on_send_(connection, message);
            }
            return {};
        };
        auto sent_with_reply_callback = [this](IServerConnection& connection,
                                               score::cpp::span<const std::uint8_t> message) -> score::cpp::blank {
            if (on_request_)
            {
                on_request_(connection, message);
            }
            return {};
        };
        ASSERT_TRUE(server_
                        ->StartListening(
                            std::move(connect_callback), disconnect_callback, sent_callback, sent_with_reply_callback)
                        .has_value());
    }

    void StopListening()
    {
        if (server_)
        {
            server_->StopListening();
        }
    }

    const std::string& GetIdentifier() const
    {
        return identifier_;
    }

    QnxDispatchClientFactory& GetClientFactory()
    {
        return client_factory_;
    }

  private:
    static std::shared_ptr<QnxDispatchEngine> MakeEngine(const std::uint32_t server_thread_count)
    {
        EngineConfig config{score::cpp::pmr::get_default_resource()};
        config.server_thread_count = server_thread_count;
        return score::cpp::pmr::make_shared<QnxDispatchEngine>(score::cpp::pmr::get_default_resource(),
                                                               std::move(config));
    }

    std::string identifier_;
    ServiceProtocolConfig protocol_config_;
    std::shared_ptr<QnxDispatchEngine> engine_;
    QnxDispatchServerFactory server_factory_;
    QnxDispatchClientFactory client_factory_;
    Handler on_request_;
    Handler on_send_;
    score::cpp::pmr::unique_ptr<IServer> server_;
};

class BlockingCallTest : public ::testing::Test
{
  protected:
    void TearDown() override
    {
        leaf_gate_.Open();
        leaf_entered_.Open();
        first_entered_.Open();
        second_entered_.Open();
        for (auto& service : services_)
        {
            service->StopListening();
        }
        clients_.clear();
        client_factories_.clear();
        services_.clear();
    }

    Service& AddService(const std::uint32_t server_thread_count)
    {
        static std::atomic<std::uint32_t> counter{0U};
        std::string identifier{"test_blocking_"};
        identifier += std::to_string(::getpid()) + "_" + std::to_string(++counter);
        services_.push_back(std::make_unique<Service>(std::move(identifier), server_thread_count));
        return *services_.back();
    }

    QnxDispatchClientFactory& AddClientFactory(const std::uint32_t server_thread_count = 1U)
    {
        EngineConfig config{};
        config.server_thread_count = server_thread_count;
        auto engine = score::cpp::pmr::make_shared<QnxDispatchEngine>(config.memory_resource, std::move(config));
        client_factories_.push_back(std::make_unique<QnxDispatchClientFactory>(std::move(engine)));
        return *client_factories_.back();
    }

    Client& AddClient(QnxDispatchClientFactory& factory,
                      const Service& target,
                      IClientConnection::NotifyCallback notify_callback = {})
    {
        clients_.push_back(std::make_unique<Client>(factory, target.GetIdentifier(), std::move(notify_callback)));
        EXPECT_TRUE(clients_.back()->WaitReady());
        return *clients_.back();
    }

    Gate leaf_gate_;
    Gate leaf_entered_;
    Gate first_entered_;
    Gate second_entered_;

  private:
    std::vector<std::unique_ptr<Service>> services_;
    std::vector<std::unique_ptr<QnxDispatchClientFactory>> client_factories_;
    std::vector<std::unique_ptr<Client>> clients_;
};

struct ForwardingParam
{
    std::uint32_t server_thread_count;
    bool separate_client_engine;
};

class ForwardingTest : public BlockingCallTest, public WithParamInterface<ForwardingParam>
{
};

TEST_F(BlockingCallTest, ClientOnlyEngineCanSendAndReceiveReplies)
{
    Service& leaf = AddService(1U);
    leaf.Listen([](IServerConnection& connection, score::cpp::span<const std::uint8_t>) {
        ReplyWithStatus(connection, {0});
    });

    Client& caller = AddClient(AddClientFactory(0U), leaf);
    const auto result = caller.Call(Bytes{kOuterRequest});
    EXPECT_EQ(result.error, 0);
    EXPECT_EQ(result.reply, StatusBytes({0}));
}

TEST_F(BlockingCallTest, ConnectCallbackIsRefusedForConnectionsOfAnyEngine)
{
    std::atomic<std::uint32_t> leaf_requests{0U};
    Service& leaf = AddService(1U);
    leaf.Listen([&leaf_requests](IServerConnection& connection, score::cpp::span<const std::uint8_t>) {
        ++leaf_requests;
        ReplyWithStatus(connection, {0});
    });

    Service& middle = AddService(2U);
    Client& same_engine_client = AddClient(middle.GetClientFactory(), leaf);
    Client& other_engine_client = AddClient(AddClientFactory(), leaf);
    std::promise<std::pair<std::int32_t, std::int32_t>> errors;
    auto errors_future = errors.get_future();
    middle.Listen(
        [&same_engine_client](IServerConnection& connection, score::cpp::span<const std::uint8_t> request) {
            ReplyWithStatus(connection, {same_engine_client.Call(request).error});
        },
        {},
        [&same_engine_client, &other_engine_client, &errors](IServerConnection&) -> std::uintptr_t {
            const auto same_engine = same_engine_client.Call(Bytes{kInnerRequest});
            const auto other_engine = other_engine_client.Call(Bytes{kInnerRequest});
            errors.set_value({same_engine.error, other_engine.error});
            return 0U;
        });

    Client& caller = AddClient(AddClientFactory(), middle);
    ASSERT_EQ(errors_future.wait_for(kTimeout), std::future_status::ready);
    const auto [same_engine_error, other_engine_error] = errors_future.get();
    EXPECT_EQ(same_engine_error, EDEADLK);
    EXPECT_EQ(other_engine_error, EDEADLK);
    EXPECT_EQ(leaf_requests.load(), 0U);

    // Refused connect calls must not consume the permit used by later message callbacks.
    const auto result = caller.Call(Bytes{kOuterRequest});
    EXPECT_EQ(result.error, 0);
    EXPECT_EQ(result.reply, StatusBytes({0}));
    EXPECT_EQ(leaf_requests.load(), 1U);
}

TEST_P(ForwardingTest, ServerCallbackMayBlockOnlyIfAnotherServerThreadStaysFree)
{
    const std::uint32_t server_thread_count = GetParam().server_thread_count;
    const bool separate_client_engine = GetParam().separate_client_engine;

    std::atomic<std::uint32_t> leaf_requests{0U};
    Service& leaf = AddService(1U);
    leaf.Listen([&leaf_requests](IServerConnection& connection, score::cpp::span<const std::uint8_t>) {
        ++leaf_requests;
        ReplyWithStatus(connection, {0});
    });

    Service& middle = AddService(server_thread_count);
    QnxDispatchClientFactory& outgoing_factory =
        separate_client_engine ? AddClientFactory() : middle.GetClientFactory();
    Client& middle_to_leaf = AddClient(outgoing_factory, leaf);
    middle.Listen([&middle_to_leaf](IServerConnection& connection, score::cpp::span<const std::uint8_t> request) {
        ReplyWithStatus(connection, {middle_to_leaf.Call(request).error});
    });

    Client& caller = AddClient(AddClientFactory(), middle);
    const auto result = caller.Call(Bytes{kOuterRequest});

    const bool permitted = server_thread_count > 1U;
    EXPECT_EQ(result.error, 0);
    EXPECT_EQ(result.reply, StatusBytes({permitted ? 0 : EDEADLK}));
    EXPECT_EQ(leaf_requests.load(), permitted ? 1U : 0U);
}

INSTANTIATE_TEST_SUITE_P(QnxDispatch,
                         ForwardingTest,
                         Values(ForwardingParam{1U, false},
                                ForwardingParam{2U, false},
                                ForwardingParam{3U, false},
                                ForwardingParam{1U, true},
                                ForwardingParam{2U, true}),
                         [](const TestParamInfo<ForwardingParam>& param_info) {
                             return "Threads" + std::to_string(param_info.param.server_thread_count) +
                                    (param_info.param.separate_client_engine ? "SeparateClientEngine" : "SharedEngine");
                         });

TEST_F(BlockingCallTest, ReservedServerThreadServesRequestsWhileAnotherOneIsBlocked)
{
    std::atomic<std::uint32_t> leaf_requests{0U};
    Service& leaf = AddService(1U);
    leaf.Listen([this, &leaf_requests](IServerConnection& connection, score::cpp::span<const std::uint8_t>) {
        if (++leaf_requests == 1U)
        {
            leaf_entered_.Open();
            leaf_gate_.Wait();
        }
        ReplyWithStatus(connection, {0});
    });

    Service& middle = AddService(2U);
    Client& middle_to_leaf = AddClient(middle.GetClientFactory(), leaf);
    middle.Listen([&middle_to_leaf](IServerConnection& connection, score::cpp::span<const std::uint8_t> request) {
        ReplyWithStatus(connection, {middle_to_leaf.Call(request).error});
    });

    QnxDispatchClientFactory& caller_factory = AddClientFactory();
    Client& first_caller = AddClient(caller_factory, middle);
    Client& second_caller = AddClient(caller_factory, middle);
    Client& third_caller = AddClient(caller_factory, middle);

    auto first_result = std::async(std::launch::async, [&first_caller]() {
        return first_caller.Call(Bytes{kOuterRequest});
    });
    ASSERT_TRUE(leaf_entered_.Wait());

    // one of the two server threads is blocked in its call, so the other one must refuse to block, but still serve
    const auto second_result = second_caller.Call(Bytes{kOuterRequest});
    EXPECT_EQ(second_result.reply, StatusBytes({EDEADLK}));
    EXPECT_NE(first_result.wait_for(std::chrono::seconds{0}), std::future_status::ready);

    leaf_gate_.Open();
    ASSERT_EQ(first_result.wait_for(kTimeout), std::future_status::ready);
    EXPECT_EQ(first_result.get().reply, StatusBytes({0}));

    // the blocked thread is released, so blocking is permitted again
    EXPECT_EQ(third_caller.Call(Bytes{kOuterRequest}).reply, StatusBytes({0}));
}

class ServerCapacityTest : public BlockingCallTest, public WithParamInterface<std::uint32_t>
{
};

TEST_P(ServerCapacityTest, KeepsOneWorkerFreeAtConfiguredBlockingCapacity)
{
    const std::uint32_t server_thread_count = GetParam();
    const std::uint32_t max_holders = server_thread_count - 1U;
    std::atomic<std::uint32_t> active_holders{0U};
    Service& server = AddService(server_thread_count);
    auto engine = server.GetClientFactory().GetEngine();
    server.Listen([this, engine, &active_holders, max_holders](IServerConnection& connection,
                                                               score::cpp::span<const std::uint8_t> request) {
        const auto permission = engine->TryBeginBlockingCall();
        if (!permission.has_value())
        {
            ReplyWithStatus(connection, {permission.error().GetOsDependentErrorCode()});
            return;
        }
        if ((request.size() > 0U) && (request[0] == kOuterRequest))
        {
            if (++active_holders == max_holders)
            {
                leaf_entered_.Open();
            }
            EXPECT_TRUE(leaf_gate_.Wait());
            --active_holders;
        }
        engine->EndBlockingCall();
        ReplyWithStatus(connection, {0});
    });

    QnxDispatchClientFactory& caller_factory = AddClientFactory();
    std::vector<std::future<Client::CallResult>> pending_results;
    pending_results.reserve(max_holders);
    for (std::uint32_t i = 0U; i < max_holders; ++i)
    {
        Client& caller = AddClient(caller_factory, server);
        pending_results.push_back(std::async(std::launch::async, [&caller]() {
            return caller.Call(Bytes{kOuterRequest});
        }));
    }
    const bool capacity_held = leaf_entered_.Wait();
    if (!capacity_held)
    {
        // Release callers before an assertion can destroy their futures.
        leaf_gate_.Open();
    }
    ASSERT_TRUE(capacity_held);

    Client& probe = AddClient(caller_factory, server);
    const auto refused = probe.Call(Bytes{kInnerRequest});
    EXPECT_EQ(refused.error, 0);
    EXPECT_EQ(refused.reply, StatusBytes({EDEADLK}));
    EXPECT_EQ(active_holders.load(), max_holders);

    leaf_gate_.Open();
    for (auto& pending : pending_results)
    {
        EXPECT_EQ(pending.wait_for(kTimeout), std::future_status::ready);
        EXPECT_EQ(pending.get().reply, StatusBytes({0}));
    }
    EXPECT_EQ(active_holders.load(), 0U);
    EXPECT_EQ(probe.Call(Bytes{kInnerRequest}).reply, StatusBytes({0}));
}

INSTANTIATE_TEST_SUITE_P(QnxDispatch,
                         ServerCapacityTest,
                         Values(2U, 3U),
                         [](const TestParamInfo<std::uint32_t>& param_info) {
                             return "Threads" + std::to_string(param_info.param);
                         });

Service::Handler MakeMutualHandler(Gate& own_entered, Gate& peer_entered, std::atomic<Client*>& to_peer)
{
    return [&own_entered, &peer_entered, &to_peer](IServerConnection& connection,
                                                   score::cpp::span<const std::uint8_t> request) {
        if ((request.size() > 0U) && (request[0] == kInnerRequest))
        {
            ReplyWithStatus(connection, {0});
            return;
        }
        own_entered.Open();
        peer_entered.Wait();
        ReplyWithStatus(connection, {to_peer.load()->Call(Bytes{kInnerRequest}).error});
    };
}

class MutualRequestTest : public BlockingCallTest, public WithParamInterface<std::uint32_t>
{
};

TEST_P(MutualRequestTest, SimultaneousRequestsInBothDirectionsDoNotDeadlock)
{
    const std::uint32_t server_thread_count = GetParam();

    std::atomic<Client*> first_to_second{nullptr};
    std::atomic<Client*> second_to_first{nullptr};
    Service& first = AddService(server_thread_count);
    Service& second = AddService(server_thread_count);
    first.Listen(MakeMutualHandler(first_entered_, second_entered_, first_to_second));
    second.Listen(MakeMutualHandler(second_entered_, first_entered_, second_to_first));
    first_to_second = &AddClient(first.GetClientFactory(), second);
    second_to_first = &AddClient(second.GetClientFactory(), first);

    QnxDispatchClientFactory& caller_factory = AddClientFactory();
    Client& first_caller = AddClient(caller_factory, first);
    Client& second_caller = AddClient(caller_factory, second);

    auto first_result = std::async(std::launch::async, [&first_caller]() {
        return first_caller.Call(Bytes{kOuterRequest});
    });
    const auto second_result = second_caller.Call(Bytes{kOuterRequest});
    ASSERT_EQ(first_result.wait_for(kTimeout), std::future_status::ready);

    const std::int32_t expected_status = (server_thread_count > 1U) ? 0 : EDEADLK;
    EXPECT_EQ(first_result.get().reply, StatusBytes({expected_status}));
    EXPECT_EQ(second_result.reply, StatusBytes({expected_status}));
}

INSTANTIATE_TEST_SUITE_P(QnxDispatch,
                         MutualRequestTest,
                         Values(1U, 2U),
                         [](const TestParamInfo<std::uint32_t>& param_info) {
                             return "Threads" + std::to_string(param_info.param);
                         });

TEST_F(BlockingCallTest, ClientCallbackThreadIsRefusedForConnectionsOfAnyEngine)
{
    Service& leaf = AddService(1U);
    leaf.Listen({}, [](IServerConnection& connection, score::cpp::span<const std::uint8_t> message) {
        EXPECT_TRUE(connection.Notify(message).has_value());
    });

    struct Observation
    {
        std::atomic<Client*> notified_client{nullptr};
        Client* other_engine_client{nullptr};
        std::promise<std::pair<std::int32_t, std::int32_t>> errors;
    } observation;
    auto errors_future = observation.errors.get_future();
    observation.other_engine_client = &AddClient(AddClientFactory(), leaf);
    observation.notified_client =
        &AddClient(AddClientFactory(), leaf, [&observation](score::cpp::span<const std::uint8_t>) {
            const auto same_engine = observation.notified_client.load()->Call(Bytes{kOuterRequest});
            const auto other_engine = observation.other_engine_client->Call(Bytes{kOuterRequest});
            observation.errors.set_value({same_engine.error, other_engine.error});
        });

    ASSERT_TRUE(observation.notified_client.load()->Send(Bytes{kOuterRequest}));
    ASSERT_EQ(errors_future.wait_for(kTimeout), std::future_status::ready);
    const auto [same_engine_error, other_engine_error] = errors_future.get();
    EXPECT_EQ(same_engine_error, EDEADLK);
    EXPECT_EQ(other_engine_error, EDEADLK);
}

TEST_F(BlockingCallTest, BlockingCallPermitIsReleasedAfterFailedCall)
{
    Service& leaf = AddService(1U);
    leaf.Listen([](IServerConnection& connection, score::cpp::span<const std::uint8_t>) {
        ReplyWithStatus(connection, {0});
    });

    Service& middle = AddService(2U);
    Client& middle_to_leaf = AddClient(middle.GetClientFactory(), leaf);
    middle.Listen([&middle_to_leaf](IServerConnection& connection, score::cpp::span<const std::uint8_t> request) {
        // the only permit is taken and given back by a call that fails for a reason unrelated to blocking
        const auto too_long_result = middle_to_leaf.Call(Bytes(kMaxMessageSize + 1U, std::uint8_t{0U}));
        const auto valid_result = middle_to_leaf.Call(request);
        ReplyWithStatus(connection, {too_long_result.error, valid_result.error});
    });

    Client& caller = AddClient(AddClientFactory(), middle);
    const auto result = caller.Call(Bytes{kOuterRequest});

    EXPECT_EQ(result.error, 0);
    EXPECT_EQ(result.reply, StatusBytes({EMSGSIZE, 0}));
}

}  // namespace
}  // namespace score::message_passing
