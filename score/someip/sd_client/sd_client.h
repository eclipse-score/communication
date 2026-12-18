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

#include "score/someip/sd_control_protocol/sd_control_protocol.h"

#include "score/message_passing/i_client_connection.h"
#include "score/message_passing/i_client_factory.h"

#include <score/callback.hpp>
#include <score/memory.hpp>
#include <score/span.hpp>

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <utility>
#include <vector>

namespace score::someip_sd
{

/// Application side of the opcode protocol towards the SD daemon.
class SdClient final
{
  public:
    using SubscriptionStateHandler =
        std::function<void(std::uint16_t service, std::uint16_t instance, std::uint16_t eventgroup, bool acknowledged)>;
    using SearchId = std::size_t;
    using SearchHandler =
        score::cpp::callback<void(const std::vector<std::uint16_t>& instances), 256U, alignof(std::max_align_t)>;

    /// Subscription handlers are called on a message_passing callback thread. The client factory must outlive this
    /// object.
    SdClient(score::message_passing::IClientFactory& client_factory,
             SubscriptionStateHandler subscription_state_handler);
    /// Destruction waits for stop completion. The caller must not destroy this object concurrently with its public
    /// methods or from a message_passing callback thread.
    ~SdClient();

    SdClient(const SdClient&) = delete;
    SdClient& operator=(const SdClient&) = delete;
    SdClient(SdClient&&) = delete;
    SdClient& operator=(SdClient&&) = delete;

    /// Starts a primitive service search. Requests are shared by service/instance target; only the first search sends
    /// RequestService, and the first search's version is used for that target.
    [[nodiscard]] bool StartSearch(SearchId search_id,
                                   std::uint16_t service,
                                   std::uint16_t instance,
                                   std::uint8_t major,
                                   std::uint32_t minor,
                                   SearchHandler handler);
    /// Stops a search without (re)connecting. The last search of a target sends ReleaseService only while connected;
    /// a lost daemon session already dropped the request, so the search is removed locally and true is returned.
    [[nodiscard]] bool StopSearch(SearchId search_id);
    [[nodiscard]] std::vector<std::uint16_t> GetAvailableInstances(std::uint16_t service, std::uint16_t instance) const;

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
    using SearchTarget = std::pair<std::uint16_t, std::uint16_t>;

    struct Search final
    {
        SearchTarget target;
        SearchHandler handler;
    };

    static constexpr std::chrono::milliseconds kDefaultConnectTimeout{1000};

    [[nodiscard]] bool EnsureConnected();
    [[nodiscard]] bool Connect(std::chrono::milliseconds timeout = kDefaultConnectTimeout);
    [[nodiscard]] bool SendIfConnected(const score::someip::sd_control_protocol::Message& message);
    [[nodiscard]] bool RequestService(std::uint16_t service,
                                      std::uint16_t instance,
                                      std::uint8_t major,
                                      std::uint32_t minor);
    [[nodiscard]] bool ReleaseService(std::uint16_t service, std::uint16_t instance);
    void OnAvailability(std::uint16_t service, std::uint16_t instance, bool available);
    /// Caller must hold search_mutex_.
    [[nodiscard]] std::vector<std::uint16_t> FindAvailableInstances(const SearchTarget& target) const;
    [[nodiscard]] bool IsTargetSearched(const SearchTarget& target) const;
    void CallHandler(SearchId search_id);
    void RemoveUnsearchedAvailability();
    [[nodiscard]] static bool IsMatchingSearch(const SearchTarget& target,
                                               std::uint16_t service,
                                               std::uint16_t instance) noexcept;

    [[nodiscard]] bool CreateConnection();
    [[nodiscard]] bool StartConnection();
    [[nodiscard]] bool WaitUntilReady(std::chrono::milliseconds timeout);
    [[nodiscard]] bool SendRegistrationRequest();
    /// Caller must hold state_mutex_. True only when the connection is ready and registered with the daemon.
    [[nodiscard]] bool IsConnected() const;
    [[nodiscard]] bool Send(const score::someip::sd_control_protocol::Message& message);
    void OnNotify(score::cpp::span<const std::uint8_t> data);
    void CloseConnection() noexcept;
    [[nodiscard]] bool IsDispatchingHandlerOnCurrentThread() const;

    score::message_passing::IClientFactory& client_factory_;
    SubscriptionStateHandler subscription_state_handler_;

    score::cpp::pmr::unique_ptr<score::message_passing::IClientConnection> connection_;

    std::mutex connect_mutex_;
    std::recursive_mutex state_mutex_;
    std::condition_variable_any state_condition_;
    score::message_passing::IClientConnection::State state_{
        score::message_passing::IClientConnection::State::kStarting};
    // At most one Connect is active: this pin keeps Stop callbacks non-blocking.
    bool registration_in_progress_{false};
    bool registered_{false};

    // Serializes search state, send/release operations, and handler dispatch. Recursive locking preserves callbacks'
    // ability to start or stop searches.
    mutable std::recursive_mutex search_mutex_;
    std::map<SearchId, Search> searches_;
    std::set<SearchTarget> available_;

    // A handler may call back into this instance while disconnected. Track its executing thread per instance rather
    // than using thread_local state; that callback must fail fast instead of blocking on its own registration. Other
    // message_passing callback threads cannot be identified portably by this instance and may wait on connect_mutex_.
    mutable std::mutex dispatch_mutex_;
    std::thread::id dispatching_thread_{};
};

}  // namespace score::someip_sd

#endif  // SCORE_SOMEIP_SD_CLIENT_SD_CLIENT_H
