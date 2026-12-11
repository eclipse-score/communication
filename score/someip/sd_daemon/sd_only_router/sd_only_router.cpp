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
#include "score/someip/sd_daemon/sd_only_router/sd_only_router.h"

#include "score/mw/log/logging.h"

#include "config/Configuration.h"
#include "config/ServiceInfo.h"
#include "endpoint/EndpointUDP.h"
#include "message/MessageBuilder.h"
#include "message/MessageSD.h"
#include "socket/IP4Address.h"
#include "socket/IP6Address.h"
#include "socket/NetworkDevice.h"
#include "socket/UDPSocket.h"

#include <score/span.hpp>

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>

namespace score::someip::sd_daemon
{
namespace
{

using routing_control_protocol::Message;
using routing_control_protocol::Opcode;

constexpr auto kLogContext{"SDRT"};
constexpr std::uint16_t kIpv6{6U};

std::string ToString(const std::shared_ptr<lgsomeip::osabstraction::Address>& address)
{
    return (address != nullptr) ? address->to_string() : std::string{"-"};
}

Message Command(const Opcode opcode, const std::uint16_t service_id, const std::uint16_t instance_id) noexcept
{
    Message command{};
    command.opcode = opcode;
    command.service = service_id;
    command.instance = instance_id;
    return command;
}

/// Sets the remote endpoint of command from an IPv4 UDP address. Returns false for any other address.
bool SetRemoteEndpoint(const std::shared_ptr<lgsomeip::osabstraction::Address>& address, Message& command) noexcept
{
    if ((address == nullptr) || address->get_reliable())
    {
        return false;
    }
    const auto ip = ParseIpv4(address->get_ip_address());
    if (!ip.has_value())
    {
        return false;
    }
    command.remote_ip = ip.value();
    command.remote_port = address->get_port_address();
    return true;
}

}  // namespace

std::optional<routing_control_protocol::Ipv4Address> ParseIpv4(const std::string& text) noexcept
{
    in_addr address{};
    if (::inet_pton(AF_INET, text.c_str(), &address) != 1)
    {
        return std::nullopt;
    }
    routing_control_protocol::Ipv4Address bytes{};
    static_assert(sizeof(address.s_addr) == std::tuple_size<routing_control_protocol::Ipv4Address>::value);
    // s_addr is in network byte order, like Ipv4Address.
    std::memcpy(bytes.data(), &address.s_addr, bytes.size());
    return bytes;
}

bool IsAcceptedSdSender(const std::string& sender_ip,
                        const std::uint16_t sender_port,
                        const std::string& own_ip,
                        const std::uint16_t sd_port) noexcept
{
    return (sender_port == sd_port) && (sender_ip != own_ip);
}

SdOnlyRouter::SdOnlyRouter(IRoutingCommandSender& sender) noexcept : IMessageLoop{}, sender_{sender} {}

SdOnlyRouter::~SdOnlyRouter() noexcept
{
    std::map<TimerId, std::unique_ptr<Timer>> timers;
    {
        std::lock_guard<std::mutex> lock{timers_mutex_};
        timers.swap(timers_);
    }
    for (auto& timer : timers)
    {
        StopTimer(std::move(timer.second));
    }
    for (const int fd : {task_pipe_read_fd_, task_pipe_write_fd_})
    {
        if (fd >= 0)
        {
            static_cast<void>(::close(fd));
        }
    }
}

void SdOnlyRouter::SetServiceManager(lgsomeip::ServiceManager* const service_manager) noexcept
{
    service_manager_ = service_manager;
}

bool SdOnlyRouter::IsInitialized() const noexcept
{
    return initialized_;
}

void SdOnlyRouter::AnnounceShutdown() noexcept
{
    score::mw::log::LogWarn(kLogContext) << "Announcing the SD daemon shutdown to the routing module";
    Forward(Message{Opcode::kShutdown});
}

void SdOnlyRouter::Forward(const Message& command) noexcept
{
    if (!sender_.Send(command))
    {
        score::mw::log::LogWarn(kLogContext)
            << "Routing command" << static_cast<std::uint32_t>(command.opcode) << "for service" << command.service
            << "instance" << command.instance << "not delivered to the routing module";
    }
}

bool SdOnlyRouter::ConfiguredEvents(const std::uint16_t service_id,
                                    const std::uint16_t instance_id,
                                    Message& command) const noexcept
{
    auto* const service_info = service_manager_->get_configuration()->get_service_info(service_id, instance_id);
    if (service_info == nullptr)
    {
        score::mw::log::LogWarn(kLogContext)
            << "Service" << service_id << "instance" << instance_id << "is not configured";
        return false;
    }
    std::vector<std::uint16_t> events{};
    for (const auto& event : *service_info->get_events())
    {
        events.push_back(event.first);
    }
    if (events.size() > routing_control_protocol::kMaxEvents)
    {
        score::mw::log::LogError(kLogContext) << "Service" << service_id << "instance" << instance_id << "has"
                                              << events.size() << "events, more than a routing command can hold";
        return false;
    }
    std::sort(events.begin(), events.end());
    for (const std::uint16_t event : events)
    {
        command.events.push_back(event);
        const auto* const event_config = service_info->get_event(event);
        if ((command.opcode == Opcode::kAddLocalService) && (event_config != nullptr) && event_config->is_field())
        {
            command.fields.push_back(event);
        }
    }
    if (command.opcode == Opcode::kAddLocalService)
    {
        command.major = service_info->get_major_version();
    }
    return true;
}

void SdOnlyRouter::SetInternalMessageHandler(InternalMessageHandler handler) noexcept
{
    std::lock_guard<std::mutex> lock{handler_mutex_};
    internal_message_handler_ = std::move(handler);
}

void SdOnlyRouter::Post(Task task) noexcept
{
    {
        std::lock_guard<std::mutex> lock{task_mutex_};
        tasks_.push_back(std::move(task));
    }
    if (task_pipe_write_fd_ >= 0)
    {
        // A full pipe already guarantees a pending wakeup, so EAGAIN is fine.
        const std::uint8_t wakeup{1U};
        const auto written = ::write(task_pipe_write_fd_, &wakeup, sizeof(wakeup));
        static_cast<void>(written);
    }
}

void SdOnlyRouter::RunPostedTasks() noexcept
{
    std::array<std::uint8_t, 64U> drain{};
    while (::read(task_pipe_read_fd_, drain.data(), drain.size()) > 0)
    {
    }

    std::vector<Task> tasks;
    {
        std::lock_guard<std::mutex> lock{task_mutex_};
        tasks.swap(tasks_);
    }
    for (auto& task : tasks)
    {
        task();
    }
}

void SdOnlyRouter::init()
{
    initialized_ = false;
    if (service_manager_ == nullptr)
    {
        score::mw::log::LogError(kLogContext) << "ServiceManager not set";
        return;
    }
    initialized_ = SetUpEndpoints();
}

bool SdOnlyRouter::SetUpEndpoints()
{
    auto configuration = service_manager_->get_configuration();

    auto& network_device = lgsomeip::osabstraction::NetworkDevice::instance();
    network_device.initialize(configuration->get_address(), configuration->get_ip_type());
    if (!network_device.is_initialized())
    {
        score::mw::log::LogError(kLogContext)
            << "No network device with the configured unicast address" << configuration->get_address();
        return false;
    }

    std::array<int, 2U> task_pipe{-1, -1};
    if (::pipe(task_pipe.data()) != 0)
    {
        score::mw::log::LogError(kLogContext) << "Creating the task pipe failed";
        return false;
    }
    task_pipe_read_fd_ = task_pipe[0];
    task_pipe_write_fd_ = task_pipe[1];
    for (const int fd : task_pipe)
    {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg,hicpp-signed-bitwise) POSIX vararg function with int flags.
        static_cast<void>(::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL) | O_NONBLOCK));
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg) fcntl is a POSIX vararg function.
        static_cast<void>(::fcntl(fd, F_SETFD, FD_CLOEXEC));
    }
    multiplexer_ = std::make_shared<lgsomeip::osabstraction::Multiplexer>();
    multiplexer_->set(task_pipe_read_fd_, [this](bool) {
        RunPostedTasks();
    });

    auto* const sd_config = configuration->get_service_discovery_info();

    multicast_address_ =
        MakeUdpAddress(sd_config->get_multicast(), sd_config->get_port(), sd_config->get_vlan_priority());
    auto multicast_socket = std::make_shared<lgsomeip::osabstraction::UDPSocket>(multicast_address_);
    if (multicast_socket->bind() == -1)
    {
        score::mw::log::LogError(kLogContext) << "Binding the SD multicast socket failed";
        return false;
    }
    if (!multicast_socket->join_multicast(sd_config->get_multicast()))
    {
        score::mw::log::LogError(kLogContext) << "Joining the SD multicast group failed";
        return false;
    }
    multicast_endpoint_ = std::make_shared<lgsomeip::EndpointUDP<SdOnlyRouter>>(this);
    multicast_endpoint_->set_socket(multicast_socket);

    auto unicast_address =
        MakeUdpAddress(configuration->get_address(), sd_config->get_port(), sd_config->get_vlan_priority());
    auto unicast_socket = std::make_shared<lgsomeip::osabstraction::UDPSocket>(unicast_address);
    if (unicast_socket->bind() == -1)
    {
        score::mw::log::LogError(kLogContext) << "Binding the SD unicast socket failed";
        return false;
    }
    unicast_socket->set_multicast_loop(0U);
    unicast_endpoint_ = std::make_shared<lgsomeip::EndpointUDP<SdOnlyRouter>>(this);
    unicast_endpoint_->set_socket(unicast_socket);

    score::mw::log::LogInfo(kLogContext) << "SD on" << ToString(unicast_address) << ", multicast"
                                         << ToString(multicast_address_);
    return true;
}

