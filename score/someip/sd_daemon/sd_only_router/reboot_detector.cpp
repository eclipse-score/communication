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
#include "score/someip/sd_daemon/sd_only_router/reboot_detector.h"

namespace score::someip::sd_daemon
{

bool RebootDetector::Update(const std::string& sender_ip,
                            const std::string& receiver_ip,
                            const bool reboot_flag,
                            const std::uint16_t session) noexcept
{
    bool reboot_detected{false};
    const PeerKey key{sender_ip, receiver_ip};
    const auto found = peers_.find(key);
    if (found != peers_.end())
    {
        const PeerState previous = found->second;
        // The reboot flag was set again, or the session id did not increase while the reboot flag stays set.
        reboot_detected = ((!previous.reboot_flag) && reboot_flag) ||
                          (previous.reboot_flag && reboot_flag && (previous.session >= session));
    }

    if (reboot_detected)
    {
        auto peer = peers_.lower_bound(PeerKey{sender_ip, std::string{}});
        while ((peer != peers_.end()) && (peer->first.first == sender_ip))
        {
            peer = peers_.erase(peer);
        }
    }
    peers_[key] = PeerState{session, reboot_flag};
    return reboot_detected;
}

}  // namespace score::someip::sd_daemon
