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

#include "score/someip/routing_control_protocol/routing_control_protocol.h"
#include "score/someip/routing_module/lola_configuration/app_configuration_protocol.h"
#include "score/someip/routing_module/lola_configuration/lola_configuration.h"
#include "score/someip/routing_module/lola_mapping/lola_mapping.h"

#include "score/filesystem/path.h"
#include "score/message_passing/client_factory.h"
#include "score/mw/com/runtime.h"
#include "score/mw/com/runtime_configuration.h"
#include "score/mw/com/types.h"

#include <score/bit.hpp>

#include <arpa/inet.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include <csignal>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

// NOLINTNEXTLINE(readability-redundant-declaration): not declared by every C library.
extern char** environ;

namespace
{
namespace protocol = score::someip::routing_control_protocol;
namespace routing = score::someip::routing_module;
namespace com = score::mw::com;
using score::someip::routing_module::EventSample;
using namespace std::chrono_literals;

constexpr std::uint16_t kService{0x1234U};
constexpr std::uint16_t kInstance{1U};
constexpr std::uint16_t kEvent{0x8001U};
constexpr std::uint16_t kLocalPort{32000U};
constexpr std::uint16_t kSenderPort{32001U};
constexpr std::uint16_t kOtherPort{32002U};

void Require(const bool condition, const char* const message)
{
    if (!condition)
    {
        throw std::runtime_error{message};
    }
}

void SendCommand(score::message_passing::IClientConnection& connection, const protocol::Message& command)
{
    std::array<std::uint8_t, protocol::kMaxMessageSize> buffer{};
    const auto size = protocol::Encode(command, buffer);
    Require(size.has_value(), "encoding routing command failed");
    Require(connection.Send(score::cpp::span<const std::uint8_t>{buffer.data(), size.value()}).has_value(),
            "sending routing command failed");
}

constexpr std::uint16_t kAppId{1U};
constexpr std::uint16_t kUnknownAppId{0xFFFFU};

/// Runs the SD daemon stand-in that answers application configuration requests, as a separate process.
class SdConfigStub
{
  public:
    SdConfigStub()
    {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast): posix_spawn takes non-const argument strings.
        std::array<char*, 3U> arguments{const_cast<char*>(kPath), const_cast<char*>(kDeployment), nullptr};
        Require(::posix_spawn(&pid_, kPath, nullptr, nullptr, arguments.data(), environ) == 0,
                "starting SD config stub failed");
    }
    SdConfigStub(const SdConfigStub&) = delete;
    SdConfigStub& operator=(const SdConfigStub&) = delete;
    SdConfigStub(SdConfigStub&&) = delete;
    SdConfigStub& operator=(SdConfigStub&&) = delete;
    ~SdConfigStub()
    {
        static_cast<void>(::kill(pid_, SIGTERM));
        static_cast<void>(::waitpid(pid_, nullptr, 0));
    }

  private:
    static constexpr const char* kPath{"/opt/someip_routing/bin/sd_config_stub"};
    static constexpr const char* kDeployment{"/opt/someip_routing/etc/someip_deployment.json"};
    pid_t pid_{0};
};

/// Requests the service deployments of application app_id from the SD daemon, in as many replies as needed.
routing::AppConfigurationReply RequestAppConfiguration(score::message_passing::IClientConnection& connection,
                                                       const std::uint16_t app_id)
{
    routing::AppConfigurationReply result{};
    do
    {
        std::array<std::uint8_t, routing::kAppConfigurationRequestSize> request{};
        const auto first_index = static_cast<std::uint8_t>(result.deployments.size());
        Require(routing::EncodeAppConfigurationRequest(routing::AppConfigurationRequest{app_id, first_index}, request)
                    .has_value(),
                "encoding configuration request failed");
        std::array<std::uint8_t, routing::kMaxAppConfigurationReplySize> buffer{};
        const auto reply = connection.SendWaitReply(request, buffer);
        Require(reply.has_value(), "configuration request failed");
        auto decoded = routing::DecodeAppConfigurationReply(reply.value());
        Require(decoded.has_value(), "decoding configuration reply failed");
        result.status = decoded.value().status;
        result.app_id = decoded.value().app_id;
        result.total_count = decoded.value().total_count;
        if ((result.status != routing::AppConfigurationStatus::kOk) || decoded.value().deployments.empty())
        {
            break;
        }
        result.deployments.insert(
            result.deployments.end(), decoded.value().deployments.cbegin(), decoded.value().deployments.cend());
    } while (result.deployments.size() < result.total_count);
    return result;
}