void SdOnlyRouter::start()
{
    if (!initialized_)
    {
        score::mw::log::LogError(kLogContext) << "Not started, the router is not initialized";
        return;
    }
    multiplexer_->start();
    multicast_endpoint_->start_listen(multiplexer_);
    unicast_endpoint_->start_listen(multiplexer_);
}

void SdOnlyRouter::stop()
{
    if (!initialized_)
    {
        return;
    }
    multicast_endpoint_->stop_listen();
    unicast_endpoint_->stop_listen();
    multiplexer_->unset(task_pipe_read_fd_);
    multiplexer_->stop();
    multiplexer_->join();
}

void SdOnlyRouter::StopTimer(std::unique_ptr<Timer> timer) noexcept
{
    if (timer == nullptr)
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock{timer->mutex};
        timer->stopped = true;
    }
    timer->condition.notify_all();
    if (timer->thread.joinable())
    {
        timer->thread.join();
    }
}

#if defined(ENABLE_QNX_MESSAGE_PASSING)
void SdOnlyRouter::message_passing_set_timer(std::int32_t id,
                                             std::uint32_t interval_milliseconds,
                                             bool periodic,
                                             std::function<void(void)> handler)
{
    message_passing_kill_timer(id);

    auto timer = std::make_unique<Timer>();
    Timer* const raw_timer = timer.get();
    timer->thread = std::thread{[this, raw_timer, interval_milliseconds, periodic, handler]() {
        const std::chrono::milliseconds interval{interval_milliseconds};
        auto next = std::chrono::steady_clock::now();
        do
        {
            next += interval;
            std::unique_lock<std::mutex> lock{raw_timer->mutex};
            if (raw_timer->condition.wait_until(lock, next, [raw_timer]() {
                    return raw_timer->stopped;
                }))
            {
                return;
            }
            lock.unlock();
            Post(handler);
        } while (periodic);
    }};

    std::lock_guard<std::mutex> lock{timers_mutex_};
    timers_[id] = std::move(timer);
}

