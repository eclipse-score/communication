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
#ifndef SCORE_SOMEIP_SD_DAEMON_SD_ONLY_ROUTER_REBOOT_DETECTOR_H
#define SCORE_SOMEIP_SD_DAEMON_SD_ONLY_ROUTER_REBOOT_DETECTOR_H

#include <cstdint>
#include <map>
#include <string>
#include <utility>

namespace score::someip::sd_daemon
{

/// Detects the reboot of a remote SOME/IP-SD peer from the reboot flag and the session id of its SD messages,
/// per (sender, receiver) address pair, like lg-someip's PacketRouterHost::is_reboot().
class RebootDetector final
{
  public:
    /// Records an SD message of sender_ip received on receiver_ip and returns true if it reveals a reboot of the
    /// sender. A detected reboot also forgets the state of all other receiver addresses of that sender.
    bool Update(const std::string& sender_ip,
                const std::string& receiver_ip,
                bool reboot_flag,
                std::uint16_t session) noexcept;

  private:
    struct PeerState
    {
        std::uint16_t session;
        bool reboot_flag;
    };

    /// (sender ip, receiver ip)
    using PeerKey = std::pair<std::string, std::string>;

    std::map<PeerKey, PeerState> peers_;
};

}  // namespace score::someip::sd_daemon

#endif  // SCORE_SOMEIP_SD_DAEMON_SD_ONLY_ROUTER_REBOOT_DETECTOR_H