/// Application initialization: get the own service deployments from the SD daemon by application ID and merge their
/// LoLa add-ons, before any proxy or skeleton is created.
void ConfigureApplication(const std::string_view scenario)
{
    const SdConfigStub sd_daemon{};
    score::message_passing::ClientFactory factory{};
    const score::message_passing::ServiceProtocolConfig config{routing::kAppConfigurationServiceIdentifier,
                                                               routing::kAppConfigurationRequestSize,
                                                               routing::kMaxAppConfigurationReplySize,
                                                               0U};
    auto connection =
        factory.Create(config, score::message_passing::IClientFactory::ClientConfig{0U, 0U, false, false, false});
    Require(connection != nullptr, "creating configuration client failed");
    connection->Start({}, {});
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while ((connection->GetState() != score::message_passing::IClientConnection::State::kReady) &&
           (std::chrono::steady_clock::now() < deadline))
    {
        std::this_thread::sleep_for(10ms);
    }
    Require(connection->GetState() == score::message_passing::IClientConnection::State::kReady,
            "configuration client not ready");
    if (scenario == "app-config")
    {
        Require(RequestAppConfiguration(*connection, kUnknownAppId).status ==
                    routing::AppConfigurationStatus::kUnknownApplication,
                "unknown application was not rejected");
    }
    const auto configuration = RequestAppConfiguration(*connection, kAppId);
    Require(configuration.status == routing::AppConfigurationStatus::kOk, "application configuration rejected");
    Require(configuration.deployments.size() == 2U, "application configuration incomplete");
    routing::LolaConfigurationGuard guard{[](score::json::Any add_on) noexcept {
        return routing::MergeIntoRuntime(std::move(add_on));
    }};
    for (const auto& deployment : configuration.deployments)
    {
        Require(routing::AddServiceDeployment(guard, deployment), "merging LoLa add-ons into the application failed");
    }
    connection->Stop();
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

    void Connect(const std::string_view instance = "someip/1234/0001")
    {
        const auto specifier = com::InstanceSpecifier::Create(std::string{instance});
        Require(specifier.has_value(), "invalid instance specifier");
        const auto deadline = std::chrono::steady_clock::now() + 5s;
        while (std::chrono::steady_clock::now() < deadline)
        {
            auto handles = com::GenericProxy::FindService(specifier.value());
            Require(handles.has_value(), "finding LoLa service failed");
            if (!handles.value().empty())
            {
                auto proxy = com::GenericProxy::Create(handles.value().front());
                Require(proxy.has_value(), "creating LoLa proxy failed");
                proxy_.emplace(std::move(proxy).value());
                auto found = proxy_->GetEvents().find("event_8001");
                Require(found != proxy_->GetEvents().end(), "LoLa event missing");
                event_ = &found->second;
                Require(event_->Subscribe(4U).has_value(), "subscribing to LoLa event failed");
                return;
            }
            std::this_thread::sleep_for(10ms);
        }
        throw std::runtime_error{"LoLa service not offered"};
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

    bool HasSamplesAfterOfferStops()
    {
        bool received{false};
        static_cast<void>(event_->GetNewSamples(
            [&received](com::SamplePtr<void>) noexcept {
                received = true;
            },
            1U));
        return received;
    }

    void Disconnect()
    {
        if (event_ != nullptr)
        {
            event_->Unsubscribe();
            event_ = nullptr;
        }
        proxy_.reset();
    }

  private:
    std::optional<com::GenericProxy> proxy_{};
    com::GenericProxyEvent* event_{nullptr};
};

std::vector<std::uint8_t> Notification(const std::uint16_t session, const std::vector<std::uint8_t>& payload)
{
    const auto length = static_cast<std::uint32_t>(payload.size() + 8U);
    std::vector<std::uint8_t> bytes{0x12U,
                                    0x34U,
                                    0x80U,
                                    0x01U,
                                    static_cast<std::uint8_t>(length >> 24U),
                                    static_cast<std::uint8_t>(length >> 16U),
                                    static_cast<std::uint8_t>(length >> 8U),
                                    static_cast<std::uint8_t>(length),
                                    0U,
                                    0U,
                                    static_cast<std::uint8_t>(session >> 8U),
                                    static_cast<std::uint8_t>(session),
                                    1U,
                                    3U,
                                    2U,
                                    0U};
    bytes.insert(bytes.end(), payload.cbegin(), payload.cend());
    return bytes;
}

void CheckSample(const EventSample& sample, const std::uint16_t session, const std::vector<std::uint8_t>& payload)
{
    Require(sample.size == payload.size(), "LoLa payload size mismatch");
    Require((sample.session == session) && (sample.interface_version == 3U) && (sample.message_type == 2U),
            "LoLa metadata mismatch");
    Require(std::equal(payload.cbegin(), payload.cend(), sample.payload.cbegin()), "LoLa payload mismatch");
}

std::vector<EventSample> WaitForSamples(Subscriber& subscriber,
                                        const std::size_t count,
                                        const std::chrono::milliseconds timeout)
{
    std::vector<EventSample> samples{};
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    do
    {
        auto next = subscriber.Receive();
        samples.insert(samples.end(), next.cbegin(), next.cend());
        if (samples.size() >= count)
        {
            break;
        }
        std::this_thread::sleep_for(10ms);
    } while (std::chrono::steady_clock::now() < deadline);
    return samples;
}

void SendDatagram(const int socket, const std::uint16_t port, const std::vector<std::uint8_t>& bytes)
{
    sockaddr_in destination{};
    destination.sin_family = AF_INET;
    destination.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    destination.sin_port = htons(port);
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): POSIX socket APIs take sockaddr for IPv4 sockets.
    const auto* const destination_address = reinterpret_cast<const sockaddr*>(&destination);
    Require(::sendto(socket, bytes.data(), bytes.size(), 0, destination_address, sizeof(destination)) ==
                static_cast<ssize_t>(bytes.size()),
            "sending UDP notification failed");
}

