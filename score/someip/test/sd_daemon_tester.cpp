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

// Component integration test of the SD daemon: the test runs the SD daemon process and plays both of its
// score::message_passing peers, local clients (SD control protocol) and the routing module (routing control protocol).
// No remote SOME/IP-SD node is involved.

#include "score/message_passing/client_factory.h"
#include "score/message_passing/i_client_connection.h"
#include "score/message_passing/i_server.h"
#include "score/message_passing/i_server_connection.h"
#include "score/message_passing/server_factory.h"
#include "score/message_passing/server_types.h"
#include "score/message_passing/service_protocol_config.h"
#include "score/someip/routing_control_protocol/routing_control_protocol.h"
#include "score/someip/sd_control_protocol/sd_control_protocol.h"

#include <score/span.hpp>

#include <spawn.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <signal.h>

#include <array>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <iostream>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

extern char** environ;

namespace
{
namespace control = score::someip::sd_control_protocol;
namespace routing = score::someip::routing_control_protocol;
using score::message_passing::IClientConnection;
using score::message_passing::IServerConnection;
using namespace std::chrono_literals;

constexpr auto kSdDaemon{"/opt/someip_sd_daemon/bin/someip_sd_daemon"};
constexpr auto kConfiguration{"/opt/someip_sd_daemon/etc/sd_daemon_test_config.json"};
constexpr auto kSdDaemonTester{"/opt/someip_sd_daemon/bin/sd_daemon_tester"};
constexpr auto kOfferingClientRole{"--offering-client"};

// Service instances, see //score/someip/sd_daemon/testing:sd_daemon_test_config.json.
constexpr std::uint16_t kConsumedService{0x1234U};
constexpr std::uint16_t kConsumedInstance{0x5678U};
constexpr std::uint8_t kConsumedMajor{1U};
constexpr std::uint16_t kProvidedService{0x2345U};
constexpr std::uint16_t kProvidedInstance{0x0001U};
constexpr std::uint8_t kProvidedMajor{2U};
constexpr std::uint16_t kProvidedPort{30620U};
constexpr std::uint16_t kProvidedField{0x8001U};
constexpr std::uint16_t kProvidedEvent{0x8002U};
constexpr std::uint16_t kUnconfiguredService{0x9999U};

void Require(const bool condition, const std::string& message)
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
        std::this_thread::sleep_for(10ms);
    }
    return condition();
}

// ---------------------------------------------------------------------------------------------------------------------
// Processes
// ---------------------------------------------------------------------------------------------------------------------

std::string Describe(const int status)
{
    if (WIFEXITED(status))
    {
        return "exit code " + std::to_string(WEXITSTATUS(status));
    }
    if (WIFSIGNALED(status))
    {
        return "signal " + std::to_string(WTERMSIG(status));
    }
    return "status " + std::to_string(status);
}

/// A child process, spawned instead of forked, since the test process already runs message passing threads.
class Process
{
  public:
    explicit Process(std::vector<std::string> arguments)
    {
        std::vector<char*> argv{};
        for (auto& argument : arguments)
        {
            argv.push_back(argument.data());
        }
        argv.push_back(nullptr);
        const int result = ::posix_spawn(&pid_, argv.front(), nullptr, nullptr, argv.data(), environ);
        Require(result == 0, "spawning " + arguments.front() + " failed with error " + std::to_string(result));
    }

    ~Process()
    {
        if (!status_.has_value())
        {
            static_cast<void>(::kill(pid_, SIGKILL));
            static_cast<void>(::waitpid(pid_, nullptr, 0));
        }
    }
    Process(const Process&) = delete;
    Process& operator=(const Process&) = delete;
    Process(Process&&) = delete;
    Process& operator=(Process&&) = delete;

    void Signal(const int signal_number) const
    {
        Require(::kill(pid_, signal_number) == 0, "signalling process failed");
    }

    /// Returns the wait status once the process terminated within the timeout.
    std::optional<int> WaitForExit(const std::chrono::milliseconds timeout)
    {
        static_cast<void>(WaitUntil(
            [this]() {
                int status{0};
                if (::waitpid(pid_, &status, WNOHANG) == pid_)
                {
                    status_ = status;
                }
                return status_.has_value();
            },
            timeout));
        return status_;
    }

