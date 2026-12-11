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

// Stand-in for the SD daemon, with hardcoded routes, and for the remote ECU. It starts App1 and App2, waits for
// event_A from App1 on UDP, then sends event_B over UDP until both applications have received it.

#include "score/someip/routing_control_protocol/routing_control_protocol.h"

#include "score/message_passing/client_factory.h"

#include <arpa/inet.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include <csignal>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <exception>
#include <iostream>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <thread>
#include <vector>

extern char** environ;

namespace
{
namespace protocol = score::someip::routing_control_protocol;
using namespace std::chrono_literals;

constexpr std::uint16_t kServiceA{0x1001U};
constexpr std::uint16_t kEventA{0x8001U};
constexpr std::uint16_t kServiceB{0x2002U};
constexpr std::uint16_t kEventB{0x8002U};
constexpr std::uint16_t kInstance{1U};
constexpr std::uint8_t kMajor{1U};
constexpr std::uint16_t kLocalPort{32000U};
constexpr std::uint16_t kRemotePort{32001U};

void Require(const bool condition, const char* const message)
{
    if (!condition)
    {
        throw std::runtime_error{message};
    }
}

class Application
{
  public:
    explicit Application(const char* const path)
    {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast): posix_spawn takes non-const argument strings.
        std::array<char*, 2U> arguments{const_cast<char*>(path), nullptr};
        Require(::posix_spawn(&pid_, path, nullptr, nullptr, arguments.data(), environ) == 0,
                "starting application failed");
    }
    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;
    Application(Application&&) = delete;
    Application& operator=(Application&&) = delete;
    ~Application()
    {
        if (!exit_code_.has_value())
        {
            static_cast<void>(::kill(pid_, SIGTERM));
            static_cast<void>(::waitpid(pid_, nullptr, 0));
        }
    }

    bool HasExited()
    {
        if (!exit_code_.has_value())
        {
            int status{0};
            if (::waitpid(pid_, &status, WNOHANG) == pid_)
            {
                exit_code_ = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
            }
        }
        return exit_code_.has_value();
    }

    bool Succeeded() const
    {
        return exit_code_.has_value() && (exit_code_.value() == 0);
    }

  private:
    pid_t pid_{0};
    std::optional<int> exit_code_{};
};

void SendCommand(score::message_passing::IClientConnection& connection, const protocol::Message& command)
{
    std::array<std::uint8_t, protocol::kMaxMessageSize> buffer{};
    const auto size = protocol::Encode(command, buffer);
    Require(size.has_value(), "encoding routing command failed");
    Require(connection.Send(score::cpp::span<const std::uint8_t>{buffer.data(), size.value()}).has_value(),
            "sending routing command failed");
}

std::vector<std::uint8_t> Notification(const std::uint16_t service,
                                       const std::uint16_t event,
                                       const std::vector<std::uint8_t>& payload)
{
    const auto length = static_cast<std::uint32_t>(payload.size() + 8U);
    std::vector<std::uint8_t> bytes{static_cast<std::uint8_t>(service >> 8U),
                                    static_cast<std::uint8_t>(service),
                                    static_cast<std::uint8_t>(event >> 8U),
                                    static_cast<std::uint8_t>(event),
                                    static_cast<std::uint8_t>(length >> 24U),
                                    static_cast<std::uint8_t>(length >> 16U),
                                    static_cast<std::uint8_t>(length >> 8U),
                                    static_cast<std::uint8_t>(length),
                                    0U,
                                    0U,
                                    0U,
                                    1U,
                                    1U,
                                    kMajor,
                                    2U,
                                    0U};
    bytes.insert(bytes.end(), payload.cbegin(), payload.cend());
    return bytes;
}

int OpenSocket(const std::uint16_t port)
{
    const int socket = ::socket(AF_INET, SOCK_DGRAM, 0);
    Require(socket >= 0, "creating UDP socket failed");
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(port);
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): POSIX socket APIs take sockaddr for IPv4 sockets.
    Require(::bind(socket, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0,
            "binding UDP socket failed");
    return socket;
}

void SendDatagram(const int socket, const std::vector<std::uint8_t>& bytes)
{
    sockaddr_in destination{};
    destination.sin_family = AF_INET;
    destination.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    destination.sin_port = htons(kLocalPort);
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): POSIX socket APIs take sockaddr for IPv4 sockets.
    Require(::sendto(socket,
                     bytes.data(),
                     bytes.size(),
                     0,
                     reinterpret_cast<const sockaddr*>(&destination),
                     sizeof(destination)) == static_cast<ssize_t>(bytes.size()),
            "sending UDP notification failed");
}

