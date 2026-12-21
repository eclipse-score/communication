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

// Test application of the SOME/IP-SD integration test. It uses the public mw::com API only: service instances with the
// SOME/IP binding are found and offered through the SD daemon, which the binding reaches via score::message_passing,
// and the LoLa service instance which the event module offers for an available remote service is found through LoLa.
// The peer (remote SOME/IP-SD node) is played by this application over real UDP, with SOME/IP-SD messages built and
// parsed by hand.

#include "score/filesystem/path.h"
#include "score/mw/com/runtime.h"
#include "score/mw/com/runtime_configuration.h"
#include "score/mw/com/types.h"

#include <arpa/inet.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdint>
#include <deque>
#include <functional>
#include <iostream>
#include <iterator>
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
namespace com = score::mw::com;
using namespace std::chrono_literals;

constexpr auto kConfigurationPath{"/opt/someip_sd/etc/mw_com_config.json"};

// SOME/IP service instances of the mw::com SOME/IP binding as serialized InstanceIdentifiers (see
// InstanceIdentifier::ToString()). They are not part of someip_sd_config/mw_com_config.json, since the configuration
// validation of mw::com does not accept service instances with a SOME/IP binding yet. Creating an InstanceIdentifier
// from its serialized form adds the service type and instance deployment to the configuration of the runtime. The
// otherwise unused SOME/IP service type /someip_sd/someip_binding in mw_com_config.json makes the runtime create the
// SOME/IP binding runtime.
constexpr auto kRemoteServiceInstance{R"({
    "serializationVersion": 1,
    "serviceInstanceDeployment": {
        "asilLevel": "kASIL_QM",
        "bindingInfo": {
            "events": {
                "event_8001": {"enforceMaxSamples": true, "maxConcurrentAllocations": 1, "maxSubscribers": 1,
                               "numberOfSampleSlots": 4, "serializationVersion": 1}
            },
            "fields": {},
            "instanceId": {"instanceId": 1, "serializationVersion": 1},
            "serializationVersion": 1
        },
        "bindingInfoIndex": 1,
        "instanceSpecifier": "someip_sd/remote_service",
        "serializationVersion": 2,
        "service": {
            "serializationVersion": 1,
            "serviceType": "/someip_sd/remote_service",
            "version": {"majorVersion": 1, "minorVersion": 0, "serializationVersion": 1}
        }
    },
    "serviceTypeDeployment": {
        "bindingInfo": {
            "events": {"event_8001": 32769},
            "fields": {},
            "methods": {},
            "serializationVersion": 1,
            "serviceId": 4660
        },
        "bindingInfoIndex": 1,
        "serializationVersion": 2
    }
})"};
constexpr auto kProvidedServiceInstance{R"({
    "serializationVersion": 1,
    "serviceInstanceDeployment": {
        "asilLevel": "kASIL_QM",
        "bindingInfo": {
            "events": {},
            "fields": {},
            "instanceId": {"instanceId": 1, "serializationVersion": 1},
            "serializationVersion": 1
        },
        "bindingInfoIndex": 1,
        "instanceSpecifier": "someip_sd/provided_service",
        "serializationVersion": 2,
        "service": {
            "serializationVersion": 1,
            "serviceType": "/someip_sd/provided_service",
            "version": {"majorVersion": 1, "minorVersion": 0, "serializationVersion": 1}
        }
    },
    "serviceTypeDeployment": {
        "bindingInfo": {"events": {}, "fields": {}, "methods": {}, "serializationVersion": 1, "serviceId": 22136},
        "bindingInfoIndex": 1,
        "serializationVersion": 2
    }
})"};
// LoLa service instance of the event module for the remote service instance (someip/<service>/<instance>, one event per
// SOME/IP event: event_<event id>), see probe/mw_com_config.json.
constexpr auto kEventModuleLolaSpecifier{"someip/1234/0001"};
constexpr auto kEventModuleLolaEvent{"event_8001"};