  private:
    pid_t pid_{0};
    std::optional<int> status_{};
};

/// The SD daemon process under test.
class SdDaemon
{
  public:
    SdDaemon() : process_{{kSdDaemon, kConfiguration}} {}

    /// Terminates the SD daemon with the signal and requires it to exit successfully.
    void Terminate(const int signal_number = SIGTERM)
    {
        process_.Signal(signal_number);
        const auto status = process_.WaitForExit(10s);
        Require(status.has_value(), "SD daemon did not terminate");
        Require(WIFEXITED(status.value()) && (WEXITSTATUS(status.value()) == 0),
                "SD daemon terminated with " + Describe(status.value()));
    }

  private:
    Process process_;
};

// ---------------------------------------------------------------------------------------------------------------------
// Routing module
// ---------------------------------------------------------------------------------------------------------------------

/// Plays the routing module: accepts the routing control connection of the SD daemon and records its routing commands.
class FakeRoutingModule
{
  public:
    FakeRoutingModule()
    {
        const score::message_passing::ServiceProtocolConfig protocol_config{
            routing::kServiceIdentifier, routing::kMaxMessageSize, 0U, 0U};
        server_ = factory_.Create(protocol_config, score::message_passing::IServerFactory::ServerConfig{16U, 2U, 0U});
        Require(server_ != nullptr, "creating the routing module server failed");
        const auto result = server_->StartListening(
            [this](IServerConnection&) -> score::cpp::expected<score::message_passing::UserData, score::os::Error> {
                Update([this]() {
                    ++connects_;
                });
                return score::message_passing::UserData{std::in_place_type<std::uintptr_t>, 1U};
            },
            [this](IServerConnection&) {
                Update([this]() {
                    ++disconnects_;
                });
            },
            [this](IServerConnection&,
                   const score::cpp::span<const std::uint8_t> data) -> score::cpp::expected_blank<score::os::Error> {
                const auto command = routing::Decode(data);
                Update([this, &command]() {
                    if (command.has_value())
                    {
                        commands_.push_back(command.value());
                    }
                    else
                    {
                        ++invalid_commands_;
                    }
                });
                return {};
            },
            [](IServerConnection&,
               score::cpp::span<const std::uint8_t>) -> score::cpp::expected_blank<score::os::Error> {
                return score::cpp::make_unexpected(score::os::Error::createFromErrno(ENOTSUP));
            });
        Require(result.has_value(), "listening for routing commands failed");
    }

    ~FakeRoutingModule()
    {
        server_->StopListening();
    }
    FakeRoutingModule(const FakeRoutingModule&) = delete;
    FakeRoutingModule& operator=(const FakeRoutingModule&) = delete;
    FakeRoutingModule(FakeRoutingModule&&) = delete;
    FakeRoutingModule& operator=(FakeRoutingModule&&) = delete;

    void RequireConnected(const std::chrono::milliseconds timeout)
    {
        Require(Wait(
                    [this]() {
                        return connects_ > disconnects_;
                    },
                    timeout),
                "SD daemon did not connect to the routing module");
    }

    void RequireDisconnected(const std::chrono::milliseconds timeout)
    {
        Require(Wait(
                    [this]() {
                        return (connects_ > 0U) && (connects_ == disconnects_);
                    },
                    timeout),
                "SD daemon did not disconnect from the routing module");
    }

    /// Requires the next routing command to have the opcode, service and instance.
    routing::Message RequireCommand(const routing::Opcode opcode,
                                    const std::uint16_t service,
                                    const std::uint16_t instance,
                                    const std::chrono::milliseconds timeout = 5s)
    {
        std::unique_lock<std::mutex> lock{mutex_};
        Require(changed_.wait_for(lock,
                                  timeout,
                                  [this]() {
                                      return !commands_.empty();
                                  }),
                "no routing command " + std::to_string(static_cast<unsigned>(opcode)) + " received");
        const auto command = commands_.front();
        commands_.pop_front();
        Require((command.opcode == opcode) && (command.service == service) && (command.instance == instance),
                "routing command " + std::to_string(static_cast<unsigned>(command.opcode)) + " for service " +
                    std::to_string(command.service) + " received instead of " +
                    std::to_string(static_cast<unsigned>(opcode)) + " for service " + std::to_string(service));
        return command;
    }

