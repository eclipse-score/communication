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

#include <algorithm>
#include <chrono>
#include <limits>
#include <utility>

namespace score::someip_sd
{

namespace
{

namespace protocol = score::someip::sd_control_protocol;
using score::message_passing::IClientConnection;

const score::message_passing::ServiceProtocolConfig kProtocolConfig{protocol::kServiceIdentifier,
                                                                    protocol::kMessageSize,
                                                                    protocol::kMessageSize,
                                                                    protocol::kMessageSize};
const score::message_passing::IClientFactory::ClientConfig kClientConfig{1U, 16U, true, false, false};
constexpr std::uint16_t kAnyInstance{0xFFFFU};

class SearchHandlerScope final
{
  public:
    SearchHandlerScope(std::mutex& mutex, std::thread::id& dispatching_thread)
        : mutex_{mutex}, dispatching_thread_{dispatching_thread}
    {
        std::lock_guard<std::mutex> lock{mutex_};
        previous_ = dispatching_thread_;
        dispatching_thread_ = std::this_thread::get_id();
    }

    ~SearchHandlerScope() noexcept
    {
        std::lock_guard<std::mutex> lock{mutex_};
        dispatching_thread_ = previous_;
    }

    SearchHandlerScope(const SearchHandlerScope&) = delete;
    SearchHandlerScope& operator=(const SearchHandlerScope&) = delete;
    SearchHandlerScope(SearchHandlerScope&&) = delete;
    SearchHandlerScope& operator=(SearchHandlerScope&&) = delete;