// SOME/IP service instances, see sd_daemon_config.json.
constexpr std::uint16_t kRemoteService{0x1234U};
constexpr std::uint16_t kRemoteInstance{0x0001U};
constexpr std::uint16_t kProvidedService{0x5678U};
constexpr std::uint16_t kProvidedInstance{0x0001U};
constexpr std::uint8_t kMajor{1U};
constexpr std::uint32_t kMinor{0U};

constexpr auto kDaemonIp{"127.0.0.1"};
constexpr std::uint16_t kSdPort{30491U};
// The peer uses another loopback address, so that the SD daemon does not drop its SD messages as its own.
constexpr auto kPeerIp{"127.0.0.2"};
constexpr std::array<std::uint8_t, 4U> kPeerIpBytes{127U, 0U, 0U, 2U};
constexpr std::uint16_t kPeerEventPort{32001U};

constexpr std::uint8_t kEntryFindService{0x00U};
constexpr std::uint8_t kEntryOfferService{0x01U};
constexpr std::uint32_t kTtl{30U};
constexpr std::uint32_t kShortTtl{2U};
constexpr std::uint32_t kTtlStop{0U};

void Require(const bool condition, const char* const message)
{
    if (!condition)
    {
        throw std::runtime_error{message};
    }
}

template <typename Condition>
bool WaitUntil(const Condition& condition, const std::chrono::milliseconds timeout)
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (condition())
        {
            return true;
        }
        std::this_thread::sleep_for(20ms);
    }
    return condition();
}

// ---------------------------------------------------------------------------------------------------------------------
// Service interface of the provided service instance. It has no service elements, because the SOME/IP binding
// cannot offer events without a transport yet; offering the service instance only involves service discovery.
// ---------------------------------------------------------------------------------------------------------------------

template <typename T>
class ProvidedInterface : public T::Base
{
  public:
    using T::Base::Base;
};

using ProvidedSkeleton = com::AsSkeleton<ProvidedInterface>;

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
        // The SD daemon may hold a wildcard or multicast socket on the SD port.
        const int enable{1};
        Require(::setsockopt(socket_, SOL_SOCKET, SO_REUSEADDR, &enable, sizeof(enable)) == 0,
                "setting SO_REUSEADDR failed");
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

void Append24(std::vector<std::uint8_t>& bytes, const std::uint32_t value)
{
    bytes.push_back(static_cast<std::uint8_t>(value >> 16U));
    bytes.push_back(static_cast<std::uint8_t>(value >> 8U));
    bytes.push_back(static_cast<std::uint8_t>(value));
}

std::vector<std::uint8_t> UdpEndpointOption()
{
    return {0x00U,  // length without the length and the type
            0x09U,
            0x04U,  // IPv4 endpoint
            0x00U,  // reserved
            kPeerIpBytes[0U],
            kPeerIpBytes[1U],
            kPeerIpBytes[2U],
            kPeerIpBytes[3U],
            0x00U,  // reserved
            0x11U,  // UDP
            static_cast<std::uint8_t>(kPeerEventPort >> 8U),
            static_cast<std::uint8_t>(kPeerEventPort)};
}

std::vector<std::uint8_t> ServiceEntry(const std::uint8_t type,
                                       const std::uint8_t number_of_options,
                                       const std::uint16_t service,
                                       const std::uint16_t instance,
                                       const std::uint32_t ttl)
{
    // The options of the first run start at index 0, the number of options is in the upper nibble.
    std::vector<std::uint8_t> entry{type, 0U, 0U, static_cast<std::uint8_t>(number_of_options << 4U)};
    Append16(entry, service);
    Append16(entry, instance);
    entry.push_back(kMajor);
    Append24(entry, ttl);
    Append32(entry, kMinor);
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
                                        (at(9U) << 16U) | (at(10U) << 8U) | at(11U)});
    }
    return entries;
}

/// The peer (remote SOME/IP-SD node): offers the remote service instance and looks for the provided service instance.
class Peer
{
  public:
    Peer() : sd_socket_{kPeerIp, kSdPort} {}

    void Offer(const std::uint32_t ttl)
    {
        Send(ServiceEntry(kEntryOfferService, 1U, kRemoteService, kRemoteInstance, ttl), UdpEndpointOption());
    }