    /// Requires that no routing command arrives within the duration.
    void RequireNoCommand(const std::chrono::milliseconds duration)
    {
        std::unique_lock<std::mutex> lock{mutex_};
        const bool received = changed_.wait_for(lock, duration, [this]() {
            return !commands_.empty();
        });
        if (received)
        {
            throw std::runtime_error{"unexpected routing command " +
                                     std::to_string(static_cast<unsigned>(commands_.front().opcode)) + " for service " +
                                     std::to_string(commands_.front().service)};
        }
    }

    void RequireNoInvalidCommand()
    {
        std::lock_guard<std::mutex> lock{mutex_};
        Require(invalid_commands_ == 0U, "the SD daemon sent routing commands that cannot be decoded");
    }

  private:
    template <typename Change>
    void Update(const Change& change)
    {
        {
            std::lock_guard<std::mutex> lock{mutex_};
            change();
        }
        changed_.notify_all();
    }

    template <typename Condition>
    bool Wait(const Condition& condition, const std::chrono::milliseconds timeout)
    {
        std::unique_lock<std::mutex> lock{mutex_};
        return changed_.wait_for(lock, timeout, condition);
    }

    std::mutex mutex_{};
    std::condition_variable changed_{};
    std::deque<routing::Message> commands_{};
    std::size_t invalid_commands_{0U};
    std::size_t connects_{0U};
    std::size_t disconnects_{0U};
    score::message_passing::ServerFactory factory_{};
    score::cpp::pmr::unique_ptr<score::message_passing::IServer> server_{};
};

/// Terminates the SD daemon and requires it to announce its shutdown as last routing command.
void RequireGracefulShutdown(SdDaemon& daemon, FakeRoutingModule& routing_module, const int signal_number = SIGTERM)
{
    daemon.Terminate(signal_number);
    static_cast<void>(routing_module.RequireCommand(routing::Opcode::kShutdown, 0U, 0U));
    routing_module.RequireDisconnected(5s);
    routing_module.RequireNoInvalidCommand();
}

// ---------------------------------------------------------------------------------------------------------------------
// Local client
// ---------------------------------------------------------------------------------------------------------------------

control::Message ServiceMessage(const control::Opcode opcode,
                                const std::uint16_t service,
                                const std::uint16_t instance,
                                const std::uint8_t major)
{
    control::Message message{};
    message.opcode = opcode;
    message.service = service;
    message.instance = instance;
    message.major = major;
    return message;
}

control::Message ProvidedServiceMessage(const control::Opcode opcode)
{
    return ServiceMessage(opcode, kProvidedService, kProvidedInstance, kProvidedMajor);
}

control::Message ConsumedServiceMessage(const control::Opcode opcode)
{
    return ServiceMessage(opcode, kConsumedService, kConsumedInstance, kConsumedMajor);
}

/// A local client of the SD daemon, registered on construction.
class SdClient
{
  public:
    SdClient()
    {
        const score::message_passing::ServiceProtocolConfig config{
            control::kServiceIdentifier, control::kMessageSize, control::kMessageSize, control::kMessageSize};
        connection_ =
            factory_.Create(config, score::message_passing::IClientFactory::ClientConfig{0U, 8U, false, false, false});
        Require(connection_ != nullptr, "creating the SD control client failed");
        connection_->Start([](const IClientConnection::State) noexcept {},
                           [this](const score::cpp::span<const std::uint8_t> data) noexcept {
                               OnNotify(data);
                           });
        Require(WaitUntil(
                    [this]() {
                        return connection_->GetState() == IClientConnection::State::kReady;
                    },
                    10s),
                "SD daemon not reachable");

        control::Message registration{};
        registration.opcode = control::Opcode::kRegister;
        const auto request = control::Encode(registration);
        Require(request.has_value(), "encoding the register request failed");
        std::array<std::uint8_t, control::kMessageSize> reply_buffer{};
        const auto reply = connection_->SendWaitReply(request.value(), reply_buffer);
        Require(reply.has_value(), "registering at the SD daemon failed");
        const auto decoded = control::Decode(reply.value());
        Require(decoded.has_value() && (decoded.value().opcode == control::Opcode::kRegister),
                "invalid register reply");
        client_id_ = decoded.value().client_id;
    }

