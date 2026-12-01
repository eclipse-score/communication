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
#include "score/someip/sd_daemon/sd_facade/sd_facade.h"

#include "score/mw/log/logging.h"

#include "message/MessageBuilder.h"
#include "message/MessageComposer.h"
#include "message/MessageConstant.h"
#include "message/MessageSD.h"
#include "runtime/ApplicationConstant.h"

#include <algorithm>
#include <cerrno>
#include <iterator>
#include <optional>
#include <utility>
#include <variant>

namespace score::someip::sd_daemon
{
namespace
{

using score::message_passing::IServerConnection;
using score::message_passing::UserData;
using sd_control_protocol::Opcode;

constexpr auto kLogContext{"SDFC"};

/// First client id; ids below are left to lg-someip's own application ids.
constexpr std::uint16_t kFirstClientId{0x0101U};
constexpr std::uint8_t kSubscribeMessageFlags{0xC0U};

const score::message_passing::ServiceProtocolConfig kProtocolConfig{sd_control_protocol::kServiceIdentifier,
                                                                    sd_control_protocol::kMessageSize,
                                                                    sd_control_protocol::kMessageSize,
                                                                    sd_control_protocol::kMessageSize};
const score::message_passing::IServerFactory::ServerConfig kServerConfig{64U, 8U, 64U};

std::optional<std::uint16_t> ClientIdOf(IServerConnection& connection) noexcept
{
    const auto* const client_id = std::get_if<std::uintptr_t>(&connection.GetUserData());
    if (client_id == nullptr)
    {
        return std::nullopt;
    }
    return static_cast<std::uint16_t>(*client_id);
}

std::shared_ptr<lgsomeip::MessageSD> CreateInternalMessage(const std::uint16_t client_id,
                                                           lgsomeip::SDEntry& entry,
                                                           const bool subscription)
{
    auto message = lgsomeip::MessageBuilder::create<lgsomeip::SOMEIPSD>();
    // lg-someip identifies the local application by the client part of the request id.
    message->set_request_id(static_cast<std::uint32_t>(client_id) << 16U);
    if (subscription)
    {
        message->set_flag(kSubscribeMessageFlags);
        entry.set_flag(0x00U);
    }
    static_cast<void>(lgsomeip::MessageComposer::add_entry(message, &entry, nullptr));
    return message;
}

}  // namespace

SdFacade::SdFacade(score::message_passing::IServerFactory& server_factory,
                   IServiceManager& service_manager,
                   IMessageLoop& message_loop) noexcept
    : server_factory_{server_factory},
      service_manager_{service_manager},
      message_loop_{message_loop},
      next_client_id_{kFirstClientId}
{
    // The state machine calls the handler synchronously; posting it again avoids re-entering the state machine.
    message_loop_.SetInternalMessageHandler([this](std::uint16_t client_id, std::vector<std::uint8_t> message) {
        message_loop_.Post([this, client_id, message = std::move(message)]() mutable {
            HandleServiceManagerMessage(client_id, std::move(message));
        });
    });
}

SdFacade::~SdFacade() noexcept
{
    Stop();
    message_loop_.SetInternalMessageHandler(nullptr);
}

score::cpp::expected_blank<score::os::Error> SdFacade::Start() noexcept
{
    server_ = server_factory_.Create(kProtocolConfig, kServerConfig);
    if (server_ == nullptr)
    {
        score::mw::log::LogError(kLogContext) << "Creating the SD control server failed";
        return score::cpp::make_unexpected(score::os::Error::createFromErrno(ENOMEM));
    }
    auto result = server_->StartListening(
        [this](IServerConnection& connection) {
            return OnConnect(connection);
        },
        [this](IServerConnection& connection) {
            OnDisconnect(connection);
        },
        [this](IServerConnection& connection, const score::cpp::span<const std::uint8_t> data) {
            return OnMessage(connection, data);
        },
        [this](IServerConnection& connection, const score::cpp::span<const std::uint8_t> data) {
            return OnRequest(connection, data);
        });
    if (!result.has_value())
    {
        score::mw::log::LogError(kLogContext) << "Listening for SD clients failed:" << result.error().ToString();
        server_.reset();
    }
    return result;
}

void SdFacade::Stop() noexcept
{
    if (server_ != nullptr)
    {
        server_->StopListening();
        server_.reset();
    }
}

score::cpp::expected<UserData, score::os::Error> SdFacade::OnConnect(IServerConnection& connection) noexcept
{
    const std::uint16_t client_id = next_client_id_.fetch_add(1U);
    {
        std::lock_guard<std::mutex> lock{connections_mutex_};
        connections_[client_id] = &connection;
    }
    score::mw::log::LogInfo(kLogContext) << "Client" << client_id << "connected, pid"
                                         << connection.GetClientIdentity().pid;
    return UserData{std::in_place_type<std::uintptr_t>, client_id};
}

void SdFacade::OnDisconnect(IServerConnection& connection) noexcept
{
    const auto client_id = ClientIdOf(connection);
    if (!client_id.has_value())
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock{connections_mutex_};
        static_cast<void>(connections_.erase(client_id.value()));
    }
    message_loop_.Post([this, id = client_id.value()]() {
        HandleClientDisconnect(id);
    });
}

