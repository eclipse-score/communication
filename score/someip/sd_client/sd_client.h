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
#ifndef SCORE_SOMEIP_SD_CLIENT_SD_CLIENT_H
#define SCORE_SOMEIP_SD_CLIENT_SD_CLIENT_H

#include "score/someip/sd_protocol/sd_protocol.h"

#include "score/message_passing/i_client_connection.h"
#include "score/message_passing/i_client_factory.h"

#include <score/memory.hpp>
#include <score/span.hpp>

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>

namespace score::someip_sd
{

/// Application side of the opcode protocol towards the SD daemon.
class SdClient final
{
  public:
    using AvailabilityHandler = std::function<void(std::uint16_t service, std::uint16_t instance, bool available)>;
    using SubscriptionStateHandler =
        std::function<void(std::uint16_t service, std::uint16_t instance, std::uint16_t eventgroup, bool acknowledged)>;

    /// Handlers are called on a message_passing callback thread. The client factory must outlive this object.
    SdClient(score::message_passing::IClientFactory& client_factory,
             AvailabilityHandler availability_handler,
             SubscriptionStateHandler subscription_state_handler);
    /// Destruction waits for stop completion. The caller must not destroy this object concurrently with its public
    /// methods or from a message_passing callback thread.
    ~SdClient();

    SdClient(const SdClient&) = delete;
    SdClient& operator=(const SdClient&) = delete;
    SdClient(SdClient&&) = delete;
    SdClient& operator=(SdClient&&) = delete;

    /// Connects to the daemon and registers; returns the assigned client id. The timeout bounds only the wait for
    /// connection readiness. Registration blocks without a timeout; completion depends on a reply or an
    /// error/cancellation, neither with a guaranteed deadline. Connection attempts are serialized; calling Connect
    /// from a message_passing callback can deadlock. After a disconnect, call Connect explicitly once the previous
    /// connection has stopped; operations do not reconnect automatically.
    [[nodiscard]] std::optional<std::uint16_t> Connect(std::chrono::milliseconds timeout);

    [[nodiscard]] bool RequestService(std::uint16_t service,
                                      std::uint16_t instance,
                                      std::uint8_t major,
                                      std::uint32_t minor);
    [[nodiscard]] bool ReleaseService(std::uint16_t service, std::uint16_t instance);
    [[nodiscard]] bool Subscribe(std::uint16_t service,
                                 std::uint16_t instance,
                                 std::uint16_t eventgroup,
                                 std::uint8_t major);
    [[nodiscard]] bool Unsubscribe(std::uint16_t service, std::uint16_t instance, std::uint16_t eventgroup);
    /// The service instance must be configured with is-provider true in the SD daemon's configuration.
    [[nodiscard]] bool OfferService(std::uint16_t service,
                                    std::uint16_t instance,
                                    std::uint8_t major,
                                    std::uint32_t minor);
    [[nodiscard]] bool StopOfferService(std::uint16_t service, std::uint16_t instance);

  private:
    [[nodiscard]] bool CreateConnection();
    [[nodiscard]] bool StartConnection();
    [[nodiscard]] bool WaitUntilReady(std::chrono::milliseconds timeout);
    [[nodiscard]] std::optional<std::uint16_t> SendRegistrationRequest();
    [[nodiscard]] bool Send(const protocol::Message& message);
    void OnNotify(score::cpp::span<const std::uint8_t> data);
    void CloseConnection() noexcept;

    score::message_passing::IClientFactory& client_factory_;
    AvailabilityHandler availability_handler_;
    SubscriptionStateHandler subscription_state_handler_;

    score::cpp::pmr::unique_ptr<score::message_passing::IClientConnection> connection_;

    std::mutex connect_mutex_;
    std::recursive_mutex state_mutex_;
    std::condition_variable_any state_condition_;
    score::message_passing::IClientConnection::State state_{
        score::message_passing::IClientConnection::State::kStarting};
    // At most one Connect is active: this pin keeps Stop callbacks non-blocking.
    bool registration_in_progress_{false};
};

}  // namespace score::someip_sd

#endif  // SCORE_SOMEIP_SD_CLIENT_SD_CLIENT_H