void SdOnlyRouter::message_passing_kill_timer(std::int32_t id)
{
    std::unique_ptr<Timer> timer;
    {
        std::lock_guard<std::mutex> lock{timers_mutex_};
        const auto found = timers_.find(id);
        if (found == timers_.end())
        {
            return;
        }
        timer = std::move(found->second);
        timers_.erase(found);
    }
    StopTimer(std::move(timer));
}
#endif

void SdOnlyRouter::on_message(std::shared_ptr<lgsomeip::Endpoint> endpoint,
                              std::uint8_t* message,
                              std::size_t message_length)
{
    const auto length = static_cast<std::uint32_t>(message_length);
    if ((endpoint == nullptr) || (!lgsomeip::MessageBuilder::is_sd_message(message, length)))
    {
        return;
    }
    auto sd_message = lgsomeip::MessageBuilder::create<lgsomeip::SOMEIPSD>();
    if (!lgsomeip::MessageBuilder::build_message(*sd_message, message, length))
    {
        score::mw::log::LogWarn(kLogContext) << "Malformed SD message dropped";
        return;
    }

    const auto sender = endpoint->get_sender_address();
    if (sender == nullptr)
    {
        return;
    }
    auto configuration = service_manager_->get_configuration();
    if (!IsAcceptedSdSender(sender->get_ip_address(),
                            sender->get_port_address(),
                            configuration->get_address(),
                            configuration->get_service_discovery_info()->get_port()))
    {
        return;
    }
    const auto session = static_cast<std::uint16_t>(sd_message->get_request_id() & 0xFFFFU);
    const bool reboot = reboot_detector_.Update(sender->get_ip_address(),
                                                endpoint->get_socket()->get_src_address()->get_ip_address(),
                                                sd_message->get_reboot_flag(),
                                                session);
    if (reboot)
    {
        score::mw::log::LogInfo(kLogContext) << "Reboot of" << ToString(sender) << "detected";
    }

    service_manager_->on_external_message(endpoint, sd_message, reboot);
}