    ~SdClient()
    {
        Disconnect();
    }
    SdClient(const SdClient&) = delete;
    SdClient& operator=(const SdClient&) = delete;
    SdClient(SdClient&&) = delete;
    SdClient& operator=(SdClient&&) = delete;

    std::uint16_t ClientId() const
    {
        return client_id_;
    }

    void Send(control::Message message)
    {
        message.client_id = client_id_;
        const auto encoded = control::Encode(message);
        Require(encoded.has_value(), "encoding the SD control message failed");
        SendRaw(encoded.value());
    }

    void SendRaw(const score::cpp::span<const std::uint8_t> bytes)
    {
        Require(connection_->Send(bytes).has_value(), "sending the SD control message failed");
    }

    /// Requires that the SD daemon sends no notification within the duration.
    void RequireNoNotification(const std::chrono::milliseconds duration)
    {
        std::unique_lock<std::mutex> lock{mutex_};
        const bool notified = changed_.wait_for(lock, duration, [this]() {
            return !notifications_.empty();
        });
        if (notified)
        {
            throw std::runtime_error{"unexpected notification " +
                                     std::to_string(static_cast<unsigned>(notifications_.front().opcode)) +
                                     " for service " + std::to_string(notifications_.front().service)};
        }
    }

    void Disconnect()
    {
        if (connection_ == nullptr)
        {
            return;
        }
        connection_->Stop();
        static_cast<void>(WaitUntil(
            [this]() {
                return connection_->GetState() == IClientConnection::State::kStopped;
            },
            2s));
        connection_.reset();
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

    std::mutex mutex_{};
    std::condition_variable changed_{};
    std::deque<control::Message> notifications_{};
    score::message_passing::ClientFactory factory_{};
    score::cpp::pmr::unique_ptr<IClientConnection> connection_{};
    std::uint16_t client_id_{0U};
};

/// Requires the routing command of an offer of the provided service instance, filled from the configuration.
void RequireLocalServiceAdded(FakeRoutingModule& routing_module)
{
    const auto command =
        routing_module.RequireCommand(routing::Opcode::kAddLocalService, kProvidedService, kProvidedInstance);
    Require(command.local_port == kProvidedPort, "local service with wrong local port");
    Require(command.major == kProvidedMajor, "local service with wrong major version");
    Require(std::vector<std::uint16_t>(command.events.begin(), command.events.end()) ==
                std::vector<std::uint16_t>{kProvidedField, kProvidedEvent},
            "local service with wrong events");
    Require(std::vector<std::uint16_t>(command.fields.begin(), command.fields.end()) ==
                std::vector<std::uint16_t>{kProvidedField},
            "local service with wrong fields");
    Require((command.remote_port == 0U) && (command.remote_ip == routing::Ipv4Address{}) && (command.event == 0U),
            "local service with remote parameters");
}

void RequireLocalServiceRemoved(FakeRoutingModule& routing_module)
{
    static_cast<void>(
        routing_module.RequireCommand(routing::Opcode::kRemoveLocalService, kProvidedService, kProvidedInstance));
}

// ---------------------------------------------------------------------------------------------------------------------
// Scenarios
// ---------------------------------------------------------------------------------------------------------------------

/// The SD daemon connects to the routing module, accepts clients and announces its shutdown on SIGTERM and SIGINT.
void RunStartupAndShutdown()
{
    FakeRoutingModule routing_module{};
    for (const int signal_number : {SIGTERM, SIGINT})
    {
        SdDaemon daemon{};
        routing_module.RequireConnected(10s);
        SdClient client{};
        routing_module.RequireNoCommand(500ms);
        RequireGracefulShutdown(daemon, routing_module, signal_number);
    }
}

/// The SD daemon terminates with an error if it is started without its configuration file argument.
void RunStartupFailure()
{
    Process without_configuration{{kSdDaemon}};
    const auto status = without_configuration.WaitForExit(10s);
    Require(status.has_value(), "SD daemon without configuration did not terminate");
    Require(!(WIFEXITED(status.value()) && (WEXITSTATUS(status.value()) == 0)),
            "SD daemon without configuration terminated successfully");
}

/// Every client connection gets its own client id, also a connection of a client that connects again.
void RunClientRegistration()
{
    FakeRoutingModule routing_module{};
    SdDaemon daemon{};
    routing_module.RequireConnected(10s);

    std::set<std::uint16_t> client_ids{};
    {
        SdClient first{};
        SdClient second{};
        SdClient third{};
        client_ids = {first.ClientId(), second.ClientId(), third.ClientId()};
        Require(client_ids.size() == 3U, "concurrent clients got the same client id");
    }
    SdClient reconnected{};
    Require(client_ids.count(reconnected.ClientId()) == 0U, "a new client connection got a client id used before");
    RequireGracefulShutdown(daemon, routing_module);
}

/// A client searching a service instance which is never offered is not notified, and neither the search nor its
/// release leads to a routing command.
void RunRequestServiceNeverOffered()
{
    FakeRoutingModule routing_module{};
    SdDaemon daemon{};
    routing_module.RequireConnected(10s);
    SdClient client{};

    client.Send(ConsumedServiceMessage(control::Opcode::kRequestService));
    client.RequireNoNotification(3s);
    client.Send(ConsumedServiceMessage(control::Opcode::kReleaseService));
    client.RequireNoNotification(1s);
    routing_module.RequireNoCommand(0ms);
    RequireGracefulShutdown(daemon, routing_module);
}

/// Offers of a client lead to routing commands for local services, filled from the configuration. Repeated offers and
/// stops of offers that were not made are ignored, as is the offer of a service instance that is not configured.
void RunOfferService()
{
    FakeRoutingModule routing_module{};
    SdDaemon daemon{};
    routing_module.RequireConnected(10s);
    SdClient client{};

    client.Send(ServiceMessage(control::Opcode::kOfferService, kUnconfiguredService, kProvidedInstance, 1U));
    routing_module.RequireNoCommand(1s);

    client.Send(ProvidedServiceMessage(control::Opcode::kOfferService));
    RequireLocalServiceAdded(routing_module);
    client.Send(ProvidedServiceMessage(control::Opcode::kOfferService));
    routing_module.RequireNoCommand(1s);

    client.Send(ProvidedServiceMessage(control::Opcode::kStopOfferService));
    RequireLocalServiceRemoved(routing_module);
    client.Send(ProvidedServiceMessage(control::Opcode::kStopOfferService));
    routing_module.RequireNoCommand(1s);

    client.Send(ProvidedServiceMessage(control::Opcode::kOfferService));
    RequireLocalServiceAdded(routing_module);
    client.Send(ProvidedServiceMessage(control::Opcode::kStopOfferService));
    RequireLocalServiceRemoved(routing_module);
    RequireGracefulShutdown(daemon, routing_module);
}

/// The offers of a client end when it disconnects or crashes, afterwards another client can offer the service
/// instance.
void RunClientDisconnect()
{
    FakeRoutingModule routing_module{};
    SdDaemon daemon{};
    routing_module.RequireConnected(10s);

    {
        SdClient client{};
        client.Send(ProvidedServiceMessage(control::Opcode::kOfferService));
        RequireLocalServiceAdded(routing_module);
    }
    RequireLocalServiceRemoved(routing_module);

    {
        Process offering_client{{kSdDaemonTester, kOfferingClientRole}};
        RequireLocalServiceAdded(routing_module);
        offering_client.Signal(SIGKILL);
        Require(offering_client.WaitForExit(5s).has_value(), "offering client did not terminate");
    }
    RequireLocalServiceRemoved(routing_module);

    SdClient client{};
    client.Send(ProvidedServiceMessage(control::Opcode::kOfferService));
    RequireLocalServiceAdded(routing_module);
    client.Send(ProvidedServiceMessage(control::Opcode::kStopOfferService));
    RequireLocalServiceRemoved(routing_module);
    RequireGracefulShutdown(daemon, routing_module);
}

/// Messages that cannot be decoded or carry an opcode not sent by clients are dropped; the client stays connected.
void RunInvalidClientMessage()
{
    FakeRoutingModule routing_module{};
    SdDaemon daemon{};
    routing_module.RequireConnected(10s);
    SdClient client{};

    const auto valid = control::Encode(ProvidedServiceMessage(control::Opcode::kOfferService));
    Require(valid.has_value(), "encoding the offer failed");
    const auto modified = [&valid](const std::size_t offset, const std::uint8_t value) {
        auto bytes = valid.value();
        bytes.at(offset) = value;
        return bytes;
    };
    const std::vector<control::Buffer> undecodable{
        modified(0U, control::kProtocolVersion + 1U),  // unsupported version
        modified(1U, 0x7FU),                           // unknown opcode
        modified(7U, 2U),                              // invalid flag
    };
    const std::vector<control::Buffer> not_sent_by_clients{
        modified(1U, static_cast<std::uint8_t>(control::Opcode::kAvailability)),
        modified(1U, static_cast<std::uint8_t>(control::Opcode::kRegister)),
    };
    client.SendRaw(score::cpp::span<const std::uint8_t>{valid.value().data(), control::kMessageSize - 1U});
    for (const auto& message : undecodable)
    {
        client.SendRaw(message);
    }
    for (const auto& message : not_sent_by_clients)
    {
        client.SendRaw(message);
    }
    routing_module.RequireNoCommand(1s);

    client.Send(ProvidedServiceMessage(control::Opcode::kOfferService));
    RequireLocalServiceAdded(routing_module);
    client.Send(ProvidedServiceMessage(control::Opcode::kStopOfferService));
    RequireLocalServiceRemoved(routing_module);
    RequireGracefulShutdown(daemon, routing_module);
}

/// Without the routing module, the SD daemon serves clients and drops routing commands; once the routing module is
/// available, routing commands are delivered.
void RunRoutingModuleUnavailable()
{
    SdDaemon daemon{};
    SdClient client{};
    client.Send(ProvidedServiceMessage(control::Opcode::kOfferService));
    client.Send(ConsumedServiceMessage(control::Opcode::kRequestService));
    std::this_thread::sleep_for(1s);
    client.Send(ProvidedServiceMessage(control::Opcode::kStopOfferService));
    client.Send(ConsumedServiceMessage(control::Opcode::kReleaseService));
    client.RequireNoNotification(1s);

    FakeRoutingModule routing_module{};
    routing_module.RequireConnected(15s);
    routing_module.RequireNoCommand(1s);
    client.Send(ProvidedServiceMessage(control::Opcode::kOfferService));
    RequireLocalServiceAdded(routing_module);
    client.Send(ProvidedServiceMessage(control::Opcode::kStopOfferService));
    RequireLocalServiceRemoved(routing_module);
    RequireGracefulShutdown(daemon, routing_module);
}

/// Helper process for RunClientDisconnect: offers the provided service instance until it is killed.
[[noreturn]] void RunOfferingClient()
{
    SdClient client{};
    client.Send(ProvidedServiceMessage(control::Opcode::kOfferService));
    while (true)
    {
        std::this_thread::sleep_for(1s);
    }
}

void Run(const std::string_view scenario)
{
    if (scenario == "startup-and-shutdown")
    {
        RunStartupAndShutdown();
    }
    else if (scenario == "startup-failure")
    {
        RunStartupFailure();
    }
    else if (scenario == "client-registration")
    {
        RunClientRegistration();
    }
    else if (scenario == "request-service-never-offered")
    {
        RunRequestServiceNeverOffered();
    }
    else if (scenario == "offer-service")
    {
        RunOfferService();
    }
    else if (scenario == "client-disconnect")
    {
        RunClientDisconnect();
    }
    else if (scenario == "invalid-client-message")
    {
        RunInvalidClientMessage();
    }
    else if (scenario == "routing-module-unavailable")
    {
        RunRoutingModuleUnavailable();
    }
    else if (scenario == kOfferingClientRole)
    {
        RunOfferingClient();
    }
    else
    {
        throw std::runtime_error{"unknown SD daemon scenario"};
    }
}

}  // namespace

int main(const int argc, char* argv[])
{
    if (argc != 2)
    {
        std::cerr << "Usage: sd_daemon_tester <scenario>\n";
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
