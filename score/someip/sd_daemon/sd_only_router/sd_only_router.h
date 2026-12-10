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
#ifndef SCORE_SOMEIP_SD_DAEMON_SD_ONLY_ROUTER_SD_ONLY_ROUTER_H
#define SCORE_SOMEIP_SD_DAEMON_SD_ONLY_ROUTER_SD_ONLY_ROUTER_H

#include "score/someip/sd_daemon/service_manager/lg_someip_system_headers.h"

#include "score/someip/routing_control_protocol/routing_control_protocol.h"
#include "score/someip/sd_daemon/sd_only_router/i_message_loop.h"
#include "score/someip/sd_daemon/sd_only_router/i_routing_command_sender.h"
#include "score/someip/sd_daemon/sd_only_router/reboot_detector.h"

#include "endpoint/Endpoint.h"
#include "multiplex/Multiplexer.h"
#include "packetrouter/ServiceRouter.h"
#include "runtime/ServiceManager.h"
#include "socket/Address.h"

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

namespace score::someip::sd_daemon
{

/// ServiceRouter for lg-someip's ServiceManager that only handles SOME/IP-SD traffic.
///
/// Owns the SD multicast and unicast UDP endpoints and the multiplexer thread, on which all ServiceManager calls
/// are serialized. The routing callbacks of the ServiceManager (add_route, add_subscribe_route, ...) are translated
/// into routing commands for the routing module. No method throws.
class SdOnlyRouter final : public lgsomeip::ServiceRouter, public IMessageLoop
{
  public:
    /// sender must outlive the router.
    explicit SdOnlyRouter(IRoutingCommandSender& sender) noexcept;
    ~SdOnlyRouter() noexcept override;
    SdOnlyRouter(const SdOnlyRouter&) = delete;
    SdOnlyRouter& operator=(const SdOnlyRouter&) = delete;
    SdOnlyRouter(SdOnlyRouter&&) = delete;
    SdOnlyRouter& operator=(SdOnlyRouter&&) = delete;

    /// Must be called before the ServiceManager uses the router; service_manager must outlive the router's use.
    void SetServiceManager(lgsomeip::ServiceManager* service_manager) noexcept;

    /// Returns true once init() has set up the multiplexer and the SD endpoints.
    bool IsInitialized() const noexcept;

    /// Tells the routing module that the SD daemon shuts down gracefully, so it removes all routing state.
    void AnnounceShutdown() noexcept;

    // IMessageLoop
    void Post(Task task) noexcept override;
    void SetInternalMessageHandler(InternalMessageHandler handler) noexcept override;

    /// Called by the SD UDP endpoints on the multiplexer thread for every received datagram.
    void on_message(std::shared_ptr<lgsomeip::Endpoint> endpoint, std::uint8_t* message, std::size_t message_length);

    // lgsomeip::ServiceRouter
    /// Sets up the multiplexer and the SD endpoints; on failure, IsInitialized() stays false.
    void init() override;
    void start() override;
    void stop() override;

    std::shared_ptr<lgsomeip::osabstraction::Multiplexer> get_multiplexer() override;
    std::shared_ptr<lgsomeip::Endpoint> get_service_discovery_multicast_endpoint() override;
    std::shared_ptr<lgsomeip::Endpoint> get_service_discovery_unicast_endpoint() override;
    std::shared_ptr<lgsomeip::osabstraction::Address> make_address() override;

    void set_instance_id(std::uint16_t service_id, std::uint16_t instance_id, std::uint16_t app_id) override;
    /// Called by the ServiceManager on a worker thread.
    bool add_route(
        std::uint16_t service_id,
        std::uint16_t instance_id,
        std::uint16_t app_id,
        std::shared_ptr<lgsomeip::osabstraction::Address> remote_tcp_address,
        std::uint16_t local_tcp_port,
        std::shared_ptr<lgsomeip::osabstraction::Address> remote_udp_address,
        std::uint16_t local_udp_port,
        std::uint8_t vlan_priority,
        std::shared_ptr<std::vector<std::shared_ptr<lgsomeip::osabstraction::Address>>> local_multicast_list) override;
    void remove_route(std::uint16_t service_id, std::uint16_t instance_id) override;
    std::int32_t find_connection(std::uint16_t service_id,
                                 std::uint16_t instance_id,
                                 std::shared_ptr<lgsomeip::osabstraction::Address> address) override;

