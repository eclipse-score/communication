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

// Publishes LoLa samples that the routing module forwards as UDP notifications, and measures the CPU time of the
// module thread, the other io-sock threads and this process per measurement window.

#include "score/someip/benchmark/cpu_sampler.h"
#include "score/someip/routing_control_protocol/routing_control_protocol.h"
#include "score/someip/routing_module/lola_mapping/lola_mapping.h"

#include "score/filesystem/path.h"
#include "score/message_passing/client_factory.h"
#include "score/mw/com/runtime.h"
#include "score/mw/com/runtime_configuration.h"
#include "score/mw/com/types.h"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <sys/socket.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace
{
namespace protocol = score::someip::routing_control_protocol;
namespace com = score::mw::com;
using score::someip::benchmark::CpuCount;
using score::someip::benchmark::CpuPerGroup;
using score::someip::benchmark::CpuSampler;
using score::someip::benchmark::CpuSnapshot;
using score::someip::routing_module::EventSample;
using score::someip::routing_module::kMaxPayloadSize;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

constexpr std::uint16_t kService{0xB000U};
constexpr std::uint16_t kInstance{1U};
constexpr std::uint16_t kEvent{0x8001U};
constexpr std::uint16_t kLocalPort{30509U};
constexpr std::uint8_t kMajorVersion{1U};

struct Run
{
    std::uint32_t payload{0U};
    std::uint32_t rate_hz{0U};
    std::uint32_t duration_s{0U};
};

struct Options
{
    std::string label{"iosock"};
    std::string mw_com_config{};
    protocol::Ipv4Address destination_ip{127U, 0U, 0U, 1U};
    std::uint16_t destination_port{30510U};
    std::string interface{};
    std::uint32_t baseline_s{5U};
    std::uint32_t warmup_s{1U};
    std::int32_t module_tid{0};
    std::vector<Run> runs{};
};

struct Counters
{
    std::uint64_t published{0U};
    std::uint64_t allocate_failed{0U};
    std::uint64_t send_failed{0U};
};

struct InterfaceCounters
{
    std::uint64_t packets{0U};
    std::uint64_t errors{0U};
};

void Require(const bool condition, const std::string& message)
{
    if (!condition)
    {
        throw std::runtime_error{message};
    }
}

constexpr std::string_view kUsage{
    "usage: someip_tx_benchmark --run <payload>:<rate_hz>:<seconds> [--run ...]\n"
    "  [--destination <ipv4>:<port>] [--interface <name>] [--label <name>]\n"
    "  [--baseline <seconds>] [--warmup <seconds>] [--module-tid <tid>] [--mw-com-config <path>]\n"};

std::uint32_t ParseNumber(const std::string_view text)
{
    Require(!text.empty() && (text.size() <= 9U) &&
                std::all_of(text.begin(),
                            text.end(),
                            [](const char c) {
                                return (c >= '0') && (c <= '9');
                            }),
            "invalid number: " + std::string{text});
    return static_cast<std::uint32_t>(std::stoul(std::string{text}));
}

Run ParseRun(const std::string_view text)
{
    const auto first = text.find(':');
    const auto second = text.find(':', first + 1U);
    Require((first != std::string_view::npos) && (second != std::string_view::npos),
            "invalid run: " + std::string{text});
    Run run{ParseNumber(text.substr(0U, first)),
            ParseNumber(text.substr(first + 1U, second - first - 1U)),
            ParseNumber(text.substr(second + 1U))};
    Require((run.payload <= kMaxPayloadSize) && (run.rate_hz > 0U) && (run.duration_s > 0U),
            "run out of range: " + std::string{text});
    return run;
}

Options ParseOptions(const std::vector<std::string_view>& arguments)
{
    Options options{};
    const std::string_view program = arguments.front();
    const auto slash = program.rfind('/');
    options.mw_com_config =
        std::string{(slash == std::string_view::npos) ? std::string_view{"."} : program.substr(0U, slash)} +
        "/../etc/mw_com_config.json";
    for (std::size_t index = 1U; index < arguments.size(); ++index)
    {
        const std::string_view option = arguments.at(index);
        Require(index + 1U < arguments.size(), "missing value for " + std::string{option});
        const std::string_view value = arguments.at(++index);
        if (option == "--run")
        {
            options.runs.push_back(ParseRun(value));
        }
        else if (option == "--destination")
        {
            const auto colon = value.find(':');
            Require(colon != std::string_view::npos, "invalid destination: " + std::string{value});
            const std::string address{value.substr(0U, colon)};
            Require(::inet_pton(AF_INET, address.c_str(), options.destination_ip.data()) == 1,
                    "invalid destination address: " + address);
            const auto port = ParseNumber(value.substr(colon + 1U));
            Require((port > 0U) && (port <= 0xFFFFU), "invalid destination port");
            options.destination_port = static_cast<std::uint16_t>(port);
        }
        else if (option == "--interface")
        {
            options.interface = value;
        }
        else if (option == "--label")
        {
            options.label = value;
        }
        else if (option == "--baseline")
        {
            options.baseline_s = ParseNumber(value);
        }
        else if (option == "--warmup")
        {
            options.warmup_s = ParseNumber(value);
        }
        else if (option == "--module-tid")
        {
            options.module_tid = static_cast<std::int32_t>(ParseNumber(value));
        }
        else if (option == "--mw-com-config")
        {
            options.mw_com_config = value;
        }
        else
        {
            throw std::runtime_error{"unknown option " + std::string{option}};
        }
    }
    Require(!options.runs.empty(), "at least one --run is required");
    return options;
}

/// Output counters of the network interface; zero if the interface is not found.
InterfaceCounters ReadInterface(const std::string& name)
{
    InterfaceCounters counters{};
    ifaddrs* addresses{nullptr};
    if (name.empty() || (::getifaddrs(&addresses) != 0))
    {
        return counters;
    }
    for (const ifaddrs* entry = addresses; entry != nullptr; entry = entry->ifa_next)
    {
        if ((entry->ifa_addr != nullptr) && (entry->ifa_addr->sa_family == AF_LINK) && (entry->ifa_data != nullptr) &&
            (name == entry->ifa_name))
        {
            const auto* const data = static_cast<const if_data*>(entry->ifa_data);
            counters.packets = data->ifi_opackets;
            counters.errors = data->ifi_oerrors;
        }
    }
    ::freeifaddrs(addresses);
    return counters;
}

void SendCommand(score::message_passing::IClientConnection& connection, const protocol::Message& command)
{
    std::array<std::uint8_t, protocol::kMaxMessageSize> buffer{};
    const auto size = protocol::Encode(command, buffer);
    Require(size.has_value(), "encoding routing command failed");
    Require(connection.Send(score::cpp::span<const std::uint8_t>{buffer.data(), size.value()}).has_value(),
            "sending routing command failed");
}

void Publish(com::GenericSkeletonEvent& event,
             const std::uint32_t payload,
             const std::uint32_t sequence,
             Counters& counters)
{
    auto allocation = event.Allocate();
    if (!allocation.has_value())
    {
        ++counters.allocate_failed;
        return;
    }
    auto slot = std::move(allocation).value();
    auto* const sample = static_cast<EventSample*>(slot.Get());
    sample->size = payload;
    // Writes the complete payload, as a producer of real data does.
    std::fill_n(sample->payload.begin(), payload, static_cast<std::uint8_t>(sequence));
    if (payload >= sizeof(sequence))
    {
        std::memcpy(sample->payload.data(), &sequence, sizeof(sequence));
    }
    if (event.Send(std::move(slot)).has_value())
    {
        ++counters.published;
    }
    else
    {
        ++counters.send_failed;
    }
}

/// Publishes rate_hz samples per second, paced against the start time, so a late wakeup catches up.
Counters PublishFor(com::GenericSkeletonEvent& event, const Run& run, const std::chrono::seconds duration)
{
    Counters counters{};
    const auto start = Clock::now();
    const auto end = start + duration;
    std::uint64_t attempts{0U};
    for (auto now = start; now < end; now = Clock::now())
    {
        const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(now - start).count();
        const auto due = static_cast<std::uint64_t>(elapsed) * run.rate_hz / 1'000'000'000U + 1U;
        for (; attempts < due; ++attempts)
        {
            Publish(event, run.payload, static_cast<std::uint32_t>(attempts), counters);
        }
        std::this_thread::sleep_until(start + std::chrono::nanoseconds{attempts * 1'000'000'000U / run.rate_hz});
    }
    return counters;
}

double Milliseconds(const std::uint64_t nanoseconds)
{
    return static_cast<double>(nanoseconds) / 1.0e6;
}

/// One "TX_BENCH_RESULT {json}" line per window; CPU percentages refer to one CPU.
void PrintResult(const Options& options,
                 const std::string_view phase,
                 const Run& run,
                 const std::uint64_t window_ns,
                 const Counters& counters,
                 const InterfaceCounters& interface_delta,
                 const CpuSnapshot& start,
                 const CpuSnapshot& end)
{
    auto groups = CpuPerGroup(start, end);
    const auto cpus = CpuCount(end);
    const std::uint64_t capacity = cpus * window_ns;
    const std::uint64_t busy = (capacity > groups["idle"]) ? (capacity - groups["idle"]) : 0U;
    groups["stack"] = groups["module"] + groups["io-sock"];
    const auto percent = [window_ns](const std::uint64_t cpu_ns) {
        return 100.0 * static_cast<double>(cpu_ns) / static_cast<double>(window_ns);
    };
    const auto per_event = [&counters](const std::uint64_t cpu_ns) {
        return (counters.published > 0U)
                   ? (static_cast<double>(cpu_ns) / 1.0e3 / static_cast<double>(counters.published))
                   : 0.0;
    };

    std::ostringstream json{};
    json << std::fixed << std::setprecision(3);
    json << "TX_BENCH_RESULT {\"label\":\"" << options.label << "\",\"phase\":\"" << phase
         << "\",\"payload\":" << run.payload << ",\"rate_hz\":" << run.rate_hz
         << ",\"window_s\":" << (static_cast<double>(window_ns) / 1.0e9) << ",\"published\":" << counters.published
         << ",\"allocate_failed\":" << counters.allocate_failed << ",\"send_failed\":" << counters.send_failed
         << ",\"interface\":\"" << options.interface << "\",\"if_opackets\":" << interface_delta.packets
         << ",\"if_oerrors\":" << interface_delta.errors << ",\"cpus\":" << cpus << ",\"cpu_ms\":{";
    const std::array<std::string_view, 5U> reported{"module", "io-sock", "stack", "app", "procnto"};
    for (const auto group : reported)
    {
        json << "\"" << group << "\":" << Milliseconds(groups[std::string{group}]) << ",";
    }
    json << "\"busy\":" << Milliseconds(busy) << "},\"cpu_pct\":{";
    for (const auto group : reported)
    {
        json << "\"" << group << "\":" << percent(groups[std::string{group}]) << ",";
    }
    json << "\"busy\":" << percent(busy) << "},\"us_per_event\":{";
    for (const auto group : reported)
    {
        json << "\"" << group << "\":" << per_event(groups[std::string{group}]) << ",";
    }
    json << "\"busy\":" << per_event(busy) << "},\"threads\":[";
    bool first{true};
    for (const auto& [key, thread] : end)
    {
        const auto before = start.find(key);
        const auto delta = thread.cpu_ns - ((before != start.end()) ? before->second.cpu_ns : 0U);
        if (((thread.group == "module") || (thread.group == "io-sock")) && (delta > 0U))
        {
            json << (first ? "" : ",") << "{\"tid\":" << thread.tid << ",\"name\":\"" << thread.name
                 << "\",\"group\":\"" << thread.group << "\",\"cpu_ms\":" << Milliseconds(delta) << "}";
            first = false;
        }
    }
    json << "]}";
    std::cout << json.str() << std::endl;
}

/// Measures one window: CPU and interface counters around the given work.
template <typename Work>
void Measure(const Options& options,
             const CpuSampler& sampler,
             const std::string_view phase,
             const Run& run,
             Work&& work)
{
    const auto interface_start = ReadInterface(options.interface);
    const auto cpu_start = sampler.Sample();
    const auto start = Clock::now();
    const Counters counters = work();
    const auto window_ns =
        static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count());
    const auto cpu_end = sampler.Sample();
    const auto interface_end = ReadInterface(options.interface);
    const InterfaceCounters delta{interface_end.packets - interface_start.packets,
                                  interface_end.errors - interface_start.errors};
    PrintResult(options, phase, run, window_ns, counters, delta, cpu_start, cpu_end);
}

void PrintInfo(const Options& options, const CpuSampler& sampler)
{
    const auto snapshot = sampler.Sample();
    std::ostringstream json{};
    json << std::fixed << std::setprecision(3);
    const std::uint64_t busy_ns{200'000'000U};
    json << "TX_BENCH_INFO {\"label\":\"" << options.label
         << "\",\"cpu_supported\":" << (sampler.Supported() ? "true" : "false") << ",\"cpus\":" << CpuCount(snapshot)
         << ",\"accounting_check\":{\"busy_ms\":" << Milliseconds(busy_ns)
         << ",\"accounted_ms\":" << Milliseconds(sampler.CheckAccounting(busy_ns)) << "},\"io_sock_threads\":[";
    bool first{true};
    for (const auto& [key, thread] : snapshot)
    {
        if ((thread.group == "module") || (thread.group == "io-sock"))
        {
            json << (first ? "" : ",") << "{\"tid\":" << thread.tid << ",\"name\":\"" << thread.name
                 << "\",\"group\":\"" << thread.group << "\"}";
            first = false;
        }
    }
    json << "]}";
    std::cout << json.str() << std::endl;
}

void RunBenchmark(const Options& options)
{
    com::runtime::InitializeRuntime(com::runtime::RuntimeConfiguration{score::filesystem::Path{options.mw_com_config}});
    score::message_passing::ClientFactory factory{};
    const score::message_passing::ServiceProtocolConfig config{
        protocol::kServiceIdentifier, protocol::kMaxMessageSize, 0U, 0U};
    auto connection =
        factory.Create(config, score::message_passing::IClientFactory::ClientConfig{0U, 8U, false, false, false});
    Require(connection != nullptr, "creating routing client failed");
    connection->Start({}, {});
    const auto ready_deadline = Clock::now() + 5s;
    while ((connection->GetState() != score::message_passing::IClientConnection::State::kReady) &&
           (Clock::now() < ready_deadline))
    {
        std::this_thread::sleep_for(10ms);
    }
    Require(connection->GetState() == score::message_passing::IClientConnection::State::kReady,
            "routing module not reachable; is it loaded into io-sock?");

    const CpuSampler sampler{options.module_tid};
    PrintInfo(options, sampler);
    if (options.baseline_s > 0U)
    {
        Measure(options, sampler, "baseline", Run{}, [&options]() {
            std::this_thread::sleep_for(std::chrono::seconds{options.baseline_s});
            return Counters{};
        });
    }

    const auto specifier =
        com::InstanceSpecifier::Create(score::someip::routing_module::LolaInstanceSpecifier(kService, kInstance));
    Require(specifier.has_value(), "invalid instance specifier");
    const std::string event_name = score::someip::routing_module::LolaEventName(kEvent);
    const com::EventInfo event_info{event_name, com::DataTypeMetaInfo{sizeof(EventSample), alignof(EventSample)}};
    com::GenericSkeletonServiceElementInfo elements{};
    elements.events = score::cpp::span<const com::EventInfo>{&event_info, 1U};
    auto skeleton_result = com::GenericSkeleton::Create(specifier.value(), elements);
    Require(skeleton_result.has_value(), "creating LoLa provider failed");
    auto skeleton = std::move(skeleton_result).value();
    auto events = skeleton.GetEvents();
    const auto found = events.find(event_name);
    Require(found != events.end(), "LoLa provider event missing");
    auto& event = found->second;
    std::atomic<bool> subscribed{false};
    Require(event
                .SetReceiveHandlerRegistrationChangedHandler([&subscribed](const bool registered) noexcept {
                    subscribed.store(registered, std::memory_order_release);
                })
                .has_value(),
            "setting the subscription handler failed");
    Require(skeleton.OfferService().has_value(), "offering the LoLa provider failed");

    protocol::Message service{};
    service.opcode = protocol::Opcode::kAddLocalService;
    service.service = kService;
    service.instance = kInstance;
    service.local_port = kLocalPort;
    service.major = kMajorVersion;
    service.events.push_back(kEvent);
    SendCommand(*connection, service);
    protocol::Message subscription{};
    subscription.opcode = protocol::Opcode::kAddRemoteSubscription;
    subscription.service = kService;
    subscription.instance = kInstance;
    subscription.event = kEvent;
    subscription.remote_ip = options.destination_ip;
    subscription.remote_port = options.destination_port;
    SendCommand(*connection, subscription);
    const auto subscribe_deadline = Clock::now() + 10s;
    while (!subscribed.load(std::memory_order_acquire) && (Clock::now() < subscribe_deadline))
    {
        std::this_thread::sleep_for(10ms);
    }
    Require(subscribed.load(std::memory_order_acquire), "the routing module did not subscribe to the LoLa event");

    for (const auto& run : options.runs)
    {
        if (options.warmup_s > 0U)
        {
            static_cast<void>(PublishFor(event, run, std::chrono::seconds{options.warmup_s}));
        }
        // Lets the network stack free the warmup datagrams before the window starts.
        std::this_thread::sleep_for(100ms);
        Measure(options, sampler, "run", run, [&event, &run]() {
            return PublishFor(event, run, std::chrono::seconds{run.duration_s});
        });
    }

    protocol::Message remove{};
    remove.opcode = protocol::Opcode::kRemoveLocalService;
    remove.service = kService;
    remove.instance = kInstance;
    SendCommand(*connection, remove);
    skeleton.StopOfferService();
    static_cast<void>(event.UnsetReceiveHandlerRegistrationChangedHandler());
    connection->Stop();
}

}  // namespace

int main(const int argc, char* argv[])
{
    try
    {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): argv is the C entry-point argument array.
        const std::vector<std::string_view> arguments(argv, argv + argc);
        RunBenchmark(ParseOptions(arguments));
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n' << kUsage;
        return 1;
    }
}
