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

// Test helper for the integration tests of the SD daemon on top of the routing module. It plays both sides of the SD
// daemon: a local client that talks the SD control protocol, and a remote SOME/IP-SD node that talks real SOME/IP-SD
// over UDP. The effect on the routing module is observed from the outside through LoLa, like in routing_probe.

#include "score/someip/routing_module/lola_mapping/lola_mapping.h"
#include "score/someip/sd_control_protocol/sd_control_protocol.h"

#include "score/filesystem/path.h"
#include "score/message_passing/client_factory.h"
#include "score/mw/com/runtime.h"
#include "score/mw/com/runtime_configuration.h"
#include "score/mw/com/types.h"

#include <arpa/inet.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <iostream>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace
{
namespace control = score::someip::sd_control_protocol;
namespace com = score::mw::com;
using score::message_passing::IClientConnection;
using score::someip::routing_module::EventSample;
using namespace std::chrono_literals;

constexpr std::uint16_t kService{0x1234U};
constexpr std::uint16_t kInstance{1U};
constexpr std::uint16_t kEvent{0x8001U};
constexpr std::uint16_t kEventgroup{0x4465U};
constexpr std::uint8_t kMajor{1U};
constexpr std::uint32_t kMinor{0U};

// The SD port and the UDP port of the service instance are configured in sd_daemon_config.json.
constexpr auto kDaemonIp{"127.0.0.1"};
constexpr std::uint16_t kSdPort{30491U};
constexpr std::uint16_t kDaemonEventPort{32000U};
// The remote node uses another loopback address, so that the SD daemon does not drop its SD messages as its own.
constexpr auto kRemoteIp{"127.0.0.2"};
constexpr std::array<std::uint8_t, 4U> kRemoteIpBytes{127U, 0U, 0U, 2U};
constexpr std::uint16_t kRemoteEventPort{32001U};

constexpr std::uint8_t kEntryOfferService{0x01U};
constexpr std::uint8_t kEntrySubscribeEventgroup{0x06U};
constexpr std::uint8_t kEntrySubscribeEventgroupAck{0x07U};
constexpr std::uint32_t kTtl{30U};
constexpr std::uint32_t kTtlStop{0U};

void Require(const bool condition, const char* const message)
{
    if (!condition)
    {
        throw std::runtime_error{message};
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// UDP
// ---------------------------------------------------------------------------------------------------------------------

sockaddr_in Address(const char* const ip, const std::uint16_t port)
{
    sockaddr_in address{};
    address.sin_family = AF_INET;
    Require(::inet_pton(AF_INET, ip, &address.sin_addr) == 1, "invalid IPv4 address");
    address.sin_port = htons(port);
    return address;
}

class UdpSocket
{
  public:
    UdpSocket(const char* const ip, const std::uint16_t port) : socket_{::socket(AF_INET, SOCK_DGRAM, 0)}
    {
        Require(socket_ >= 0, "creating UDP socket failed");
        const auto address = Address(ip, port);
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): POSIX socket APIs take sockaddr.
        Require(::bind(socket_, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0,
                "binding UDP socket failed");
    }
    ~UdpSocket()
    {
        static_cast<void>(::close(socket_));
    }
    UdpSocket(const UdpSocket&) = delete;
    UdpSocket& operator=(const UdpSocket&) = delete;
    UdpSocket(UdpSocket&&) = delete;
    UdpSocket& operator=(UdpSocket&&) = delete;

    void SendTo(const char* const ip, const std::uint16_t port, const std::vector<std::uint8_t>& bytes) const
    {
        const auto destination = Address(ip, port);
        Require(::sendto(socket_,
                         bytes.data(),
                         bytes.size(),
                         0,
                         // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): POSIX socket APIs.
                         reinterpret_cast<const sockaddr*>(&destination),
                         sizeof(destination)) == static_cast<ssize_t>(bytes.size()),
                "sending UDP datagram failed");
    }

    std::optional<std::vector<std::uint8_t>> Receive(const std::chrono::milliseconds timeout) const
    {
        pollfd descriptor{socket_, POLLIN, 0};
        if (::poll(&descriptor, 1, static_cast<int>(timeout.count())) <= 0)
        {
            return std::nullopt;
        }
        std::array<std::uint8_t, 1500U> buffer{};
        const auto size = ::recv(socket_, buffer.data(), buffer.size(), 0);
        Require(size >= 0, "receiving UDP datagram failed");
        return std::vector<std::uint8_t>(buffer.begin(), std::next(buffer.begin(), size));
    }

  private:
    int socket_;
};

// ---------------------------------------------------------------------------------------------------------------------
// SOME/IP-SD messages, built and parsed by hand so that the test does not share code with the SD daemon.
// ---------------------------------------------------------------------------------------------------------------------

void Append16(std::vector<std::uint8_t>& bytes, const std::uint16_t value)
{
    bytes.push_back(static_cast<std::uint8_t>(value >> 8U));
    bytes.push_back(static_cast<std::uint8_t>(value));
}

void Append32(std::vector<std::uint8_t>& bytes, const std::uint32_t value)
{
    Append16(bytes, static_cast<std::uint16_t>(value >> 16U));
    Append16(bytes, static_cast<std::uint16_t>(value));
}

std::vector<std::uint8_t> UdpEndpointOption()
{
    std::vector<std::uint8_t> option{};
    Append16(option, 9U);     // length without the length and the flag
    option.push_back(0x04U);  // IPv4 endpoint
    option.push_back(0x00U);  // flags
    option.insert(option.end(), kRemoteIpBytes.cbegin(), kRemoteIpBytes.cend());
    option.push_back(0x00U);  // reserved
    option.push_back(0x11U);  // UDP
    Append16(option, kRemoteEventPort);
    return option;
}

std::vector<std::uint8_t> OfferEntry(const std::uint32_t ttl)
{
    std::vector<std::uint8_t> entry{kEntryOfferService, 0U, 0U, 0x10U};  // one option in the first run, index 0
    Append16(entry, kService);
    Append16(entry, kInstance);
    entry.push_back(kMajor);
    entry.push_back(static_cast<std::uint8_t>(ttl >> 16U));
    entry.push_back(static_cast<std::uint8_t>(ttl >> 8U));
    entry.push_back(static_cast<std::uint8_t>(ttl));
    Append32(entry, kMinor);
    return entry;
}

std::vector<std::uint8_t> SubscribeAckEntry(const std::uint16_t eventgroup, const std::uint32_t ttl)
{
    std::vector<std::uint8_t> entry{kEntrySubscribeEventgroupAck, 0U, 0U, 0U};
    Append16(entry, kService);
    Append16(entry, kInstance);
    entry.push_back(kMajor);
    entry.push_back(static_cast<std::uint8_t>(ttl >> 16U));
    entry.push_back(static_cast<std::uint8_t>(ttl >> 8U));
    entry.push_back(static_cast<std::uint8_t>(ttl));
    Append16(entry, 0U);  // reserved and counter
    Append16(entry, eventgroup);
    return entry;
}

std::vector<std::uint8_t> SdDatagram(const std::uint16_t session,
                                     const std::vector<std::uint8_t>& entry,
                                     const std::vector<std::uint8_t>& options)
{
    std::vector<std::uint8_t> payload{0xC0U, 0U, 0U, 0U};  // reboot and unicast flags, reserved
    Append32(payload, static_cast<std::uint32_t>(entry.size()));
    payload.insert(payload.end(), entry.cbegin(), entry.cend());
    Append32(payload, static_cast<std::uint32_t>(options.size()));
    payload.insert(payload.end(), options.cbegin(), options.cend());

    std::vector<std::uint8_t> datagram{0xFFU, 0xFFU, 0x81U, 0x00U};  // service id and method id of SOME/IP-SD
    Append32(datagram, static_cast<std::uint32_t>(payload.size() + 8U));
    Append16(datagram, 0U);  // client id
    Append16(datagram, session);
    datagram.insert(datagram.end(), {0x01U, 0x01U, 0x02U, 0x00U});  // versions, notification, no error
    datagram.insert(datagram.end(), payload.cbegin(), payload.cend());
    return datagram;
}

struct ReceivedEntry
{
    std::uint8_t type;
    std::uint16_t service;
    std::uint16_t instance;
    std::uint32_t ttl;
    std::uint16_t eventgroup;
};

std::vector<ReceivedEntry> ParseEntries(const std::vector<std::uint8_t>& datagram)
{
    constexpr std::size_t kEntriesOffset{24U};
    constexpr std::size_t kEntrySize{16U};
    std::vector<ReceivedEntry> entries{};
    if ((datagram.size() < kEntriesOffset) || (datagram.at(0U) != 0xFFU) || (datagram.at(1U) != 0xFFU) ||
        (datagram.at(2U) != 0x81U))
    {
        return entries;
    }
    const std::size_t entries_length = (static_cast<std::size_t>(datagram.at(20U)) << 24U) |
                                       (static_cast<std::size_t>(datagram.at(21U)) << 16U) |
                                       (static_cast<std::size_t>(datagram.at(22U)) << 8U) | datagram.at(23U);
    for (std::size_t offset = kEntriesOffset;
         (offset + kEntrySize <= datagram.size()) && (offset < kEntriesOffset + entries_length);
         offset += kEntrySize)
    {
        const auto at = [&datagram, offset](const std::size_t index) {
            return static_cast<std::uint32_t>(datagram.at(offset + index));
        };
        entries.push_back(ReceivedEntry{static_cast<std::uint8_t>(at(0U)),
                                        static_cast<std::uint16_t>((at(4U) << 8U) | at(5U)),
                                        static_cast<std::uint16_t>((at(6U) << 8U) | at(7U)),
                                        (at(9U) << 16U) | (at(10U) << 8U) | at(11U),
                                        static_cast<std::uint16_t>((at(14U) << 8U) | at(15U))});
    }
    return entries;
}

/// The remote SOME/IP-SD node: offers the service instance to the SD daemon and answers its subscriptions.
class RemoteNode
{
  public:
    RemoteNode() : sd_socket_{kRemoteIp, kSdPort}, event_socket_{kRemoteIp, kRemoteEventPort} {}

    void Offer(const std::uint32_t ttl)
    {
        sd_socket_.SendTo(kDaemonIp, kSdPort, SdDatagram(++session_, OfferEntry(ttl), UdpEndpointOption()));
    }

    /// Waits for a subscription to the eventgroup of the service instance, which the SD daemon sends to this node.
    bool WaitForSubscription(const std::uint16_t eventgroup, const std::chrono::milliseconds timeout)
    {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        while (std::chrono::steady_clock::now() < deadline)
        {
            const auto datagram = sd_socket_.Receive(100ms);
            if (!datagram.has_value())
            {
                continue;
            }
            for (const auto& entry : ParseEntries(datagram.value()))
            {
                if ((entry.type == kEntrySubscribeEventgroup) && (entry.service == kService) &&
                    (entry.instance == kInstance) && (entry.eventgroup == eventgroup) && (entry.ttl != 0U))
                {
                    return true;
                }
            }
        }
        return false;
    }

    void AcknowledgeSubscription(const std::uint16_t eventgroup)
    {
        sd_socket_.SendTo(kDaemonIp, kSdPort, SdDatagram(++session_, SubscribeAckEntry(eventgroup, kTtl), {}));
    }

    void Notify(const std::uint16_t session, const std::vector<std::uint8_t>& payload) const
    {
        const auto length = static_cast<std::uint32_t>(payload.size() + 8U);
        std::vector<std::uint8_t> bytes{};
        Append16(bytes, kService);
        Append16(bytes, kEvent);
        Append32(bytes, length);
        Append16(bytes, 0U);
        Append16(bytes, session);
        bytes.insert(bytes.end(), {1U, 3U, 2U, 0U});  // protocol version, interface version 3, notification, no error
        bytes.insert(bytes.end(), payload.cbegin(), payload.cend());
        event_socket_.SendTo(kDaemonIp, kDaemonEventPort, bytes);
    }

  private:
    UdpSocket sd_socket_;
    UdpSocket event_socket_;
    std::uint16_t session_{0U};
};

// ---------------------------------------------------------------------------------------------------------------------
// Local client of the SD daemon
// ---------------------------------------------------------------------------------------------------------------------

class SdControlClient
{
  public:
    SdControlClient()
    {
        const score::message_passing::ServiceProtocolConfig config{
            control::kServiceIdentifier, control::kMessageSize, control::kMessageSize, control::kMessageSize};
        connection_ =
            factory_.Create(config, score::message_passing::IClientFactory::ClientConfig{0U, 8U, false, false, false});
        Require(connection_ != nullptr, "creating SD control client failed");
        connection_->Start([](const IClientConnection::State) noexcept {},
                           [this](const score::cpp::span<const std::uint8_t> data) noexcept {
                               OnNotify(data);
                           });
        const auto deadline = std::chrono::steady_clock::now() + 10s;
        while ((connection_->GetState() != IClientConnection::State::kReady) &&
               (std::chrono::steady_clock::now() < deadline))
        {
            std::this_thread::sleep_for(10ms);
        }
        Require(connection_->GetState() == IClientConnection::State::kReady, "SD daemon not reachable");

        control::Message registration{};
        registration.opcode = control::Opcode::kRegister;
        const auto request = control::Encode(registration);
        Require(request.has_value(), "encoding register request failed");
        std::array<std::uint8_t, control::kMessageSize> reply_buffer{};
        const auto reply = connection_->SendWaitReply(
            score::cpp::span<const std::uint8_t>{request.value().data(), request.value().size()}, reply_buffer);
        Require(reply.has_value(), "registering at the SD daemon failed");
        const auto decoded = control::Decode(reply.value());
        Require(decoded.has_value() && (decoded.value().opcode == control::Opcode::kRegister),
                "invalid register reply");
        client_id_ = decoded.value().client_id;
    }

    ~SdControlClient()
    {
        connection_->Stop();
        const auto deadline = std::chrono::steady_clock::now() + 2s;
        while ((connection_->GetState() != IClientConnection::State::kStopped) &&
               (std::chrono::steady_clock::now() < deadline))
        {
            std::this_thread::sleep_for(10ms);
        }
    }
    SdControlClient(const SdControlClient&) = delete;
    SdControlClient& operator=(const SdControlClient&) = delete;
    SdControlClient(SdControlClient&&) = delete;
    SdControlClient& operator=(SdControlClient&&) = delete;

    std::uint16_t ClientId() const
    {
        return client_id_;
    }

    void Send(const control::Opcode opcode, const std::uint16_t eventgroup = 0U)
    {
        control::Message message{};
        message.opcode = opcode;
        message.service = kService;
        message.instance = kInstance;
        message.major = kMajor;
        message.minor = kMinor;
        message.eventgroup = eventgroup;
        message.client_id = client_id_;
        const auto encoded = control::Encode(message);
        Require(encoded.has_value(), "encoding SD control message failed");
        Require(connection_->Send(score::cpp::span<const std::uint8_t>{encoded.value().data(), encoded.value().size()})
                    .has_value(),
                "sending SD control message failed");
    }

    /// Waits for a notification of the SD daemon; notifications of other kinds are skipped.
    bool WaitForNotification(const control::Opcode opcode,
                             const std::uint8_t flag,
                             const std::chrono::milliseconds timeout)
    {
        std::unique_lock<std::mutex> lock{mutex_};
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        while (true)
        {
            while (!notifications_.empty())
            {
                const auto notification = notifications_.front();
                notifications_.pop_front();
                if ((notification.opcode == opcode) && (notification.flag == flag))
                {
                    return true;
                }
            }
            if (changed_.wait_until(lock, deadline) == std::cv_status::timeout)
            {
                return false;
            }
        }
    }

  private:
    void OnNotify(const score::cpp::span<const std::uint8_t> data)
    {
        const auto decoded = control::Decode(data);
        if (!decoded.has_value())
        {
            return;
        }
        {
            std::lock_guard<std::mutex> lock{mutex_};
            notifications_.push_back(decoded.value());
        }
        changed_.notify_all();
    }

    score::message_passing::ClientFactory factory_{};
    score::cpp::pmr::unique_ptr<IClientConnection> connection_{};
    std::uint16_t client_id_{0U};
    std::mutex mutex_{};
    std::condition_variable changed_{};
    std::deque<control::Message> notifications_{};
};

// ---------------------------------------------------------------------------------------------------------------------
// Observation of the routing module through LoLa
// ---------------------------------------------------------------------------------------------------------------------

bool IsOffered()
{
    const auto specifier = com::InstanceSpecifier::Create("someip/1234/0001");
    Require(specifier.has_value(), "invalid instance specifier");
    const auto handles = com::GenericProxy::FindService(specifier.value());
    Require(handles.has_value(), "finding LoLa service failed");
    return !handles.value().empty();
}

bool WaitForOffer(const bool offered, const std::chrono::milliseconds timeout)
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (IsOffered() == offered)
        {
            return true;
        }
        std::this_thread::sleep_for(10ms);
    }
    return IsOffered() == offered;
}

class Subscriber
{
  public:
    Subscriber() = default;
    Subscriber(const Subscriber&) = delete;
    Subscriber& operator=(const Subscriber&) = delete;
    Subscriber(Subscriber&&) = delete;
    Subscriber& operator=(Subscriber&&) = delete;

    ~Subscriber()
    {
        if (event_ != nullptr)
        {
            event_->Unsubscribe();
        }
    }

    void Connect()
    {
        const auto specifier = com::InstanceSpecifier::Create("someip/1234/0001");
        Require(specifier.has_value(), "invalid instance specifier");
        auto handles = com::GenericProxy::FindService(specifier.value());
        Require(handles.has_value() && (!handles.value().empty()), "LoLa service not offered");
        auto proxy = com::GenericProxy::Create(handles.value().front());
        Require(proxy.has_value(), "creating LoLa proxy failed");
        proxy_.emplace(std::move(proxy).value());
        auto found = proxy_->GetEvents().find("event_8001");
        Require(found != proxy_->GetEvents().end(), "LoLa event missing");
        event_ = &found->second;
        Require(event_->Subscribe(4U).has_value(), "subscribing to LoLa event failed");
    }

    std::vector<EventSample> Receive()
    {
        std::vector<EventSample> samples{};
        const auto result = event_->GetNewSamples(
            [&samples](com::SamplePtr<void> sample) noexcept {
                samples.push_back(*static_cast<const EventSample*>(sample.Get()));
            },
            4U);
        Require(result.has_value(), "receiving LoLa sample failed");
        return samples;
    }

  private:
    std::optional<com::GenericProxy> proxy_{};
    com::GenericProxyEvent* event_{nullptr};
};

/// Sends the notification until it arrives in LoLa, as the route may not be active yet.
bool NotificationArrives(const RemoteNode& remote,
                         Subscriber& subscriber,
                         const std::uint16_t session,
                         const std::vector<std::uint8_t>& payload,
                         const std::chrono::milliseconds timeout)
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline)
    {
        remote.Notify(session, payload);
        std::this_thread::sleep_for(100ms);
        for (const auto& sample : subscriber.Receive())
        {
            Require(sample.size == payload.size() && sample.session == session &&
                        std::equal(payload.cbegin(), payload.cend(), sample.payload.cbegin()),
                    "LoLa sample differs from the notification");
            return true;
        }
    }
    return false;
}

