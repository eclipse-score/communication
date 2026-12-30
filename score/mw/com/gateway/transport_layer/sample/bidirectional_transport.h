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
#ifndef SCORE_MW_COM_GATEWAY_TRANSPORT_LAYER_SAMPLE_BIDIRECTIONAL_TRANSPORT_H_
#define SCORE_MW_COM_GATEWAY_TRANSPORT_LAYER_SAMPLE_BIDIRECTIONAL_TRANSPORT_H_

#include "score/concurrency/long_running_threads_container.h"
#include "score/mw/com/gateway/transport_layer/sample/configuration/hypervisor_socket_configuration.h"
#include "score/mw/com/gateway/transport_layer/sample/i_bidirectional_transport.h"
#include "score/mw/com/gateway/transport_layer/sample/message_framer.h"
#include "score/mw/com/gateway/transport_layer/sample/messages/gateway_messages.h"
#include "score/mw/com/gateway/transport_layer/sample/pending_request_tracker.h"
#include "score/mw/com/gateway/transport_layer/transport_error.h"

#include "score/mw/com/gateway/transport_layer/sample/i_pending_request_tracker.h"
#include "score/mw/com/gateway/transport_layer/sample/unique_socket.h"

#include <score/callback.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <queue>

namespace score::mw::com::gateway
{

/// \brief Implements a bidirectional transport layer that can send and receive messages over TCP sockets.
/// \details The class manages the connection state, handles incoming messages, and dispatches them to a user-defined
/// message handler callback.
class BidirectionalTransport : public IBidirectionalTransport
{
    friend class BidirectionalTransportAttorney;  // For testing purposes only

  public:
    explicit BidirectionalTransport(HyperVisorSocketConfiguration socket_config) noexcept;
    BidirectionalTransport(HyperVisorSocketConfiguration socket_config,
                           std::unique_ptr<IMessageFramer> message_framer,
                           std::unique_ptr<IPendingRequestTracker> pending_tracker) noexcept;
    ~BidirectionalTransport() override;

    BidirectionalTransport(const BidirectionalTransport&) = delete;
    BidirectionalTransport& operator=(const BidirectionalTransport&) = delete;
    BidirectionalTransport(BidirectionalTransport&&) = delete;
    BidirectionalTransport& operator=(BidirectionalTransport&&) = delete;

    /// \brief Initializes the send and receive sockets and starts the related threads.
    /// Blocks until the first connection is established.
    score::Result<void> Setup() override;
    void Shutdown() override;

    bool IsConnected() const override;

    /// \brief Send a request message for a maximum of retries. Expects to receive ACK response for this message.
    score::Result<void> SendRequest(TransportMessage& message) override;
    /// \brief Send a notification message without expected ACK response.
    score::Result<void> SendNotification(TransportMessage& message) override;

    /// \brief Set a callback that will handle incoming messages. If not set incoming messages will be dropped.
    /// \param handler The callback to handle incoming messages.
    void SetMessageHandler(MessageHandler handler) override;

    /// \brief Set a callback that will be informed about changes of the connection state. Disconnects caused by
    /// Shutdown() are not reported.
    void SetConnectionStateHandler(ConnectionStateHandler handler) override;

  private:
    /// \brief Item of the dispatch queue: a received message or a change of the connection state.
    struct DispatchItem
    {
        /// \brief The received message, or nullptr for a change of the connection state.
        std::unique_ptr<TransportMessage> message;
        /// \brief The new connection state, only relevant if message is nullptr.
        bool is_connected;
    };

    /// \brief Queues the change of the connection state for the dispatch thread, if a handler has been set.
    void DispatchConnectionStateChange(const bool is_connected);

    /// \brief Send the given message and wait for the ACK response with the same sequence number.
    /// Returns error if unknown sequence number, timeout ocurres or disconnect happens.
    score::Result<void> TrySendAndWaitForAck(TransportMessage& message, const std::uint32_t sequence);

    score::Result<void> SetupSendSocket(score::cpp::stop_token stop_token);
    score::Result<void> SetupListenSocket();

    /// \brief Handles in loop that sockets are setup and connected. Calls receiving function if connected.
    void ConnectionLoop(score::cpp::stop_token stop_token);
    /// \brief Listening for incoming connections. If successfully accepted, receive socket will be set up.
    bool WaitForConnection(score::cpp::stop_token stop_token);
    /// \brief Until stopped or disconnect happens, listens for incoming messages and triggers deserialization of
    /// message.
    void ReceiveUntilDisconnect(score::cpp::stop_token stop_token);
    void CleanupSocketsForReconnection();
    /// \brief Loop that waits for messages in the dispatch queue and calls the message handler callback for those
    /// messages.
    void DispatchLoop(const score::cpp::stop_token& stop_token);

    void HandleIncomingMessage(std::unique_ptr<TransportMessage> message);
    /// \brief Updates the acknowledgment status of pending requests based on the received response message.
    void HandleResponse(std::unique_ptr<TransportMessage> response);

    /// \brief Sends ACK for the given sequence number.
    score::Result<void> SendAck(const std::uint32_t sequence);

    HyperVisorSocketConfiguration socket_config_;

    UniqueSocket send_socket_;
    std::mutex send_mutex_;

    UniqueSocket listen_socket_;
    UniqueSocket receive_socket_;

    std::atomic<bool> is_connected_{false};

    MessageHandler message_handler_;
    std::atomic<bool> has_message_handler_{false};
    ConnectionStateHandler connection_state_handler_;
    std::atomic<bool> has_connection_state_handler_{false};

    // Dispatch queue: incoming non-ACK messages are pushed here by the receive loop and
    // processed by a dedicated dispatch thread. This decouples the receive loop from the
    // message handler, so the handler can call SendRequest() without blocking ACK reception.
    std::queue<DispatchItem> dispatch_queue_;
    std::mutex dispatch_mutex_;
    std::condition_variable dispatch_cv_;
    std::atomic<bool> dispatch_shutdown_{false};

    std::unique_ptr<IMessageFramer> message_framer_;
    std::unique_ptr<IPendingRequestTracker> pending_tracker_;

    static constexpr int kMaxSendRetries = 5U;

    // Intentionally keeping at the end to ensure that it's destroyed first during shutdown.
    score::concurrency::LongRunningThreadsContainer threads_;
};

}  // namespace score::mw::com::gateway

#endif  // SCORE_MW_COM_GATEWAY_TRANSPORT_LAYER_SAMPLE_BIDIRECTIONAL_TRANSPORT_H_
