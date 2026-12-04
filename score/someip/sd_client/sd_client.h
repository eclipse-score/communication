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

#include "score/someip/sd_client/sd_protocol.h"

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

    /// Handlers are called on the message_passing thread. The client factory must outlive this object.
    SdClient(score::message_passing::IClientFactory& client_factory,
             AvailabilityHandler availability_handler,
             SubscriptionStateHandler subscription_state_handler);
    ~SdClient();

    SdClient(const SdClient&) = delete;
    SdClient& operator=(const SdClient&) = delete;
    SdClient(SdClient&&) = delete;
    SdClient& operator=(SdClient&&) = delete;

    /// Connects to the daemon and registers; returns the assigned client id. On failure the connection is closed
    /// again, so that a later call starts from scratch.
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
    [[nodiscard]] bool Send(const protocol::Message& message);
    void OnNotify(score::cpp::span<const std::uint8_t> data);
    void CloseConnection() noexcept;

    score::message_passing::IClientFactory& client_factory_;
    AvailabilityHandler availability_handler_;
    SubscriptionStateHandler subscription_state_handler_;

    score::cpp::pmr::unique_ptr<score::message_passing::IClientConnection> connection_;

    std::mutex state_mutex_;
    std::condition_variable state_condition_;
    score::message_passing::IClientConnection::State state_{
        score::message_passing::IClientConnection::State::kStarting};
};

}  // namespace score::someip_sd

#endif  // SCORE_SOMEIP_SD_CLIENT_SD_CLIENT_H