bool NoNotificationArrives(const RemoteNode& remote,
                           Subscriber& subscriber,
                           const std::uint16_t session,
                           const std::vector<std::uint8_t>& payload)
{
    remote.Notify(session, payload);
    std::this_thread::sleep_for(500ms);
    return subscriber.Receive().empty();
}

// ---------------------------------------------------------------------------------------------------------------------
// Scenarios
// ---------------------------------------------------------------------------------------------------------------------

/// Repeats the offer of the remote node until the condition holds, as the SD daemon may still be starting.
void OfferUntil(RemoteNode& remote, const std::function<bool()>& condition, const char* const failure)
{
    const auto deadline = std::chrono::steady_clock::now() + 15s;
    while (std::chrono::steady_clock::now() < deadline)
    {
        remote.Offer(kTtl);
        const auto check_until = std::chrono::steady_clock::now() + 500ms;
        while (std::chrono::steady_clock::now() < check_until)
        {
            if (condition())
            {
                return;
            }
            std::this_thread::sleep_for(20ms);
        }
    }
    throw std::runtime_error{failure};
}

/// A remote offer is forwarded to the routing module, which offers the service in LoLa until the offer is stopped.
void RunRemoteOffer()
{
    RemoteNode remote{};
    Require(!IsOffered(), "service offered before the remote offer");

    OfferUntil(
        remote,
        []() {
            return IsOffered();
        },
        "remote offer did not reach the routing module");

    remote.Offer(kTtlStop);
    Require(WaitForOffer(false, 5s), "stopped remote offer was not removed from the routing module");
}

