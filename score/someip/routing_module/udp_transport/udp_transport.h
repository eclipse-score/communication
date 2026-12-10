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
#ifndef SCORE_SOMEIP_ROUTING_MODULE_UDP_TRANSPORT_UDP_TRANSPORT_H
#define SCORE_SOMEIP_ROUTING_MODULE_UDP_TRANSPORT_UDP_TRANSPORT_H

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*someip_payload_release_handler)(void* owner);
typedef struct someip_transport_socket someip_transport_socket;

/* Embed this descriptor in routing-owned storage passed as owner; the release handler ends the send's use of it. */
typedef struct
{
    someip_payload_release_handler release;
    void* owner;
    /* Reserved for the transport until the release. */
    unsigned int transport_references;
} someip_payload_release_context;

/* Implemented by the platform transport. Except for wakeup, call on the data-path thread only. */

/* Opens or reuses a UDP socket on the port for all local IPv4 addresses. If socket is non-null, it receives the
 * stable, non-owning handle, valid until transport shutdown. Repeated calls for the same port return the same handle.
 * Returns 0 or an errno. */
int someip_transport_open_udp_socket(unsigned short port, someip_transport_socket** socket);

/* Sends one UDP datagram through a handle returned by someip_transport_open_udp_socket(). The header, destination,
 * and payload are read-only; the header and destination are used only during this call. Context shall point to a
 * non-null someip_payload_release_context with a non-null release
 * handler, embedded in its routing-owned owner allocation.
 * Ownership of context transfers at entry, and someip_routing_release_payload(context) is called exactly once per
 * invocation, including on failure and for an empty payload. The payload remains valid and unchanged until that
 * callback. The release handler may run before this call returns or on any thread; it shall be thread-safe and
 * non-blocking. Returns 0 if the datagram was accepted by the local network stack, otherwise an errno; later network
 * loss is not reported. */
int someip_transport_send_datagram(someip_transport_socket* socket,
                                   const unsigned char destination_ip[4],
                                   unsigned short destination_port,
                                   const unsigned char header[16],
                                   const unsigned char* payload,
                                   unsigned int payload_size,
                                   void* context);

/* Copies a packet range into destination; returns 0 or an error. The range must lie within the packet. */
int someip_transport_copy_packet(const void* packet, unsigned int offset, unsigned int size, void* destination);

/* Wakes the data-path thread; callable from any thread. */
void someip_transport_wakeup(void);

/* Implemented by the routing module; polling and datagram callbacks run on the data-path thread. */

void someip_routing_prepare_logging(void);

/* Returns 0 or an errno, which fails loading the module. */
int someip_routing_start(void);

/* Stops the routing bridge after startup or when starting the data-path thread fails. */
void someip_routing_stop(void);

/* Processes pending routing work; called before received datagrams are handled. */
void someip_routing_poll(void);

/* packet identifies platform-specific datagram storage and is valid only during the call. */
void someip_routing_datagram(unsigned short local_port,
                             const unsigned char sender_ip[4],
                             unsigned short sender_port,
                             const void* packet,
                             unsigned int size);

/* Releases the payload context passed to someip_transport_send_datagram(); callable from any thread. */
void someip_routing_release_payload(void* context);

#ifdef __cplusplus
}
#endif

#endif /* SCORE_SOMEIP_ROUTING_MODULE_UDP_TRANSPORT_UDP_TRANSPORT_H */