    /// Repeats the offer until the condition holds, as the SD daemon may still be starting.
    void OfferUntil(const std::uint32_t ttl, const std::function<bool()>& condition, const char* const failure)
    {
        const auto deadline = std::chrono::steady_clock::now() + 15s;
        while (std::chrono::steady_clock::now() < deadline)
        {
            Offer(ttl);
            if (WaitUntil(condition, 500ms))
            {
                return;
            }
        }
        throw std::runtime_error{failure};
    }

    /// Sends a unicast FindService for the provided service instance and reports whether the SD daemon answers it with
    /// an OfferService. Stop offers (TTL 0) are not counted as an answer.
    bool FindProvidedService(const std::chrono::milliseconds answer_timeout)
    {
        Send(ServiceEntry(kEntryFindService, 0U, kProvidedService, kProvidedInstance, kTtl), {});
        const auto deadline = std::chrono::steady_clock::now() + answer_timeout;
        while (std::chrono::steady_clock::now() < deadline)
        {
            const auto datagram = sd_socket_.Receive(50ms);
            if (!datagram.has_value())
            {
                continue;
            }
            for (const auto& entry : ParseEntries(datagram.value()))
            {
                if ((entry.type == kEntryOfferService) && (entry.service == kProvidedService) &&
                    (entry.instance == kProvidedInstance) && (entry.ttl != 0U))
                {
                    return true;
                }
            }
        }
        return false;
    }

    bool ProvidedServiceIsOffered(const std::chrono::milliseconds timeout)
    {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        while (std::chrono::steady_clock::now() < deadline)
        {
            if (FindProvidedService(500ms))
            {
                return true;
            }
        }
        return false;
    }

    /// No FindService sent within the duration is answered with an offer of the provided service instance.
    bool ProvidedServiceIsNotOffered(const std::chrono::milliseconds duration)
    {
        Drain();
        const auto deadline = std::chrono::steady_clock::now() + duration;
        while (std::chrono::steady_clock::now() < deadline)
        {
            if (FindProvidedService(500ms))
            {
                return false;
            }
        }
        return true;
    }

  private:
    void Send(const std::vector<std::uint8_t>& entry, const std::vector<std::uint8_t>& options)
    {
        sd_socket_.SendTo(kDaemonIp, kSdPort, SdDatagram(++session_, entry, options));
    }

    /// Drops SD messages which the SD daemon sent before, e.g. answers to earlier FindService messages.
    void Drain()
    {
        while (sd_socket_.Receive(0ms).has_value())
        {
        }
    }

    UdpSocket sd_socket_;
    std::uint16_t session_{0U};
};

// ---------------------------------------------------------------------------------------------------------------------
// mw::com
// ---------------------------------------------------------------------------------------------------------------------

com::InstanceSpecifier Specifier(const char* const specifier)
{
    auto result = com::InstanceSpecifier::Create(std::string{specifier});
    Require(result.has_value(), "invalid instance specifier");
    return std::move(result).value();
}

void InitializeRuntime()
{
    com::runtime::InitializeRuntime(com::runtime::RuntimeConfiguration{score::filesystem::Path{kConfigurationPath}});
    // The runtime is created lazily on its first use. Create it now, since InstanceIdentifier::Create needs it.
    Require(com::runtime::ResolveInstanceIDs(Specifier(kEventModuleLolaSpecifier)).has_value(),
            "resolving the LoLa service instance failed");
}

/// Requires an initialized runtime. Each serialized InstanceIdentifier may only be deserialized once per process,
/// since adding an already existing service type deployment to the configuration terminates.
com::InstanceIdentifier CreateInstanceIdentifier(const char* const serialized)
{
    auto result = com::InstanceIdentifier::Create(std::string{serialized});
    Require(result.has_value(), "invalid instance identifier");
    return std::move(result).value();
}

const com::InstanceIdentifier& RemoteServiceInstance()
{
    static const com::InstanceIdentifier instance{CreateInstanceIdentifier(kRemoteServiceInstance)};
    return instance;
}