score::cpp::expected_blank<score::os::Error> SdFacade::OnMessage(
    IServerConnection& connection,
    const score::cpp::span<const std::uint8_t> data) noexcept
{
    const auto client_id = ClientIdOf(connection);
    const auto message = sd_control_protocol::Decode(data);
    if ((!client_id.has_value()) || (!message.has_value()))
    {
        score::mw::log::LogWarn(kLogContext) << "Invalid client message dropped";
        return {};
    }
    message_loop_.Post([this, id = client_id.value(), decoded = message.value()]() {
        HandleClientMessage(id, decoded);
    });
    return {};
}

score::cpp::expected_blank<score::os::Error> SdFacade::OnRequest(
    IServerConnection& connection,
    const score::cpp::span<const std::uint8_t> data) noexcept
{
    const auto client_id = ClientIdOf(connection);
    const auto message = sd_control_protocol::Decode(data);
    if ((!client_id.has_value()) || (!message.has_value()) || (message.value().opcode != Opcode::kRegister))
    {
        score::mw::log::LogWarn(kLogContext) << "Invalid client request rejected";
        return score::cpp::make_unexpected(score::os::Error::createFromErrno(EINVAL));
    }
    sd_control_protocol::Message reply{};
    reply.opcode = Opcode::kRegister;
    reply.client_id = client_id.value();
    const auto buffer = sd_control_protocol::Encode(reply);
    if (!buffer.has_value())
    {
        return score::cpp::make_unexpected(score::os::Error::createFromErrno(EINVAL));
    }
    return connection.Reply(score::cpp::span<const std::uint8_t>{buffer.value().data(), buffer.value().size()});
}

void SdFacade::HandleClientMessage(const std::uint16_t client_id, const sd_control_protocol::Message& message) noexcept
{
    if ((!sd_control_protocol::IsClientOpcode(message.opcode)) || (message.opcode == Opcode::kRegister))
    {
        score::mw::log::LogWarn(kLogContext) << "Unexpected opcode" << static_cast<std::uint32_t>(message.opcode)
                                             << "from client" << client_id << "dropped";
        return;
    }
    auto& client = clients_[client_id];
    const ServiceKey key{message.service, message.instance};
    auto& subscriptions = client.subscriptions;
    const auto same_eventgroup = [&message](const Subscription& subscription) {
        return (subscription.service == message.service) && (subscription.instance == message.instance) &&
               (subscription.eventgroup == message.eventgroup);
    };
    const auto same_instance = [&message](const Subscription& subscription) {
        return (subscription.service == message.service) && (subscription.instance == message.instance);
    };

    score::mw::log::LogInfo(kLogContext) << "Client" << client_id << "opcode"
                                         << static_cast<std::uint32_t>(message.opcode) << "service" << message.service
                                         << "instance" << message.instance << "eventgroup" << message.eventgroup;

    switch (message.opcode)
    {
        case Opcode::kRequestService:
            SendFindService(client_id, message, lgsomeip::SOMEIP_DEFAULT_TTL_ON);
            break;
        case Opcode::kReleaseService:
            for (const auto& subscription : subscriptions)
            {
                if (same_instance(subscription) && subscription.sent)
                {
                    SendSubscribe(client_id, subscription, lgsomeip::SOMEIP_DEFAULT_TTL_OFF);
                }
            }
            subscriptions.erase(std::remove_if(subscriptions.begin(), subscriptions.end(), same_instance),
                                subscriptions.end());
            static_cast<void>(client.available.erase(key));
            SendFindService(client_id, message, lgsomeip::SOMEIP_DEFAULT_TTL_OFF);
            break;
        case Opcode::kSubscribe:
        {
            auto found = std::find_if(subscriptions.begin(), subscriptions.end(), same_eventgroup);
            if (found == subscriptions.end())
            {
                subscriptions.push_back(
                    Subscription{message.service, message.instance, message.eventgroup, message.major, false});
                found = std::prev(subscriptions.end());
            }
            // The state machine only accepts subscriptions of local clients to available service instances.
            if ((!found->sent) && (client.available.count(key) != 0U))
            {
                SendSubscribe(client_id, *found, lgsomeip::SOMEIP_DEFAULT_TTL_ON);
                found->sent = true;
            }
            break;
        }
        case Opcode::kUnsubscribe:
        {
            const auto found = std::find_if(subscriptions.begin(), subscriptions.end(), same_eventgroup);
            if (found != subscriptions.end())
            {
                if (found->sent)
                {
                    SendSubscribe(client_id, *found, lgsomeip::SOMEIP_DEFAULT_TTL_OFF);
                }
                static_cast<void>(subscriptions.erase(found));
            }
            break;
        }
        case Opcode::kOfferService:
            if (client.offered.count(key) == 0U)
            {
                const OfferedVersion version{message.major, message.minor};
                client.offered[key] = version;
                SendOfferService(client_id, key, version, lgsomeip::SOMEIP_DEFAULT_TTL_ON);
            }
            break;
        case Opcode::kStopOfferService:
        {
            const auto found = client.offered.find(key);
            if (found == client.offered.end())
            {
                score::mw::log::LogWarn(kLogContext) << "Client" << client_id << "stops an offer it did not make";
                break;
            }
            SendOfferService(client_id, key, found->second, lgsomeip::SOMEIP_DEFAULT_TTL_OFF);
            static_cast<void>(client.offered.erase(found));
            break;
        }
        case Opcode::kRegister:
        case Opcode::kAvailability:
        case Opcode::kSubscriptionState:
        default:
            break;
    }
}

