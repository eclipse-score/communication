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
#include "score/someip/sd_daemon/sd_only_router/routing_control_client.h"

#include "score/mw/log/logging.h"

#include <array>
#include <cstdint>

namespace score::someip::sd_daemon
{
namespace
{

using score::message_passing::IClientConnection;

constexpr auto kLogContext{"SDRC"};

const score::message_passing::ServiceProtocolConfig kProtocolConfig{routing_control_protocol::kServiceIdentifier,
                                                                    routing_control_protocol::kMaxMessageSize,
                                                                    0U,
                                                                    0U};
// Fully ordered: the routing module applies the commands in the order they are sent.
const score::message_passing::IClientFactory::ClientConfig kClientConfig{0U, 64U, true, false, false};

}  // namespace

RoutingControlClient::RoutingControlClient(score::message_passing::IClientFactory& client_factory) noexcept
    : client_factory_{client_factory}
{
}

RoutingControlClient::~RoutingControlClient() noexcept
{
    if (connection_ != nullptr)
    {
        connection_->Stop();
        connection_.reset();
    }
}

bool RoutingControlClient::Connect(const std::chrono::milliseconds timeout) noexcept
{
    if (connection_ == nullptr)
    {
        connection_ = client_factory_.Create(kProtocolConfig, kClientConfig);
        if (connection_ == nullptr)
        {
            score::mw::log::LogError(kLogContext) << "Creating the routing control connection failed";
            return false;
        }
        {
            std::lock_guard<std::mutex> lock{state_mutex_};
            state_ = IClientConnection::State::kStarting;
        }
        connection_->Start(
            [this](const IClientConnection::State state) noexcept {
                OnStateChange(state);
            },
            [](score::cpp::span<const std::uint8_t>) noexcept {});
    }

    std::unique_lock<std::mutex> lock{state_mutex_};
    const bool ready = state_changed_.wait_for(lock, timeout, [this]() noexcept {
        return state_ != IClientConnection::State::kStarting;
    });
    return ready && (state_ == IClientConnection::State::kReady);
}

bool RoutingControlClient::Send(const routing_control_protocol::Message& command) noexcept
{
    {
        std::lock_guard<std::mutex> lock{state_mutex_};
        if ((connection_ == nullptr) || (state_ != IClientConnection::State::kReady))
        {
            score::mw::log::LogWarn(kLogContext) << "Routing module not connected, routing command"
                                                 << static_cast<std::uint32_t>(command.opcode) << "dropped";
            return false;
        }
    }
    std::array<std::uint8_t, routing_control_protocol::kMaxMessageSize> buffer{};
    const auto size = routing_control_protocol::Encode(command, buffer);
    if (!size.has_value())
    {
        score::mw::log::LogError(kLogContext) << "Invalid routing command" << static_cast<std::uint32_t>(command.opcode)
                                              << "dropped, error" << static_cast<std::uint32_t>(size.error());
        return false;
    }
    const auto sent = connection_->Send(score::cpp::span<const std::uint8_t>{buffer.data(), size.value()});
    if (!sent.has_value())
    {
        score::mw::log::LogWarn(kLogContext) << "Sending routing command" << static_cast<std::uint32_t>(command.opcode)
                                             << "failed:" << sent.error().ToString();
        return false;
    }
    return true;
}

void RoutingControlClient::OnStateChange(const IClientConnection::State state) noexcept
{
    {
        std::lock_guard<std::mutex> lock{state_mutex_};
        if ((state_ == IClientConnection::State::kReady) && (state != IClientConnection::State::kReady))
        {
            score::mw::log::LogError(kLogContext)
                << "Connection to the routing module lost, routing commands are dropped from now on";
        }
        state_ = state;
    }
    state_changed_.notify_all();
}

}  // namespace score::someip::sd_daemon