const com::InstanceIdentifier& ProvidedServiceInstance()
{
    static const com::InstanceIdentifier instance{CreateInstanceIdentifier(kProvidedServiceInstance)};
    return instance;
}

/// Observes the remote service instance through an asynchronous mw::com search with the SOME/IP binding.
class RemoteServiceSearch
{
  public:
    RemoteServiceSearch()
    {
        auto handle = com::GenericProxy::StartFindService(
            [this](const com::ServiceHandleContainer<com::HandleType>& handles, com::FindServiceHandle) noexcept {
                OnHandles(handles.size());
            },
            RemoteServiceInstance());
        Require(handle.has_value(), "StartFindService failed");
        handle_.emplace(handle.value());
    }

    ~RemoteServiceSearch()
    {
        if (handle_.has_value())
        {
            static_cast<void>(com::GenericProxy::StopFindService(handle_.value()));
        }
    }
    RemoteServiceSearch(const RemoteServiceSearch&) = delete;
    RemoteServiceSearch& operator=(const RemoteServiceSearch&) = delete;
    RemoteServiceSearch(RemoteServiceSearch&&) = delete;
    RemoteServiceSearch& operator=(RemoteServiceSearch&&) = delete;

    void Stop()
    {
        Require(handle_.has_value(), "search already stopped");
        Require(com::GenericProxy::StopFindService(handle_.value()).has_value(), "StopFindService failed");
        handle_.reset();
        std::lock_guard<std::mutex> lock{mutex_};
        reports_.clear();
    }