void SdFacade::HandleServiceManagerMessage(const std::uint16_t client_id, std::vector<std::uint8_t> bytes) noexcept
{
    const auto found_client = clients_.find(client_id);
    if (found_client == clients_.end())
    {
        return;
    }
    auto& client = found_client->second;

    auto sd_message = lgsomeip::MessageBuilder::create<lgsomeip::SOMEIPSD>();
    if (!lgsomeip::MessageBuilder::build_message(*sd_message, bytes.data(), static_cast<std::uint32_t>(bytes.size())))
    {
        score::mw::log::LogWarn(kLogContext) << "Malformed SD message for client" << client_id << "dropped";
        return;
    }

    for (auto& entry : sd_message->entries())
    {
        const ServiceKey key{entry.get_service_id(), entry.get_instance_id()};
        const bool active = entry.get_ttl() != lgsomeip::SOMEIP_DEFAULT_TTL_OFF;
        switch (entry.get_type())
        {
            case lgsomeip::SOMEIP_SD_ENTRY::OFFERSERVICE::TYPEID:
                HandleOffer(client_id, client, entry);
                break;
            case lgsomeip::SOMEIP_SD_ENTRY::SUBSCRIBEACK::TYPEID:
            {
                sd_control_protocol::Message notification{};
                notification.opcode = Opcode::kSubscriptionState;
                notification.service = key.first;
                notification.instance = key.second;
                notification.major = entry.get_major_version();
                notification.eventgroup = entry.get_event_group_id();
                notification.flag = active ? 1U : 0U;
                Notify(client_id, notification);
                break;
            }
            case lgsomeip::SOMEIP_SD_ENTRY::SUBSCRIBE::TYPEID:
                // A remote consumer subscribes to a service instance offered by this client; acknowledged on its
                // behalf.
                if ((client.offered.count(key) != 0U) && active)
                {
                    SendSubscribeAck(
                        client_id, key, entry.get_event_group_id(), entry.get_major_version(), entry.get_ttl());
                }
                break;
            default:
                break;
        }
    }
}

void SdFacade::HandleOffer(const std::uint16_t client_id, ClientState& client, lgsomeip::SDEntry& entry) noexcept
{
    const ServiceKey key{entry.get_service_id(), entry.get_instance_id()};
    const bool available = entry.get_ttl() != lgsomeip::SOMEIP_DEFAULT_TTL_OFF;

    sd_control_protocol::Message notification{};
    notification.opcode = Opcode::kAvailability;
    notification.service = key.first;
    notification.instance = key.second;
    notification.major = entry.get_major_version();
    notification.minor = entry.get_minor_version();
    notification.flag = available ? 1U : 0U;
    Notify(client_id, notification);

    if (available)
    {
        static_cast<void>(client.available.insert(key));
    }
    else
    {
        static_cast<void>(client.available.erase(key));
    }
    for (auto& subscription : client.subscriptions)
    {
        if ((subscription.service != key.first) || (subscription.instance != key.second))
        {
            continue;
        }
        if (available && (!subscription.sent))
        {
            SendSubscribe(client_id, subscription, lgsomeip::SOMEIP_DEFAULT_TTL_ON);
            subscription.sent = true;
        }
        else if ((!available) && subscription.sent)
        {
            // Subscribed again on the next offer.
            subscription.sent = false;
            sd_control_protocol::Message lost{};
            lost.opcode = Opcode::kSubscriptionState;
            lost.service = subscription.service;
            lost.instance = subscription.instance;
            lost.major = subscription.major;
            lost.eventgroup = subscription.eventgroup;
            Notify(client_id, lost);
        }
        else
        {
            // Nothing changed for this subscription.
        }
    }
}