std::shared_ptr<lgsomeip::osabstraction::Multiplexer> SdOnlyRouter::get_multiplexer()
{
    return multiplexer_;
}

std::shared_ptr<lgsomeip::Endpoint> SdOnlyRouter::get_service_discovery_multicast_endpoint()
{
    return multicast_endpoint_;
}

std::shared_ptr<lgsomeip::Endpoint> SdOnlyRouter::get_service_discovery_unicast_endpoint()
{
    return unicast_endpoint_;
}

std::shared_ptr<lgsomeip::osabstraction::Address> SdOnlyRouter::make_address()
{
    if ((service_manager_ != nullptr) && (service_manager_->get_configuration()->get_ip_type() == kIpv6))
    {
        return std::make_shared<lgsomeip::osabstraction::IP6Address>();
    }
    return std::make_shared<lgsomeip::osabstraction::IP4Address>();
}

std::shared_ptr<lgsomeip::osabstraction::Address> SdOnlyRouter::MakeUdpAddress(const std::string& ip_address,
                                                                               const std::uint16_t port,
                                                                               const std::uint8_t vlan_priority)
{
    auto address = make_address();
    address->set_reliable(false);
    address->set_port_address(port);
    address->set_vlan_priority(vlan_priority);
    address->set_ip_address(ip_address);
    return address;
}

void SdOnlyRouter::set_instance_id(std::uint16_t, std::uint16_t, std::uint16_t) {}