    /// Waits for a call of the find service handler with the given number of handles; other calls are skipped.
    bool WaitForHandles(const std::size_t count, const std::chrono::milliseconds timeout)
    {
        std::unique_lock<std::mutex> lock{mutex_};
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        while (true)
        {
            while (!reports_.empty())
            {
                const auto reported = reports_.front();
                reports_.pop_front();
                if (reported == count)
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

    bool NoHandlerCall(const std::chrono::milliseconds duration)
    {
        std::unique_lock<std::mutex> lock{mutex_};
        return !changed_.wait_for(lock, duration, [this]() {
            return !reports_.empty();
        });
    }

  private:
    void OnHandles(const std::size_t count)
    {
        {
            std::lock_guard<std::mutex> lock{mutex_};
            reports_.push_back(count);
        }
        changed_.notify_all();
    }

    std::mutex mutex_{};
    std::condition_variable changed_{};
    std::deque<std::size_t> reports_{};
    std::optional<com::FindServiceHandle> handle_{};
};

std::size_t FindRemoteService()
{
    const auto handles = com::GenericProxy::FindService(RemoteServiceInstance());
    Require(handles.has_value(), "FindService of the SOME/IP service instance failed");
    return handles.value().size();
}

bool IsOfferedInLola()
{
    const auto handles = com::GenericProxy::FindService(Specifier(kEventModuleLolaSpecifier));
    Require(handles.has_value(), "FindService of the LoLa service instance failed");
    return !handles.value().empty();
}

bool WaitForLolaOffer(const bool offered, const std::chrono::milliseconds timeout)
{
    return WaitUntil(
        [offered]() {
            return IsOfferedInLola() == offered;
        },
        timeout);
}

/// The LoLa service instance of the event module can be used by a LoLa consumer.
void RequireUsableLolaService()
{
    const auto handles = com::GenericProxy::FindService(Specifier(kEventModuleLolaSpecifier));
    Require(handles.has_value() && !handles.value().empty(), "LoLa service instance not offered");
    auto proxy = com::GenericProxy::Create(handles.value().front());
    Require(proxy.has_value(), "creating the LoLa proxy failed");
    Require(proxy.value().GetEvents().find(kEventModuleLolaEvent) != proxy.value().GetEvents().end(),
            "LoLa event of the remote service instance missing");
}

/// Discovery of the remote service instance is visible both to the SOME/IP search and in LoLa.
void RequireRemoteServiceDiscovered()
{
    Require(FindRemoteService() == 1U, "FindService does not return the available remote service instance");
    Require(WaitForLolaOffer(true, 5s), "event module does not offer the remote service instance in LoLa");
    RequireUsableLolaService();
}

void RequireRemoteServiceLost(RemoteServiceSearch& search, const std::chrono::milliseconds timeout)
{
    Require(search.WaitForHandles(0U, timeout), "find service handler did not report the lost remote service");
    Require(FindRemoteService() == 0U, "FindService still returns the lost remote service instance");
    Require(WaitForLolaOffer(false, 5s), "event module still offers the lost remote service instance in LoLa");
}

// ---------------------------------------------------------------------------------------------------------------------
// Scenarios
// ---------------------------------------------------------------------------------------------------------------------

/// RX: a consumer searches a service instance which no peer offers: the find service handler is not called, FindService
/// returns no handles, the event module does not offer the service instance in LoLa and the search can be stopped.
void RunRxSearchNeverOffered()
{
    InitializeRuntime();
    RemoteServiceSearch search{};
    Require(search.NoHandlerCall(3s), "find service handler was called for a service instance nobody offers");
    Require(FindRemoteService() == 0U, "FindService returns a service instance nobody offers");
    Require(!IsOfferedInLola(), "event module offers a service instance nobody offers in LoLa");
    search.Stop();
}

/// RX: a consumer searches before the peer offers: the offer is reported to the find service handler and the event
/// module offers the service instance in LoLa; a stop offer and a renewed offer are reported as well. After the search
/// was stopped, the handler is no longer called.
void RunRxSearchThenPeerOffer()
{
    InitializeRuntime();
    Peer peer{};
    RemoteServiceSearch search{};
    Require(FindRemoteService() == 0U, "remote service instance found before it was offered");
    Require(!IsOfferedInLola(), "remote service instance offered in LoLa before it was offered");

    peer.OfferUntil(
        kTtl,
        [&search]() {
            return search.WaitForHandles(1U, 1ms);
        },
        "find service handler did not report the offered remote service");
    RequireRemoteServiceDiscovered();

    peer.Offer(kTtlStop);
    RequireRemoteServiceLost(search, 5s);

    peer.OfferUntil(
        kTtl,
        [&search]() {
            return search.WaitForHandles(1U, 1ms);
        },
        "find service handler did not report the re-offered remote service");
    RequireRemoteServiceDiscovered();

    search.Stop();
    peer.Offer(kTtlStop);
    Require(WaitForLolaOffer(false, 5s), "event module still offers the stopped remote service in LoLa");
    Require(search.NoHandlerCall(1s), "find service handler was called after StopFindService");
}

/// RX: the peer offers before a consumer searches: the search reports the already known service instance.
void RunRxPeerOfferThenSearch()
{
    InitializeRuntime();
    Peer peer{};
    peer.OfferUntil(
        kTtl,
        []() {
            return IsOfferedInLola();
        },
        "peer offer did not reach the event module");

    RemoteServiceSearch search{};
    Require(search.WaitForHandles(1U, 5s), "find service handler did not report the already offered remote service");
    RequireRemoteServiceDiscovered();

    peer.Offer(kTtlStop);
    RequireRemoteServiceLost(search, 5s);
}

/// RX: a peer offer that is not renewed expires after its TTL.
void RunRxPeerOfferTtlExpiry()
{
    InitializeRuntime();
    Peer peer{};
    RemoteServiceSearch search{};
    peer.OfferUntil(
        kShortTtl,
        [&search]() {
            return search.WaitForHandles(1U, 1ms);
        },
        "find service handler did not report the offered remote service");
    Require(WaitForLolaOffer(true, 1s), "event module does not offer the remote service instance in LoLa");

    // No renewal: the offer expires after kShortTtl seconds, the SD daemon checks TTLs once per second.
    RequireRemoteServiceLost(search, std::chrono::seconds{kShortTtl} + 4s);
}

/// TX: a provider offers and stops offering a service instance with the SOME/IP binding: the SD daemon answers
/// FindService messages of the peer accordingly.
void RunTxProvidedServiceOffer()
{
    InitializeRuntime();
    Peer peer{};
    auto skeleton = ProvidedSkeleton::Create(ProvidedServiceInstance());
    Require(skeleton.has_value(), "creating the SOME/IP skeleton failed");
    Require(peer.ProvidedServiceIsNotOffered(1s), "provided service instance offered before OfferService");

    Require(skeleton.value().OfferService().has_value(), "OfferService failed");
    Require(peer.ProvidedServiceIsOffered(10s), "peer does not find the provided service instance");

    skeleton.value().StopOfferService();
    std::this_thread::sleep_for(500ms);
    Require(peer.ProvidedServiceIsNotOffered(2s), "peer still finds the provided service after StopOfferService");

    Require(skeleton.value().OfferService().has_value(), "second OfferService failed");
    Require(peer.ProvidedServiceIsOffered(10s), "peer does not find the re-offered provided service instance");
    skeleton.value().StopOfferService();
}

/// TX: a provider terminates without stopping its offer: the SD daemon stops the offer when the provider's
/// score::message_passing connection is lost.
void RunTxProviderCrash()
{
    // Fork before any thread exists. Only the child uses mw::com, the parent plays the peer.
    std::array<int, 2U> offered_pipe{};
    Require(::pipe(offered_pipe.data()) == 0, "creating pipe failed");
    const pid_t provider = ::fork();
    Require(provider >= 0, "fork failed");
    if (provider == 0)
    {
        static_cast<void>(::close(offered_pipe[0]));
        InitializeRuntime();
        auto skeleton = ProvidedSkeleton::Create(ProvidedServiceInstance());
        const char result = (skeleton.has_value() && skeleton.value().OfferService().has_value()) ? '1' : '0';
        static_cast<void>(::write(offered_pipe[1], &result, 1U));
        while (true)
        {
            // Killed by the parent while offering.
            std::this_thread::sleep_for(1s);
        }
    }
    static_cast<void>(::close(offered_pipe[1]));

    const auto kill_provider = [provider]() {
        static_cast<void>(::kill(provider, SIGKILL));
        static_cast<void>(::waitpid(provider, nullptr, 0));
    };
    try
    {
        char result{'0'};
        pollfd descriptor{offered_pipe[0], POLLIN, 0};
        Require(::poll(&descriptor, 1, 10000) == 1, "provider did not report its offer");
        Require((::read(offered_pipe[0], &result, 1U) == 1) && (result == '1'), "provider failed to offer");
        static_cast<void>(::close(offered_pipe[0]));

        Peer peer{};
        Require(peer.ProvidedServiceIsOffered(10s), "peer does not find the provided service instance");

        kill_provider();
        std::this_thread::sleep_for(500ms);
        Require(peer.ProvidedServiceIsNotOffered(2s), "peer still finds the service of the crashed provider");
    }
    catch (...)
    {
        kill_provider();
        throw;
    }
}

void Run(const std::string_view scenario)
{
    if (scenario == "rx-search-never-offered")
    {
        RunRxSearchNeverOffered();
    }
    else if (scenario == "rx-search-then-peer-offer")
    {
        RunRxSearchThenPeerOffer();
    }
    else if (scenario == "rx-peer-offer-then-search")
    {
        RunRxPeerOfferThenSearch();
    }
    else if (scenario == "rx-peer-offer-ttl-expiry")
    {
        RunRxPeerOfferTtlExpiry();
    }
    else if (scenario == "tx-provided-service-offer")
    {
        RunTxProvidedServiceOffer();
    }
    else if (scenario == "tx-provider-crash")
    {
        RunTxProviderCrash();
    }
    else
    {
        throw std::runtime_error{"unknown service discovery scenario"};
    }
}
}  // namespace

int main(const int argc, char* argv[])
{
    if (argc != 2)
    {
        std::cerr << "Usage: someip_sd_test_app <scenario>\n";
        return 2;
    }
    try
    {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): argv is the C entry-point argument array.
        Run(std::string_view{argv[1]});
        std::cout << "PASSED\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAILED: " << error.what() << '\n';
        return 1;
    }
}