void SdFacade::HandleClientDisconnect(const std::uint16_t client_id) noexcept
{
    score::mw::log::LogInfo(kLogContext) << "Client" << client_id << "disconnected";
    const auto found = clients_.find(client_id);
    if (found != clients_.end())
    {
        // The state machine does not remove the routes of a disconnected provider, a stop offer does.
        for (const auto& offer : found->second.offered)
        {
            SendOfferService(client_id, offer.first, offer.second, lgsomeip::SOMEIP_DEFAULT_TTL_OFF);
        }
        static_cast<void>(clients_.erase(found));
    }
    if (!service_manager_.OnDisconnectedApplication(client_id))
    {
        score::mw::log::LogError(kLogContext) << "Removing the SD state of client" << client_id << "failed";
    }
}

void SdFacade::SendFindService(const std::uint16_t client_id,
                               const sd_control_protocol::Message& message,
                               const std::uint32_t ttl) noexcept
{
    lgsomeip::SDEntry entry{lgsomeip::SOMEIP_SD_ENTRY::FINDSERVICE::TYPEID};
    entry.set_service_id(message.service);
    entry.set_instance_id(message.instance);
    entry.set_major_version(message.major);
    entry.set_minor_version(message.minor);
    entry.set_ttl(ttl);
    if (!service_manager_.OnInternalMessage(CreateInternalMessage(client_id, entry, false)))
    {
        score::mw::log::LogError(kLogContext) << "Find service of client" << client_id << "failed";
    }
}

void SdFacade::SendSubscribe(const std::uint16_t client_id,
                             const Subscription& subscription,
                             const std::uint32_t ttl) noexcept
{
    lgsomeip::SDEntry entry{lgsomeip::SOMEIP_SD_ENTRY::SUBSCRIBE::TYPEID};
    entry.set_service_id(subscription.service);
    entry.set_instance_id(subscription.instance);
    entry.set_major_version(subscription.major);
    entry.set_event_group_id(subscription.eventgroup);
    entry.set_ttl(ttl);
    if (!service_manager_.OnInternalMessage(CreateInternalMessage(client_id, entry, true)))
    {
        score::mw::log::LogError(kLogContext) << "Subscription of client" << client_id << "failed";
    }
}

void SdFacade::SendOfferService(const std::uint16_t client_id,
                                const ServiceKey& key,
                                const OfferedVersion& version,
                                const std::uint32_t ttl) noexcept
{
    lgsomeip::SDEntry entry{lgsomeip::SOMEIP_SD_ENTRY::OFFERSERVICE::TYPEID};
    entry.set_service_id(key.first);
    entry.set_instance_id(key.second);
    entry.set_major_version(version.major);
    entry.set_minor_version(version.minor);
    entry.set_ttl(ttl);
    if (!service_manager_.OnInternalMessage(CreateInternalMessage(client_id, entry, false)))
    {
        score::mw::log::LogError(kLogContext) << "Offer of client" << client_id << "failed";
    }
}

void SdFacade::SendSubscribeAck(const std::uint16_t client_id,
                                const ServiceKey& key,
                                const std::uint16_t eventgroup,
                                const std::uint8_t major,
                                const std::uint32_t ttl) noexcept
{
    lgsomeip::SDEntry entry{lgsomeip::SOMEIP_SD_ENTRY::SUBSCRIBEACK::TYPEID};
    entry.set_service_id(key.first);
    entry.set_instance_id(key.second);
    entry.set_major_version(major);
    entry.set_event_group_id(eventgroup);
    entry.set_ttl(ttl);
    if (!service_manager_.OnInternalMessage(CreateInternalMessage(client_id, entry, true)))
    {
        score::mw::log::LogError(kLogContext) << "Subscription acknowledgement for client" << client_id << "failed";
    }
}

void SdFacade::Notify(const std::uint16_t client_id, const sd_control_protocol::Message& message) noexcept
{
    const auto buffer = sd_control_protocol::Encode(message);
    if (!buffer.has_value())
    {
        return;
    }
    std::lock_guard<std::mutex> lock{connections_mutex_};
    const auto found = connections_.find(client_id);
    if (found != connections_.end())
    {
        const auto sent =
            found->second->Notify(score::cpp::span<const std::uint8_t>{buffer.value().data(), buffer.value().size()});
        if (!sent.has_value())
        {
            score::mw::log::LogWarn(kLogContext) << "Notifying client" << client_id << "failed";
        }
    }
}

}  // namespace score::someip::sd_daemon