/// Returns whether the expected event_A notification arrived; header fields set by the routing module are ignored.
bool ReceiveEventA(const int socket, const std::vector<std::uint8_t>& payload)
{
    const auto expected = Notification(kServiceA, kEventA, payload);
    std::array<std::uint8_t, 1500U> received{};
    const auto size = ::recv(socket, received.data(), received.size(), MSG_DONTWAIT);
    return (size == static_cast<ssize_t>(expected.size())) &&
           std::equal(expected.cbegin(), std::next(expected.cbegin(), 8), received.cbegin()) &&
           (received.at(14U) == 2U) &&
           std::equal(std::next(expected.cbegin(), 16), expected.cend(), std::next(received.cbegin(), 16));
}

auto ConnectToRoutingModule(score::message_passing::ClientFactory& factory)
{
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
    return connection;
}

void Run()
{
    Application app1{"/opt/someip_routing/bin/app1"};
    Application app2{"/opt/someip_routing/bin/app2"};
    score::message_passing::ClientFactory factory{};
    auto connection = ConnectToRoutingModule(factory);
    const int socket = OpenSocket(kRemotePort);

    // Tx route: App1 provides service 0x1001 and the remote ECU subscribes to event_A.
    protocol::Message local_service{};
    local_service.opcode = protocol::Opcode::kAddLocalService;
    local_service.service = kServiceA;
    local_service.instance = kInstance;
    local_service.local_port = kLocalPort;
    local_service.major = kMajor;
    local_service.events.push_back(kEventA);
    SendCommand(*connection, local_service);
    protocol::Message remote_subscription{};
    remote_subscription.opcode = protocol::Opcode::kAddRemoteSubscription;
    remote_subscription.service = kServiceA;
    remote_subscription.instance = kInstance;
    remote_subscription.event = kEventA;
    remote_subscription.remote_ip = {127U, 0U, 0U, 1U};
    remote_subscription.remote_port = kRemotePort;
    SendCommand(*connection, remote_subscription);

    const std::vector<std::uint8_t> payload_a{0xA1U, 0xA2U, 0xA3U};
    bool received_a{false};
    const auto a_deadline = std::chrono::steady_clock::now() + 10s;
    while (!received_a && (std::chrono::steady_clock::now() < a_deadline))
    {
        received_a = ReceiveEventA(socket, payload_a);
        if (!received_a)
        {
            std::this_thread::sleep_for(10ms);
        }
    }
    Require(received_a, "event_A from App1 did not reach the remote ECU");
    std::cout << "Remote ECU received event_A\n";

    // Rx route: the remote ECU provides service 0x2002; App1 and App2 subscribe to event_B.
    protocol::Message remote_service{};
    remote_service.opcode = protocol::Opcode::kAddRemoteService;
    remote_service.service = kServiceB;
    remote_service.instance = kInstance;
    remote_service.local_port = kLocalPort;
    remote_service.remote_ip = {127U, 0U, 0U, 1U};
    remote_service.remote_port = kRemotePort;
    remote_service.events.push_back(kEventB);
    SendCommand(*connection, remote_service);
    protocol::Message local_subscription{};
    local_subscription.opcode = protocol::Opcode::kAddLocalSubscription;
    local_subscription.service = kServiceB;
    local_subscription.instance = kInstance;
    local_subscription.event = kEventB;
    SendCommand(*connection, local_subscription);

    const auto event_b = Notification(kServiceB, kEventB, {0xB1U, 0xB2U, 0xB3U});
    const auto b_deadline = std::chrono::steady_clock::now() + 10s;
    while (!(app1.HasExited() && app2.HasExited()) && (std::chrono::steady_clock::now() < b_deadline))
    {
        SendDatagram(socket, event_b);
        std::array<std::uint8_t, 1500U> drained{};
        while (::recv(socket, drained.data(), drained.size(), MSG_DONTWAIT) > 0)
        {
        }
        std::this_thread::sleep_for(50ms);
    }
    ::close(socket);
    connection->Stop();
    Require(app1.Succeeded(), "App1 did not receive event_B");
    Require(app2.Succeeded(), "App2 did not receive event_B");
}

}  // namespace

int main()
{
    try
    {
        Run();
        std::cout << "Configuration concept exchange passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