int OpenSender(const std::uint16_t port)
{
    const int socket = ::socket(AF_INET, SOCK_DGRAM, 0);
    Require(socket >= 0, "creating UDP socket failed");
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(port);
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): POSIX socket APIs take sockaddr for IPv4 sockets.
    const auto* const socket_address = reinterpret_cast<const sockaddr*>(&address);
    Require(::bind(socket, socket_address, sizeof(address)) == 0, "binding UDP socket failed");
    return socket;
}

void WaitForOffer(const std::string_view instance, const bool offered)
{
    const auto specifier = com::InstanceSpecifier::Create(std::string{instance});
    Require(specifier.has_value(), "invalid instance specifier");
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (std::chrono::steady_clock::now() < deadline)
    {
        const auto handles = com::GenericProxy::FindService(specifier.value());
        Require(handles.has_value(), "finding LoLa service failed");
        if ((!handles.value().empty()) == offered)
        {
            return;
        }
        std::this_thread::sleep_for(10ms);
    }
    throw std::runtime_error{"LoLa offer did not reach expected state"};
}

void ReceiveNotification(const int receiver, const std::uint16_t session, const std::vector<std::uint8_t>& payload)
{
    std::array<std::uint8_t, 1500U> received{};
    ssize_t size = -1;
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while ((size < 0) && (std::chrono::steady_clock::now() < deadline))
    {
        size = ::recv(receiver, received.data(), received.size(), MSG_DONTWAIT);
        if (size < 0)
        {
            std::this_thread::sleep_for(10ms);
        }
    }
    const auto expected = Notification(session, payload);
    Require(size == static_cast<ssize_t>(expected.size()), "TX UDP notification missing or wrong size");
    Require(std::equal(expected.begin(), expected.end(), received.begin()), "TX UDP notification mismatch");
}