/// A local client subscribes to an event of a remote service: the subscription is acknowledged by the remote node and
/// notifications of the remote node reach the client through the routing module.
void RunSubscription()
{
    RemoteNode remote{};
    SdControlClient client{};
    client.Send(control::Opcode::kRequestService);

    OfferUntil(
        remote,
        [&client]() {
            return client.WaitForNotification(control::Opcode::kAvailability, 1U, 1ms);
        },
        "client was not notified of the available service");
    Require(WaitForOffer(true, 5s), "remote offer did not reach the routing module");
    Subscriber subscriber{};
    subscriber.Connect();

    client.Send(control::Opcode::kSubscribe, kEventgroup);
    Require(remote.WaitForSubscription(kEventgroup, 5s), "remote node did not receive the subscription");
    remote.AcknowledgeSubscription(kEventgroup);
    Require(client.WaitForNotification(control::Opcode::kSubscriptionState, 1U, 5s),
            "client was not notified of the acknowledged subscription");

    const std::vector<std::uint8_t> payload{0xAAU, 0xBBU, 0xCCU};
    Require(NotificationArrives(remote, subscriber, 0x42U, payload, 5s),
            "notification of the remote node did not reach LoLa");

    client.Send(control::Opcode::kUnsubscribe, kEventgroup);
    std::this_thread::sleep_for(500ms);
    Require(NoNotificationArrives(remote, subscriber, 0x43U, payload),
            "notification was delivered after the client unsubscribed");
}

