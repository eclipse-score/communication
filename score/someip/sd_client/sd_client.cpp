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
#include "score/someip/sd_client/sd_client.h"

#include <chrono>
#include <utility>

namespace score::someip_sd
{

namespace
{

using score::message_passing::IClientConnection;

const score::message_passing::ServiceProtocolConfig kProtocolConfig{protocol::kServiceIdentifier,
                                                                    protocol::kMessageSize,
                                                                    protocol::kMessageSize,
                                                                    protocol::kMessageSize};
const score::message_passing::IClientFactory::ClientConfig kClientConfig{1U, 16U, true, false, false};

}  // namespace

SdClient::SdClient(score::message_passing::IClientFactory& client_factory,
                   AvailabilityHandler availability_handler,
                   SubscriptionStateHandler subscription_state_handler)
    : client_factory_{client_factory},
      availability_handler_{std::move(availability_handler)},
      subscription_state_handler_{std::move(subscription_state_handler)}
{
}

SdClient::~SdClient()
{
    CloseConnection();
    std::unique_lock<std::recursive_mutex> lock{state_mutex_};
    state_condition_.wait(lock, [this]() {
        return connection_ == nullptr;
    });
}

void SdClient::CloseConnection() noexcept
{
    std::lock_guard<std::recursive_mutex> lock{state_mutex_};
    if (connection_)
    {
        if (state_ != IClientConnection::State::kStopped)
        {
            connection_->Stop();
        }
    }
}

std::optional<std::uint16_t> SdClient::Connect(std::chrono::milliseconds timeout)
{
    const std::lock_guard<std::mutex> connect_lock{connect_mutex_};
    if (!CreateConnection())
    {
        return std::nullopt;
    }

    if ((!StartConnection()) || (!WaitUntilReady(timeout)))
    {
        CloseConnection();
        return std::nullopt;
    }

    const auto client_id = SendRegistrationRequest();
    if (!client_id.has_value())
    {
        CloseConnection();
        return std::nullopt;
    }
    return client_id;
}

bool SdClient::CreateConnection()
{
    std::lock_guard<std::recursive_mutex> lock{state_mutex_};
    if (connection_ != nullptr)
    {
        return false;
    }
    connection_ = client_factory_.Create(kProtocolConfig, kClientConfig);
    if (!connection_)
    {
        return false;
    }
    state_ = IClientConnection::State::kStarting;
    return true;
}

bool SdClient::StartConnection()
{
    std::lock_guard<std::recursive_mutex> lock{state_mutex_};
    if (connection_ == nullptr)
    {
        return false;
    }
    connection_->Start(
        [this](IClientConnection::State state) {
            {
                std::lock_guard<std::recursive_mutex> callback_lock{state_mutex_};
                state_ = state;
                if ((state == IClientConnection::State::kStopped) && !registration_in_progress_)
                {
                    // Stopped is destruction-safe; an in-flight registration defers destruction until it returns.
                    connection_.reset();
                }
                // Do not access this object after releasing the mutex: its destructor may be waiting here.
                state_condition_.notify_all();
            }
        },
        [this](score::cpp::span<const std::uint8_t> data) {
            OnNotify(data);
        });
    return true;
}

bool SdClient::WaitUntilReady(std::chrono::milliseconds timeout)
{
    std::unique_lock<std::recursive_mutex> lock{state_mutex_};
    const auto ready = state_condition_.wait_for(lock, timeout, [this]() {
        return state_ != IClientConnection::State::kStarting;
    });
    return ready && (state_ == IClientConnection::State::kReady);
}

std::optional<std::uint16_t> SdClient::SendRegistrationRequest()
{
    protocol::Message request{};
    request.opcode = protocol::Opcode::kRegister;
    const auto request_buffer = protocol::Encode(request);
    protocol::Buffer reply_buffer{};
    IClientConnection* connection{nullptr};
    {
        std::lock_guard<std::recursive_mutex> lock{state_mutex_};
        if ((!connection_) || (state_ != IClientConnection::State::kReady))
        {
            return std::nullopt;
        }
        // Pin before unlocking so even a stop before SendWaitReply starts cannot destroy the connection.
        // The blocking call must run unlocked so stop and reply cancellation can make progress.
        registration_in_progress_ = true;
        connection = connection_.get();
    }
    // TODO(someip-service-discovery): SendWaitReply() has no timeout, as message_passing does not support one.
    const auto reply =
        connection->SendWaitReply(score::cpp::span<const std::uint8_t>{request_buffer.data(), request_buffer.size()},
                                  score::cpp::span<std::uint8_t>{reply_buffer.data(), reply_buffer.size()});
    const auto message = reply.has_value() ? protocol::Decode(reply->data(), reply->size()) : std::nullopt;
    std::lock_guard<std::recursive_mutex> lock{state_mutex_};
    registration_in_progress_ = false;
    if (state_ == IClientConnection::State::kStopped)
    {
        connection_.reset();
        state_condition_.notify_all();
    }
    if ((state_ != IClientConnection::State::kReady) || (!message.has_value()) ||
        (message->opcode != protocol::Opcode::kRegister))
    {
        return std::nullopt;
    }
    return message->client_id;
}

bool SdClient::RequestService(std::uint16_t service, std::uint16_t instance, std::uint8_t major, std::uint32_t minor)
{
    protocol::Message message{};
    message.opcode = protocol::Opcode::kRequestService;
    message.service = service;
    message.instance = instance;
    message.major = major;
    message.minor = minor;
    return Send(message);
}

bool SdClient::ReleaseService(std::uint16_t service, std::uint16_t instance)
{
    protocol::Message message{};
    message.opcode = protocol::Opcode::kReleaseService;
    message.service = service;
    message.instance = instance;
    return Send(message);
}

bool SdClient::Subscribe(std::uint16_t service, std::uint16_t instance, std::uint16_t eventgroup, std::uint8_t major)
{
    protocol::Message message{};
    message.opcode = protocol::Opcode::kSubscribe;
    message.service = service;
    message.instance = instance;
    message.eventgroup = eventgroup;
    message.major = major;
    return Send(message);
}

bool SdClient::Unsubscribe(std::uint16_t service, std::uint16_t instance, std::uint16_t eventgroup)
{
    protocol::Message message{};
    message.opcode = protocol::Opcode::kUnsubscribe;
    message.service = service;
    message.instance = instance;
    message.eventgroup = eventgroup;
    return Send(message);
}

bool SdClient::OfferService(std::uint16_t service, std::uint16_t instance, std::uint8_t major, std::uint32_t minor)
{
    protocol::Message message{};
    message.opcode = protocol::Opcode::kOfferService;
    message.service = service;
    message.instance = instance;
    message.major = major;
    message.minor = minor;
    return Send(message);
}

bool SdClient::StopOfferService(std::uint16_t service, std::uint16_t instance)
{
    protocol::Message message{};
    message.opcode = protocol::Opcode::kStopOfferService;
    message.service = service;
    message.instance = instance;
    return Send(message);
}

bool SdClient::Send(const protocol::Message& message)
{
    std::lock_guard<std::recursive_mutex> lock{state_mutex_};
    if ((!connection_) || (state_ != IClientConnection::State::kReady))
    {
        return false;
    }
    const auto buffer = protocol::Encode(message);
    return connection_->Send(score::cpp::span<const std::uint8_t>{buffer.data(), buffer.size()}).has_value();
}

void SdClient::OnNotify(score::cpp::span<const std::uint8_t> data)
{
    const auto message = protocol::Decode(data.data(), data.size());
    if (!message.has_value())
    {
        return;
    }
    switch (message->opcode)
    {
        case protocol::Opcode::kAvailability:
            if (availability_handler_)
            {
                availability_handler_(message->service, message->instance, message->flag != 0U);
            }
            break;
        case protocol::Opcode::kSubscriptionState:
            if (subscription_state_handler_)
            {
                subscription_state_handler_(
                    message->service, message->instance, message->eventgroup, message->flag != 0U);
            }
            break;
        case protocol::Opcode::kRegister:
        case protocol::Opcode::kRequestService:
        case protocol::Opcode::kReleaseService:
        case protocol::Opcode::kSubscribe:
        case protocol::Opcode::kUnsubscribe:
        case protocol::Opcode::kOfferService:
        case protocol::Opcode::kStopOfferService:
        default:
            break;
    }
}

}  // namespace score::someip_sd