void PublishTransmit(com::GenericSkeletonEvent& event, const std::vector<std::uint8_t>& payload)
{
    auto allocation = event.Allocate();
    Require(allocation.has_value(), "allocating TX sample failed");
    auto slot = std::move(allocation).value();
    auto* const sample = static_cast<EventSample*>(slot.Get());
    *sample = EventSample{};
    sample->size = static_cast<std::uint32_t>(payload.size());
    std::copy(payload.begin(), payload.end(), sample->payload.begin());
    Require(event.Send(std::move(slot)).has_value(), "publishing TX sample failed");
}

void RunPageCrossingTransmit(com::GenericSkeletonEvent& event, const int receiver)
{
    const long page_size = ::sysconf(_SC_PAGESIZE);
    Require(page_size > 0, "querying page size failed");
    const auto page_bytes = static_cast<std::uintptr_t>(page_size);
    std::vector<com::SampleAllocateePtr<void>> slots{};
    slots.reserve(4U);
    const auto allocation_deadline = std::chrono::steady_clock::now() + 5s;
    while ((slots.size() < 4U) && (std::chrono::steady_clock::now() < allocation_deadline))
    {
        auto allocation = event.Allocate();
        if (allocation.has_value())
        {
            slots.push_back(std::move(allocation).value());
        }
        else
        {
            std::this_thread::sleep_for(10ms);
        }
    }
    Require(slots.size() == 4U, "allocating TX page-crossing candidates failed");
    const std::vector<std::uint8_t> maximum(1400U, 0xD5U);
    bool published{false};
    for (auto& slot : slots)
    {
        auto* const sample = static_cast<EventSample*>(slot.Get());
        const auto payload_address = score::cpp::bit_cast<std::uintptr_t>(sample->payload.data());
        if ((payload_address % page_bytes) + maximum.size() > page_bytes)
        {
            *sample = EventSample{};
            sample->size = static_cast<std::uint32_t>(maximum.size());
            std::copy(maximum.begin(), maximum.end(), sample->payload.begin());
            Require(event.Send(std::move(slot)).has_value(), "publishing page-crossing TX sample failed");
            published = true;
            break;
        }
    }
    Require(published, "no TX sample payload crosses a page boundary");
    ReceiveNotification(receiver, 2U, maximum);
}

void RunSimultaneousReceiveAndTransmit(score::message_passing::IClientConnection& connection,
                                       com::GenericSkeletonEvent& event,
                                       const int receiver,
                                       const std::vector<std::uint8_t>& payload)
{
    protocol::Message remote_service{};
    remote_service.opcode = protocol::Opcode::kAddRemoteService;
    remote_service.service = kService;
    remote_service.instance = 2U;
    remote_service.local_port = kLocalPort;
    remote_service.remote_ip = {127U, 0U, 0U, 1U};
    remote_service.remote_port = kOtherPort;
    remote_service.events.push_back(kEvent);
    SendCommand(connection, remote_service);
    Subscriber subscriber{};
    subscriber.Connect("someip/1234/0002");
    protocol::Message local_subscription{};
    local_subscription.opcode = protocol::Opcode::kAddLocalSubscription;
    local_subscription.service = kService;
    local_subscription.instance = 2U;
    local_subscription.event = kEvent;
    SendCommand(connection, local_subscription);
    const int sender = OpenSender(kOtherPort);
    const auto notification = Notification(0x42U, payload);
    SendDatagram(sender, kLocalPort, notification);
    PublishTransmit(event, payload);
    ReceiveNotification(receiver, 2U, payload);
    bool received_sample{false};
    const auto receive_deadline = std::chrono::steady_clock::now() + 5s;
    while (!received_sample && (std::chrono::steady_clock::now() < receive_deadline))
    {
        SendDatagram(sender, kLocalPort, notification);
        const auto samples = WaitForSamples(subscriber, 1U, 100ms);
        if (!samples.empty())
        {
            CheckSample(samples.front(), 0x42U, payload);
            received_sample = true;
        }
    }
    Require(received_sample, "RX notification missing during TX");
    ::close(sender);
    subscriber.Disconnect();
}