/// Two local clients subscribe to the same event: the routing module keeps delivering notifications until the last of
/// them has unsubscribed.
void RunTwoSubscribers()
{
    RemoteNode remote{};
    SdControlClient first{};
    SdControlClient second{};
    first.Send(control::Opcode::kRequestService);
    second.Send(control::Opcode::kRequestService);

    OfferUntil(
        remote,
        [&first]() {
            return first.WaitForNotification(control::Opcode::kAvailability, 1U, 1ms);
        },
        "client was not notified of the available service");
    Require(second.WaitForNotification(control::Opcode::kAvailability, 1U, 5s),
            "second client was not notified of the available service");
    Require(WaitForOffer(true, 5s), "remote offer did not reach the routing module");
    Subscriber subscriber{};
    subscriber.Connect();

    first.Send(control::Opcode::kSubscribe, kEventgroup);
    Require(remote.WaitForSubscription(kEventgroup, 5s), "remote node did not receive the subscription");
    remote.AcknowledgeSubscription(kEventgroup);
    Require(first.WaitForNotification(control::Opcode::kSubscriptionState, 1U, 5s),
            "first client was not notified of the acknowledged subscription");
    second.Send(control::Opcode::kSubscribe, kEventgroup);
    Require(second.WaitForNotification(control::Opcode::kSubscriptionState, 1U, 5s) ||
                (remote.WaitForSubscription(kEventgroup, 1s) && (remote.AcknowledgeSubscription(kEventgroup), true) &&
                 second.WaitForNotification(control::Opcode::kSubscriptionState, 1U, 5s)),
            "second client was not notified of the acknowledged subscription");

    const std::vector<std::uint8_t> payload{0xAAU, 0xBBU, 0xCCU};
    Require(NotificationArrives(remote, subscriber, 0x42U, payload, 5s),
            "notification of the remote node did not reach LoLa");

    first.Send(control::Opcode::kUnsubscribe, kEventgroup);
    std::this_thread::sleep_for(500ms);
    Require(NotificationArrives(remote, subscriber, 0x43U, payload, 5s),
            "notification was not delivered although a client is still subscribed");

    second.Send(control::Opcode::kUnsubscribe, kEventgroup);
    std::this_thread::sleep_for(500ms);
    Require(NoNotificationArrives(remote, subscriber, 0x44U, payload),
            "notification was delivered after the last client unsubscribed");
}

void Run(const std::string_view scenario)
{
    com::runtime::InitializeRuntime(
        com::runtime::RuntimeConfiguration{score::filesystem::Path{"/opt/someip_routing/etc/mw_com_config.json"}});
    if (scenario == "remote-offer")
    {
        RunRemoteOffer();
    }
    else if (scenario == "subscription")
    {
        RunSubscription();
    }
    else if (scenario == "two-subscribers")
    {
        RunTwoSubscribers();
    }
    else
    {
        throw std::runtime_error{"unknown SD daemon scenario"};
    }
}
}  // namespace

int main(const int argc, char* argv[])
{
    try
    {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): argv is the C entry-point argument array.
        Run((argc > 1) ? std::string_view{argv[1]} : std::string_view{"remote-offer"});
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