bool SdOnlyRouter::add_route(const std::uint16_t service_id,
                             const std::uint16_t instance_id,
                             const std::uint16_t app_id,
                             std::shared_ptr<lgsomeip::osabstraction::Address> remote_tcp_address,
                             const std::uint16_t local_tcp_port,
                             std::shared_ptr<lgsomeip::osabstraction::Address> remote_udp_address,
                             const std::uint16_t local_udp_port,
                             std::uint8_t,
                             std::shared_ptr<std::vector<std::shared_ptr<lgsomeip::osabstraction::Address>>>)
{
    score::mw::log::LogInfo(kLogContext) << "add_route service" << service_id << "instance" << instance_id << "app"
                                         << app_id << "remote tcp" << ToString(remote_tcp_address) << "udp"
                                         << ToString(remote_udp_address) << "local tcp port" << local_tcp_port
                                         << "udp port" << local_udp_port;

    // A local application offers the service instance; it is sent from the configured local UDP port.
    if (app_id != 0U)
    {
        Message command = Command(Opcode::kAddLocalService, service_id, instance_id);
        command.local_port = local_udp_port;
        if ((local_udp_port == 0U) || (!ConfiguredEvents(service_id, instance_id, command)))
        {
            score::mw::log::LogWarn(kLogContext) << "Local service" << service_id << "instance" << instance_id
                                                 << "without configured UDP port or events, not forwarded";
            return true;
        }
        {
            std::lock_guard<std::mutex> lock{routes_mutex_};
            static_cast<void>(local_services_.insert(ServiceInstance{service_id, instance_id}));
        }
        Forward(command);
        return true;
    }

    // A remote service instance was found; only IPv4 UDP is supported.
    Message command = Command(Opcode::kAddRemoteService, service_id, instance_id);
    command.local_port = local_udp_port;
    if ((!SetRemoteEndpoint(remote_udp_address, command)) || (!ConfiguredEvents(service_id, instance_id, command)))
    {
        score::mw::log::LogWarn(kLogContext) << "Remote service" << service_id << "instance" << instance_id
                                             << "without IPv4 UDP endpoint or configured events, not forwarded";
        return true;
    }
    {
        std::lock_guard<std::mutex> lock{routes_mutex_};
        static_cast<void>(remote_services_.insert(ServiceInstance{service_id, instance_id}));
    }
    Forward(command);
    return true;
}

void SdOnlyRouter::remove_route(const std::uint16_t service_id, const std::uint16_t instance_id)
{
    score::mw::log::LogInfo(kLogContext) << "remove_route service" << service_id << "instance" << instance_id;

    const ServiceInstance key{service_id, instance_id};
    std::optional<Opcode> opcode{};
    {
        std::lock_guard<std::mutex> lock{routes_mutex_};
        // The routing module drops the subscriptions of a removed service instance together with it.
        local_subscribers_.erase(local_subscribers_.lower_bound(SubscriptionKey{service_id, instance_id, 0U}),
                                 local_subscribers_.upper_bound(SubscriptionKey{service_id, instance_id, 0xFFFFU}));
        if (local_services_.erase(key) != 0U)
        {
            opcode = Opcode::kRemoveLocalService;
        }
        else if (remote_services_.erase(key) != 0U)
        {
            opcode = Opcode::kRemoveRemoteService;
        }
    }
    if (opcode.has_value())
    {
        Forward(Command(opcode.value(), service_id, instance_id));
    }
}

std::int32_t SdOnlyRouter::find_connection(std::uint16_t,
                                           std::uint16_t,
                                           std::shared_ptr<lgsomeip::osabstraction::Address>)
{
    // TCP connections are not supported by the routing module; report them as present.
    return 1;
}