void RequireNothingReceived(const int receiver, const char* const message)
{
    std::this_thread::sleep_for(200ms);
    std::array<std::uint8_t, 1500U> extra{};
    Require(::recv(receiver, extra.data(), extra.size(), MSG_DONTWAIT) < 0, message);
}

void RunFieldTransmit(score::message_passing::IClientConnection& connection,
                      com::GenericSkeletonEvent& event,
                      const int receiver,
                      const protocol::Message& subscription,
                      const std::vector<std::uint8_t>& payload)
{
    const int other_receiver = OpenSender(kOtherPort);
    protocol::Message other_subscription = subscription;
    other_subscription.remote_port = kOtherPort;
    SendCommand(connection, other_subscription);
    RequireNothingReceived(other_receiver, "TX subscriber beyond the limit received the field");

    protocol::Message unsubscribe = subscription;
    unsubscribe.opcode = protocol::Opcode::kRemoveRemoteSubscription;
    SendCommand(connection, unsubscribe);
    SendCommand(connection, other_subscription);
    ReceiveNotification(other_receiver, 2U, payload);
    SendCommand(connection, other_subscription);
    RequireNothingReceived(other_receiver, "renewing TX subscription replayed the field");
    const std::vector<std::uint8_t> maximum(1400U, 0xABU);
    PublishTransmit(event, maximum);
    ReceiveNotification(other_receiver, 3U, maximum);
    const std::vector<std::uint8_t> empty{};
    PublishTransmit(event, empty);
    ReceiveNotification(other_receiver, 4U, empty);
    RequireNothingReceived(receiver, "removed TX subscriber received a notification");

    unsubscribe.remote_port = kOtherPort;
    SendCommand(connection, unsubscribe);
    SendCommand(connection, subscription);
    ReceiveNotification(receiver, 5U, empty);
    auto oversized_allocation = event.Allocate();
    Require(oversized_allocation.has_value(), "allocating oversized TX sample failed");
    auto oversized_slot = std::move(oversized_allocation).value();
    auto* const oversized_sample = static_cast<EventSample*>(oversized_slot.Get());
    *oversized_sample = EventSample{};
    oversized_sample->size = static_cast<std::uint32_t>(oversized_sample->payload.size() + 1U);
    Require(event.Send(std::move(oversized_slot)).has_value(), "publishing oversized TX sample failed");
    PublishTransmit(event, payload);
    ReceiveNotification(receiver, 6U, payload);
    RequireNothingReceived(other_receiver, "removed TX subscriber received a notification");
    ::close(other_receiver);
}