    void add_subscribe_route(std::uint16_t service_id,
                             std::uint16_t instance_id,
                             std::uint16_t event_id,
                             std::uint16_t app_id,
                             std::shared_ptr<lgsomeip::osabstraction::Address> address,
                             std::uint16_t event_group_id) override;
    void remove_subscribe_route(std::uint16_t service_id,
                                std::uint16_t instance_id,
                                std::uint16_t event_id,
                                std::uint16_t app_id,
                                std::shared_ptr<lgsomeip::osabstraction::Address> address) override;
    void remove_subscribe_route(std::uint16_t service_id,
                                std::uint16_t instance_id,
                                std::uint16_t event_id,
                                std::uint16_t app_id) override;

    void send_internal_message(std::uint8_t* message, std::size_t message_length, std::uint16_t target_app_id) override;
    void send_external_sd_message(std::uint8_t* message,
                                  std::size_t message_length,
                                  std::shared_ptr<lgsomeip::osabstraction::Address> target_address,
                                  bool multicast) override;
    void check_and_send_magic_cookies() override;
    void reboot_route(std::shared_ptr<lgsomeip::osabstraction::Address> address) override;

#if defined(ENABLE_QNX_MESSAGE_PASSING)
    /// Used by the ServiceManager instead of its TimerMux; the handler runs on the multiplexer thread.
    void message_passing_set_timer(std::int32_t id,
                                   std::uint32_t interval_milliseconds,
                                   bool periodic,
                                   std::function<void(void)> handler) override;
    void message_passing_kill_timer(std::int32_t id) override;
#endif

  private:
    struct Timer
    {
        std::thread thread;
        std::mutex mutex;
        std::condition_variable condition;
        bool stopped{false};
    };

    using TimerId = std::int32_t;
    using ServiceInstance = std::pair<std::uint16_t, std::uint16_t>;
    /// Service, instance and event of a subscription route.
    using SubscriptionKey = std::tuple<std::uint16_t, std::uint16_t, std::uint16_t>;

    /// Creates the multiplexer and the SD endpoints. Returns false if the network setup fails.
    bool SetUpEndpoints();
    void StopTimer(std::unique_ptr<Timer> timer) noexcept;
    std::shared_ptr<lgsomeip::osabstraction::Address> MakeUdpAddress(const std::string& ip_address,
                                                                     std::uint16_t port,
                                                                     std::uint8_t vlan_priority);
    void RunPostedTasks() noexcept;
    void Forward(const routing_control_protocol::Message& command) noexcept;
    /// Collects the configured events (and fields) of service/instance in ascending order. Returns false if the
    /// service instance is not configured or has more events than a routing command can hold.
    bool ConfiguredEvents(std::uint16_t service_id,
                          std::uint16_t instance_id,
                          routing_control_protocol::Message& command) const noexcept;

    IRoutingCommandSender& sender_;
    lgsomeip::ServiceManager* service_manager_{nullptr};
    bool initialized_{false};
    std::shared_ptr<lgsomeip::osabstraction::Multiplexer> multiplexer_;
    std::shared_ptr<lgsomeip::osabstraction::Address> multicast_address_;
    std::shared_ptr<lgsomeip::Endpoint> multicast_endpoint_;
    std::shared_ptr<lgsomeip::Endpoint> unicast_endpoint_;

    // multiplexer thread
    RebootDetector reboot_detector_;

    // add_route runs on a ServiceManager worker thread, remove_route on the multiplexer thread.
    std::mutex routes_mutex_;
    std::set<ServiceInstance> remote_services_;
    std::set<ServiceInstance> local_services_;
    // The routing module knows one local subscription per event, no matter how many local applications subscribed to
    // it, so the route is only removed when the last of them unsubscribed.
    std::map<SubscriptionKey, std::set<std::uint16_t>> local_subscribers_;

    std::mutex handler_mutex_;
    InternalMessageHandler internal_message_handler_;

    int task_pipe_read_fd_{-1};
    int task_pipe_write_fd_{-1};
    std::mutex task_mutex_;
    std::vector<Task> tasks_;

    std::mutex timers_mutex_;
    std::map<TimerId, std::unique_ptr<Timer>> timers_;
};

/// Parses a dotted IPv4 address. Returns std::nullopt for anything else, e.g. an IPv6 address.
std::optional<routing_control_protocol::Ipv4Address> ParseIpv4(const std::string& text) noexcept;

/// Returns true if a received SD message has to be processed: it was sent from the SD port by another node.
bool IsAcceptedSdSender(const std::string& sender_ip,
                        std::uint16_t sender_port,
                        const std::string& own_ip,
                        std::uint16_t sd_port) noexcept;

}  // namespace score::someip::sd_daemon

#endif  // SCORE_SOMEIP_SD_DAEMON_SD_ONLY_ROUTER_SD_ONLY_ROUTER_H