  private:
    std::mutex& mutex_;
    std::thread::id& dispatching_thread_;
    std::thread::id previous_{};
};

}  // namespace

SdClient::SdClient(score::message_passing::IClientFactory& client_factory,
                   SubscriptionStateHandler subscription_state_handler)
    : client_factory_{client_factory}, subscription_state_handler_{std::move(subscription_state_handler)}
{
}

SdClient::~SdClient()
{
    {
        std::lock_guard<std::recursive_mutex> lock{search_mutex_};
        searches_.clear();
        available_.clear();
    }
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

bool SdClient::IsConnected() const
{
    return connection_ && (state_ == IClientConnection::State::kReady) && registered_;
}

bool SdClient::EnsureConnected()
{
    {
        std::lock_guard<std::recursive_mutex> lock{state_mutex_};
        if (IsConnected())
        {
            return true;
        }
    }
    if (IsDispatchingHandlerOnCurrentThread())
    {
        return false;
    }
    const std::lock_guard<std::mutex> connect_lock{connect_mutex_};
    {
        std::lock_guard<std::recursive_mutex> lock{state_mutex_};
        if (IsConnected())
        {
            return true;
        }
    }
    return Connect();
}

bool SdClient::SendIfConnected(const protocol::Message& message)
{
    return EnsureConnected() && Send(message);
}

bool SdClient::IsDispatchingHandlerOnCurrentThread() const
{
    std::lock_guard<std::mutex> lock{dispatch_mutex_};
    return dispatching_thread_ == std::this_thread::get_id();
}

bool SdClient::Connect(std::chrono::milliseconds timeout)
{
    if (!CreateConnection())
    {
        return false;
    }

    if ((!StartConnection()) || (!WaitUntilReady(timeout)) || (!SendRegistrationRequest()))
    {
        CloseConnection();
        return false;
    }
    return true;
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
                if (state != IClientConnection::State::kReady)
                {
                    registered_ = false;
                }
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

bool SdClient::SendRegistrationRequest()
{
    protocol::Message request{};
    request.opcode = protocol::Opcode::kRegister;
    const auto request_buffer = protocol::Encode(request);
    if (!request_buffer.has_value())
    {
        return false;
    }
    protocol::Buffer reply_buffer{};
    IClientConnection* connection{nullptr};
    {
        std::lock_guard<std::recursive_mutex> lock{state_mutex_};
        if ((!connection_) || (state_ != IClientConnection::State::kReady))
        {
            return false;
        }
        // Pin before unlocking so even a stop before SendWaitReply starts cannot destroy the connection.
        // The blocking call must run unlocked so stop and reply cancellation can make progress.
        registration_in_progress_ = true;
        connection = connection_.get();
    }
    // TODO(someip-service-discovery): SendWaitReply() has no timeout, as message_passing does not support one.
    const auto reply =
        connection->SendWaitReply(score::cpp::span<const std::uint8_t>{request_buffer->data(), request_buffer->size()},
                                  score::cpp::span<std::uint8_t>{reply_buffer.data(), reply_buffer.size()});
    bool is_register_reply{false};
    if (reply.has_value())
    {
        const auto message = protocol::Decode(reply.value());
        is_register_reply = message.has_value() && (message->opcode == protocol::Opcode::kRegister);
    }
    std::lock_guard<std::recursive_mutex> lock{state_mutex_};
    registration_in_progress_ = false;
    if (state_ == IClientConnection::State::kStopped)
    {
        connection_.reset();
        state_condition_.notify_all();
    }
    if ((state_ != IClientConnection::State::kReady) || (!is_register_reply))
    {
        return false;
    }
    registered_ = true;
    return true;
}

bool SdClient::StartSearch(SearchId search_id,
                           std::uint16_t service,
                           std::uint16_t instance,
                           std::uint8_t major,
                           std::uint32_t minor,
                           SearchHandler handler)
{
    if (!EnsureConnected())
    {
        return false;
    }
    std::lock_guard<std::recursive_mutex> lock{search_mutex_};
    const SearchTarget target{service, instance};
    // Check before inserting: emplace would consume the handler even if the id is a duplicate.
    if (searches_.find(search_id) != searches_.end())
    {
        return false;
    }
    const bool already_requested = IsTargetSearched(target);
    searches_.emplace(search_id, Search{target, std::move(handler)});
    if ((!already_requested) && (!RequestService(service, instance, major, minor)))
    {
        searches_.erase(search_id);
        return false;
    }
    if (!FindAvailableInstances(target).empty())
    {
        CallHandler(search_id);
    }
    return true;
}

bool SdClient::StopSearch(SearchId search_id)
{
    std::lock_guard<std::recursive_mutex> lock{search_mutex_};
    const auto search = searches_.find(search_id);
    if (search == searches_.end())
    {
        return true;
    }
    const auto target = search->second.target;
    searches_.erase(search);
    bool released{true};
    if (!IsTargetSearched(target))
    {
        std::lock_guard<std::recursive_mutex> state_lock{state_mutex_};
        if (IsConnected())
        {
            released = ReleaseService(target.first, target.second);
        }
    }
    RemoveUnsearchedAvailability();
    return released;
}

bool SdClient::IsTargetSearched(const SearchTarget& target) const
{
    return std::any_of(searches_.cbegin(), searches_.cend(), [&target](const auto& search) {
        return search.second.target == target;
    });
}

std::vector<std::uint16_t> SdClient::GetAvailableInstances(std::uint16_t service, std::uint16_t instance) const
{
    std::lock_guard<std::recursive_mutex> lock{search_mutex_};
    return FindAvailableInstances(SearchTarget{service, instance});
}

bool SdClient::IsMatchingSearch(const SearchTarget& target, std::uint16_t service, std::uint16_t instance) noexcept
{
    return (target.first == service) && ((target.second == kAnyInstance) || (target.second == instance));
}

std::vector<std::uint16_t> SdClient::FindAvailableInstances(const SearchTarget& target) const
{
    std::vector<std::uint16_t> instances{};
    for (const auto& entry : available_)
    {
        if (IsMatchingSearch(target, entry.first, entry.second))
        {
            instances.push_back(entry.second);
        }
    }
    return instances;
}

void SdClient::CallHandler(SearchId search_id)
{
    auto search = searches_.find(search_id);
    if ((search == searches_.end()) || search->second.handler.empty())
    {
        return;
    }
    SearchHandler handler{std::move(search->second.handler)};
    {
        const SearchHandlerScope scope{dispatch_mutex_, dispatching_thread_};
        handler(FindAvailableInstances(search->second.target));
    }
    search = searches_.find(search_id);
    if ((search != searches_.end()) && search->second.handler.empty())
    {
        search->second.handler = std::move(handler);
    }
}

void SdClient::RemoveUnsearchedAvailability()
{
    auto entry = available_.begin();
    while (entry != available_.end())
    {
        const bool searched = std::any_of(searches_.cbegin(), searches_.cend(), [&entry](const auto& search) {
            return IsMatchingSearch(search.second.target, entry->first, entry->second);
        });
        entry = searched ? std::next(entry) : available_.erase(entry);
    }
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
    return SendIfConnected(message);
}

bool SdClient::Unsubscribe(std::uint16_t service, std::uint16_t instance, std::uint16_t eventgroup)
{
    protocol::Message message{};
    message.opcode = protocol::Opcode::kUnsubscribe;
    message.service = service;
    message.instance = instance;
    message.eventgroup = eventgroup;
    return SendIfConnected(message);
}

bool SdClient::OfferService(std::uint16_t service, std::uint16_t instance, std::uint8_t major, std::uint32_t minor)
{
    protocol::Message message{};
    message.opcode = protocol::Opcode::kOfferService;
    message.service = service;
    message.instance = instance;
    message.major = major;
    message.minor = minor;
    return SendIfConnected(message);
}

bool SdClient::StopOfferService(std::uint16_t service, std::uint16_t instance)
{
    protocol::Message message{};
    message.opcode = protocol::Opcode::kStopOfferService;
    message.service = service;
    message.instance = instance;
    return SendIfConnected(message);
}

bool SdClient::Send(const protocol::Message& message)
{
    std::lock_guard<std::recursive_mutex> lock{state_mutex_};
    if (!IsConnected())
    {
        return false;
    }
    const auto buffer = protocol::Encode(message);
    if (!buffer.has_value())
    {
        return false;
    }
    return connection_->Send(score::cpp::span<const std::uint8_t>{buffer->data(), buffer->size()}).has_value();
}

void SdClient::OnNotify(score::cpp::span<const std::uint8_t> data)
{
    const auto message = protocol::Decode(data);
    if (!message.has_value())
    {
        return;
    }
    switch (message->opcode)
    {
        case protocol::Opcode::kAvailability:
            OnAvailability(message->service, message->instance, message->flag != 0U);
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

void SdClient::OnAvailability(std::uint16_t service, std::uint16_t instance, bool available)
{
    if (instance == kAnyInstance)
    {
        return;
    }
    std::lock_guard<std::recursive_mutex> lock{search_mutex_};
    bool changed{false};
    if (available)
    {
        const bool searched =
            std::any_of(searches_.cbegin(), searches_.cend(), [service, instance](const auto& search) {
                return IsMatchingSearch(search.second.target, service, instance);
            });
        changed = searched && available_.emplace(service, instance).second;
    }
    else
    {
        changed = available_.erase({service, instance}) != 0U;
    }
    if (!changed)
    {
        return;
    }
    // Snapshot IDs before dispatch because handlers may re-enter and mutate searches_.
    std::vector<SearchId> matching_searches{};
    for (const auto& search : searches_)
    {
        if (IsMatchingSearch(search.second.target, service, instance))
        {
            matching_searches.push_back(search.first);
        }
    }
    for (const auto search_id : matching_searches)
    {
        CallHandler(search_id);
    }
}

}  // namespace score::someip_sd