void RunTransmit(score::message_passing::IClientConnection& connection, const std::string_view scenario)
{
    const auto specifier = com::InstanceSpecifier::Create("someip/1234/0001");
    Require(specifier.has_value(), "invalid TX instance specifier");
    const com::EventInfo event_info{"event_8001", com::DataTypeMetaInfo{sizeof(EventSample), alignof(EventSample)}};
    com::GenericSkeletonServiceElementInfo elements{};
    elements.events = score::cpp::span<const com::EventInfo>{&event_info, 1U};
    std::atomic<bool> subscribed{false};
    auto skeleton_result = com::GenericSkeleton::Create(specifier.value(), elements);
    Require(skeleton_result.has_value(), "creating TX provider failed");
    auto skeleton = std::move(skeleton_result).value();
    auto events = skeleton.GetEvents();
    const auto found = events.find("event_8001");
    Require(found != events.end(), "TX provider event missing");
    auto& event = found->second;
    Require(event
                .SetReceiveHandlerRegistrationChangedHandler([&subscribed](const bool registered) noexcept {
                    subscribed.store(registered, std::memory_order_release);
                })
                .has_value(),
            "setting TX provider subscription handler failed");
    Require(skeleton.OfferService().has_value(), "offering TX provider failed");

    const int receiver = OpenSender(kSenderPort);
    protocol::Message service{};
    service.opcode = protocol::Opcode::kAddLocalService;
    service.service = kService;
    service.instance = kInstance;
    service.local_port = kLocalPort;
    service.major = 3U;
    service.events.push_back(kEvent);
    if (scenario == "tx-field")
    {
        service.fields.push_back(kEvent);
    }
    SendCommand(connection, service);
    protocol::Message subscription{};
    subscription.opcode = protocol::Opcode::kAddRemoteSubscription;
    subscription.service = kService;
    subscription.instance = kInstance;
    subscription.event = kEvent;
    subscription.remote_ip = {127U, 0U, 0U, 1U};
    subscription.remote_port = kSenderPort;
    SendCommand(connection, subscription);

    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (!subscribed.load(std::memory_order_acquire) && (std::chrono::steady_clock::now() < deadline))
    {
        std::this_thread::sleep_for(10ms);
    }
    Require(subscribed.load(std::memory_order_acquire), "TX proxy did not subscribe");
    const std::vector<std::uint8_t> payload{0xAAU, 0xBBU, 0xCCU};
    PublishTransmit(event, payload);
    ReceiveNotification(receiver, 1U, payload);

    if (scenario == "tx-field")
    {
        RunFieldTransmit(connection, event, receiver, subscription, payload);
    }
    else if (scenario == "tx-lifecycle")
    {
        protocol::Message remove{};
        remove.opcode = protocol::Opcode::kRemoveLocalService;
        remove.service = kService;
        remove.instance = kInstance;
        SendCommand(connection, remove);
        const auto removal_deadline = std::chrono::steady_clock::now() + 5s;
        while (subscribed.load(std::memory_order_acquire) && (std::chrono::steady_clock::now() < removal_deadline))
        {
            std::this_thread::sleep_for(10ms);
        }
        Require(!subscribed.load(std::memory_order_acquire), "removed TX service remained subscribed");
        SendCommand(connection, service);
        SendCommand(connection, subscription);
        const auto reconnect_deadline = std::chrono::steady_clock::now() + 5s;
        while (!subscribed.load(std::memory_order_acquire) && (std::chrono::steady_clock::now() < reconnect_deadline))
        {
            std::this_thread::sleep_for(10ms);
        }
        Require(subscribed.load(std::memory_order_acquire), "re-registered TX service did not subscribe");
        PublishTransmit(event, payload);
        ReceiveNotification(receiver, 1U, payload);
        skeleton.StopOfferService();
        Require(skeleton.OfferService().has_value(), "re-offering TX provider failed");
        const auto restart_deadline = std::chrono::steady_clock::now() + 5s;
        bool received_after_restart{false};
        std::array<std::uint8_t, 64U> received{};
        const auto expected = Notification(2U, payload);
        while (!received_after_restart && (std::chrono::steady_clock::now() < restart_deadline))
        {
            auto allocation = event.Allocate();
            if (allocation.has_value())
            {
                auto slot = std::move(allocation).value();
                auto* const sample = static_cast<EventSample*>(slot.Get());
                *sample = EventSample{};
                sample->size = static_cast<std::uint32_t>(payload.size());
                std::copy(payload.begin(), payload.end(), sample->payload.begin());
                static_cast<void>(event.Send(std::move(slot)));
            }
            const auto size = ::recv(receiver, received.data(), received.size(), MSG_DONTWAIT);
            if (size == static_cast<ssize_t>(expected.size()))
            {
                received_after_restart = std::equal(expected.begin(), expected.end(), received.begin());
            }
            std::this_thread::sleep_for(10ms);
        }
        Require(received_after_restart, "TX did not resume after provider re-offer");
    }
    else if (scenario == "tx-page-crossing")
    {
        RunPageCrossingTransmit(event, receiver);
    }
    else if (scenario == "tx-rx")
    {
        RunSimultaneousReceiveAndTransmit(connection, event, receiver, payload);
    }
    ::close(receiver);
    skeleton.StopOfferService();
    static_cast<void>(event.UnsetReceiveHandlerRegistrationChangedHandler());
}