void SdOnlyRouter::add_subscribe_route(const std::uint16_t service_id,
                                       const std::uint16_t instance_id,
                                       const std::uint16_t event_id,
                                       const std::uint16_t app_id,
                                       std::shared_ptr<lgsomeip::osabstraction::Address> address,
                                       const std::uint16_t event_group_id)
{
    score::mw::log::LogInfo(kLogContext) << "add_subscribe_route service" << service_id << "instance" << instance_id
                                         << "eventgroup" << event_group_id << "event" << event_id << "app" << app_id
                                         << "address" << ToString(address);

    // A local client subscribed to a remote service instance.
    if ((app_id != 0U) && (address == nullptr))
    {
        {
            std::lock_guard<std::mutex> lock{routes_mutex_};
            static_cast<void>(local_subscribers_[SubscriptionKey{service_id, instance_id, event_id}].insert(app_id));
        }
        Message command = Command(Opcode::kAddLocalSubscription, service_id, instance_id);
        command.event = event_id;
        Forward(command);
        return;
    }
    // A remote consumer subscribed to a local service instance; repeated on every renewal.
    if ((app_id == 0U) && (address != nullptr))
    {
        Message command = Command(Opcode::kAddRemoteSubscription, service_id, instance_id);
        command.event = event_id;
        if (SetRemoteEndpoint(address, command))
        {
            Forward(command);
            return;
        }
    }
    score::mw::log::LogWarn(kLogContext) << "Subscription of service" << service_id << "instance" << instance_id
                                         << "event" << event_id << "not supported (multicast or not IPv4 UDP)";
}

void SdOnlyRouter::remove_subscribe_route(const std::uint16_t service_id,
                                          const std::uint16_t instance_id,
                                          const std::uint16_t event_id,
                                          const std::uint16_t app_id,
                                          std::shared_ptr<lgsomeip::osabstraction::Address> address)
{
    score::mw::log::LogInfo(kLogContext) << "remove_subscribe_route service" << service_id << "instance" << instance_id
                                         << "event" << event_id << "app" << app_id << "address" << ToString(address);

    if (app_id != 0U)
    {
        bool last_subscriber{false};
        {
            std::lock_guard<std::mutex> lock{routes_mutex_};
            const auto found = local_subscribers_.find(SubscriptionKey{service_id, instance_id, event_id});
            if (found != local_subscribers_.end())
            {
                static_cast<void>(found->second.erase(app_id));
                if (found->second.empty())
                {
                    local_subscribers_.erase(found);
                    last_subscriber = true;
                }
            }
        }
        if (last_subscriber)
        {
            Message command = Command(Opcode::kRemoveLocalSubscription, service_id, instance_id);
            command.event = event_id;
            Forward(command);
        }
        return;
    }
    // The routing module removes a remote subscription by the endpoint of the subscriber, so other subscribers of the
    // event are not affected.
    Message command = Command(Opcode::kRemoveRemoteSubscription, service_id, instance_id);
    command.event = event_id;
    if (SetRemoteEndpoint(address, command))
    {
        Forward(command);
    }
}

void SdOnlyRouter::remove_subscribe_route(const std::uint16_t service_id,
                                          const std::uint16_t instance_id,
                                          const std::uint16_t event_id,
                                          const std::uint16_t app_id)
{
    remove_subscribe_route(service_id, instance_id, event_id, app_id, nullptr);
}

void SdOnlyRouter::send_internal_message(std::uint8_t* message,
                                         const std::size_t message_length,
                                         const std::uint16_t target_app_id)
{
    InternalMessageHandler handler;
    {
        std::lock_guard<std::mutex> lock{handler_mutex_};
        handler = internal_message_handler_;
    }
    if (handler && (message != nullptr))
    {
        const score::cpp::span<const std::uint8_t> bytes{message, message_length};
        handler(target_app_id, std::vector<std::uint8_t>(bytes.begin(), bytes.end()));
    }
}

void SdOnlyRouter::send_external_sd_message(std::uint8_t* message,
                                            const std::size_t message_length,
                                            std::shared_ptr<lgsomeip::osabstraction::Address> target_address,
                                            bool)
{
    if (unicast_endpoint_ == nullptr)
    {
        return;
    }
    unicast_endpoint_->send_message(
        message, message_length, (target_address != nullptr) ? target_address : multicast_address_);
}

void SdOnlyRouter::check_and_send_magic_cookies() {}

void SdOnlyRouter::reboot_route(std::shared_ptr<lgsomeip::osabstraction::Address> address)
{
    score::mw::log::LogInfo(kLogContext) << "reboot_route" << ToString(address);
}

}  // namespace score::someip::sd_daemon