// NOLINTNEXTLINE(readability-function-cognitive-complexity): Keep each CLI scenario's flow visible in this test probe.
void Run(const std::string_view scenario)
{
    com::runtime::InitializeRuntime(
        com::runtime::RuntimeConfiguration{score::filesystem::Path{"/opt/someip_routing/etc/app_base_config.json"}});
    ConfigureApplication(scenario);
    score::message_passing::ClientFactory factory{};
    const score::message_passing::ServiceProtocolConfig config{
        protocol::kServiceIdentifier, protocol::kMaxMessageSize, 0U, 0U};
    auto connection =
        factory.Create(config, score::message_passing::IClientFactory::ClientConfig{0U, 8U, false, false, false});
    Require(connection != nullptr, "creating routing client failed");
    connection->Start({}, {});
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while ((connection->GetState() != score::message_passing::IClientConnection::State::kReady) &&
           (std::chrono::steady_clock::now() < deadline))
    {
        std::this_thread::sleep_for(10ms);
    }
    Require(connection->GetState() == score::message_passing::IClientConnection::State::kReady,
            "routing client not ready");

    if ((scenario == "tx-basic") || (scenario == "tx-field") || (scenario == "tx-lifecycle") || (scenario == "tx-rx") ||
        (scenario == "tx-page-crossing"))
    {
        RunTransmit(*connection, scenario);
        connection->Stop();
        return;
    }

    protocol::Message service{};
    service.opcode = protocol::Opcode::kAddRemoteService;
    service.service = kService;
    service.instance = kInstance;
    service.local_port = kLocalPort;
    service.remote_port = kSenderPort;
    service.remote_ip = {127U, 0U, 0U, 1U};
    service.events.push_back(kEvent);
    SendCommand(*connection, service);
    Subscriber subscriber{};
    subscriber.Connect();
    protocol::Message subscription{};
    subscription.opcode = protocol::Opcode::kAddLocalSubscription;
    subscription.service = kService;
    subscription.instance = kInstance;
    subscription.event = kEvent;
    SendCommand(*connection, subscription);

    const int socket = OpenSender(kSenderPort);
    const std::vector<std::uint8_t> payload{0xAAU, 0xBBU, 0xCCU};
    const auto datagram = Notification(0x42U, payload);
    bool received{false};
    const auto receive_deadline = std::chrono::steady_clock::now() + 5s;
    while ((!received) && (std::chrono::steady_clock::now() < receive_deadline))
    {
        SendDatagram(socket, kLocalPort, datagram);
        const auto samples = WaitForSamples(subscriber, 1U, 100ms);
        if (!samples.empty())
        {
            CheckSample(samples.front(), 0x42U, payload);
            received = true;
        }
    }
    Require(received, "notification did not reach LoLa with expected metadata and payload");
    static_cast<void>(WaitForSamples(subscriber, 4U, 200ms));

    if ((scenario == "wrong-event") || (scenario == "wrong-service") || (scenario == "wrong-type") ||
        (scenario == "wrong-sender") || (scenario == "wrong-port") || (scenario == "malformed") ||
        (scenario == "oversized"))
    {
        auto rejected = datagram;
        int sender = socket;
        std::uint16_t port = kLocalPort;
        if (scenario == "wrong-event")
        {
            rejected.at(3U) = 2U;
        }
        else if (scenario == "wrong-service")
        {
            rejected.at(1U) = 0x35U;
        }
        else if (scenario == "wrong-type")
        {
            rejected.at(14U) = 0x80U;
        }
        else if (scenario == "wrong-sender")
        {
            sender = OpenSender(kOtherPort);
        }
        else if (scenario == "wrong-port")
        {
            auto other_service = service;
            other_service.instance = 2U;
            other_service.local_port = kOtherPort;
            SendCommand(*connection, other_service);
            WaitForOffer("someip/1234/0002", true);
            port = kOtherPort;
        }
        else if (scenario == "malformed")
        {
            rejected.at(7U) = 7U;
        }
        else if (scenario == "oversized")
        {
            rejected = Notification(0x43U, std::vector<std::uint8_t>(1401U, 0xAAU));
        }
        SendDatagram(sender, port, rejected);
        Require(WaitForSamples(subscriber, 1U, 300ms).empty(), "invalid notification was forwarded");
        if (sender != socket)
        {
            ::close(sender);
        }
        const auto control = Notification(0x44U, payload);
        SendDatagram(socket, kLocalPort, control);
        const auto samples = WaitForSamples(subscriber, 1U, 2s);
        Require(samples.size() == 1U, "valid control notification missing");
        CheckSample(samples.front(), 0x44U, payload);
    }
    else if (scenario == "concatenated")
    {
        const std::vector<std::uint8_t> empty{};
        const std::vector<std::uint8_t> maximum(1400U, 0xABU);
        auto combined = Notification(1U, empty);
        const auto second = Notification(2U, maximum);
        const auto third = Notification(3U, payload);
        combined.insert(combined.end(), second.cbegin(), second.cend());
        combined.insert(combined.end(), third.cbegin(), third.cend());
        SendDatagram(socket, kLocalPort, combined);
        const auto samples = WaitForSamples(subscriber, 3U, 2s);
        Require(samples.size() == 3U, "concatenated notifications missing");
        CheckSample(samples.at(0U), 1U, empty);
        CheckSample(samples.at(1U), 2U, maximum);
        CheckSample(samples.at(2U), 3U, payload);
    }
    else if (scenario == "remove-subscription")
    {
        subscription.opcode = protocol::Opcode::kRemoveLocalSubscription;
        SendCommand(*connection, subscription);
        std::this_thread::sleep_for(200ms);
        SendDatagram(socket, kLocalPort, datagram);
        Require(WaitForSamples(subscriber, 1U, 400ms).empty(), "notification forwarded after subscription removal");
        subscription.opcode = protocol::Opcode::kAddLocalSubscription;
        SendCommand(*connection, subscription);
        const auto control = Notification(0x45U, payload);
        bool restored{false};
        const auto restore_deadline = std::chrono::steady_clock::now() + 5s;
        while ((!restored) && (std::chrono::steady_clock::now() < restore_deadline))
        {
            SendDatagram(socket, kLocalPort, control);
            const auto samples = WaitForSamples(subscriber, 1U, 100ms);
            if (!samples.empty())
            {
                CheckSample(samples.front(), 0x45U, payload);
                restored = true;
            }
        }
        Require(restored, "delivery did not resume after restoring the subscription");
    }
    else if ((scenario == "remove-service") || (scenario == "disconnect"))
    {
        if (scenario == "remove-service")
        {
            protocol::Message remove{};
            remove.opcode = protocol::Opcode::kRemoveRemoteService;
            remove.service = kService;
            remove.instance = kInstance;
            SendCommand(*connection, remove);
        }
        else
        {
            connection->Stop();
        }
        WaitForOffer("someip/1234/0001", false);
        SendDatagram(socket, kLocalPort, datagram);
        const auto quiet_deadline = std::chrono::steady_clock::now() + 300ms;
        while (std::chrono::steady_clock::now() < quiet_deadline)
        {
            Require(!subscriber.HasSamplesAfterOfferStops(), "notification forwarded after the service stopped");
            std::this_thread::sleep_for(10ms);
        }
        WaitForOffer("someip/1234/0001", false);
    }
    ::close(socket);
    subscriber.Disconnect();
    if (scenario != "disconnect")
    {
        connection->Stop();
    }
    WaitForOffer("someip/1234/0001", false);
}
}  // namespace

int main(const int argc, char* argv[])
{
    try
    {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): argv is the C entry-point argument array.
        const std::string_view scenario = (argc > 1) ? argv[1] : "basic";
        Require((scenario == "basic") || (scenario == "wrong-event") || (scenario == "wrong-service") ||
                    (scenario == "wrong-type") || (scenario == "wrong-sender") || (scenario == "wrong-port") ||
                    (scenario == "malformed") || (scenario == "oversized") || (scenario == "concatenated") ||
                    (scenario == "remove-subscription") || (scenario == "remove-service") ||
                    (scenario == "disconnect") || (scenario == "tx-basic") || (scenario == "tx-field") ||
                    (scenario == "tx-lifecycle") || (scenario == "tx-rx") || (scenario == "tx-page-crossing") ||
                    (scenario == "app-config"),
                "unknown routing scenario");
        Run(scenario);
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
