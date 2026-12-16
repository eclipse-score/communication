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
#include "score/someip/routing_module/udp_transport/udp_transport.h"

// clang-format off
/* io-sock's kernel headers require this include order. */
#include <sys/cdefs.h>
#include <sys/param.h>
#include <sys/kernel.h>
#include <sys/module.h>
#include <sys/systm.h>
#include <machine/atomic.h>
#include <sys/malloc.h>
#include <sys/proc.h>
#include <sys/sysctl.h>
#include <sys/kthread.h>
#include <qnx/qnx_modload.h>
#include <sys/time.h>
#include <sys/socket.h>
#include <sys/socketvar.h>
#include <sys/mbuf.h>
#include <sys/refcount.h>
#include <sys/uio.h>
#include <netinet/in.h>
// clang-format on

#include "score/someip/routing_module/udp_transport/log.h"
#include "score/someip/routing_module/udp_transport/qnx/page_fragments.h"
#include "score/someip/routing_module/udp_transport/qnx/transport.h"
#include "score/someip/routing_module/udp_transport/qnx/wakeup_signal.h"

MALLOC_DEFINE(M_SOMEIP_MODULE, "someip_module", "SOME/IP module");

#define SOMEIP_HEADER_SIZE 16U
#define MAX_PAYLOAD_FRAGMENTS 4U
/* Bounds the work per socket and wakeup, so a busy socket cannot starve routing work. */
#define MAX_DATAGRAMS_PER_DRAIN 32U
#define MAX_DATAGRAM_SIZE 65536U
/* Safety net only: every source of work wakes the kernel thread. */
#define WAKEUP_TIMEOUT_MS 1000U

_Static_assert(SOMEIP_HEADER_SIZE <= MHLEN, "SOME/IP header must fit in a packet-header mbuf");

/* The SDK only forward-declares struct uio; this is the FreeBSD 13.5 layout used by io-sock. */
enum uio_rw
{
    UIO_READ,
    UIO_WRITE
};

enum uio_seg
{
    UIO_USERSPACE,
    UIO_SYSSPACE,
    UIO_NOCOPY
};

struct uio
{
    struct iovec* uio_iov;
    int uio_iovcnt;
    off_t uio_offset;
    ssize_t uio_resid;
    enum uio_seg uio_segflg;
    enum uio_rw uio_rw;
    struct thread* uio_td;
};

struct someip_transport_socket
{
    unsigned short port;
    struct socket* socket;
    /* Set by the receive upcall, cleared by the kernel thread before draining. */
    unsigned int rx_pending;
    struct someip_transport_socket* next;
};

/* Only accessed by the kernel thread; sockets are never closed. */
static struct someip_transport_socket* sockets;
static someip_log_limiter short_datagram_limiter;
static someip_log_limiter truncated_datagram_limiter;

static int receive_upcall(struct socket* so __unused, void* arg, int waitflag __unused)
{
    struct someip_transport_socket* entry = arg;
    /* Runs in the network stack with the receive buffer locked, so it only marks and wakes. */
    atomic_store_rel_int(&entry->rx_pending, 1U);
    someip_transport_wakeup();
    return SU_OK;
}

static struct someip_transport_socket* find_socket(unsigned short port)
{
    for (struct someip_transport_socket* entry = sockets; entry != NULL; entry = entry->next)
    {
        if (entry->port == port)
        {
            return entry;
        }
    }
    return NULL;
}

int someip_transport_open_udp_socket(unsigned short port, struct someip_transport_socket** socket_out)
{
    if (socket_out != NULL)
    {
        *socket_out = NULL;
    }
    struct someip_transport_socket* existing = find_socket(port);
    if (existing != NULL)
    {
        if (socket_out != NULL)
        {
            *socket_out = existing;
        }
        return 0;
    }
    struct someip_transport_socket* entry = malloc(sizeof(*entry), M_SOMEIP_MODULE, M_NOWAIT | M_ZERO);
    if (entry == NULL)
    {
        someip_log(SOMEIP_LOG_ERROR, "allocating the socket entry for port %u failed", port);
        return ENOMEM;
    }
    /* TODO: size SO_RCVBUF for event rate x drain latency; UDP drops silently on overflow. */
    int ret = socreate(AF_INET, &entry->socket, SOCK_DGRAM, IPPROTO_UDP, curthread->td_ucred, curthread);
    if (ret == 0)
    {
        struct sockaddr_in address;
        memset(&address, 0, sizeof(address));
        address.sin_len = sizeof(address);
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_ANY);
        address.sin_port = htons(port);
        ret = sobind(entry->socket, (struct sockaddr*)&address, curthread);
        if (ret != 0)
        {
            soclose(entry->socket);
        }
    }
    if (ret != 0)
    {
        someip_log(SOMEIP_LOG_ERROR, "opening the UDP socket on port %u failed: %d", port, ret);
        free(entry, M_SOMEIP_MODULE);
        return ret;
    }
    entry->port = port;
    /* Datagrams may arrive before the upcall is installed; the next drain picks them up. */
    entry->rx_pending = 1U;
    SOCKBUF_LOCK(&entry->socket->so_rcv);
    soupcall_set(entry->socket, SO_RCV, receive_upcall, entry);
    SOCKBUF_UNLOCK(&entry->socket->so_rcv);
    entry->next = sockets;
    sockets = entry;
    if (socket_out != NULL)
    {
        *socket_out = entry;
    }
    return 0;
}

#if !defined(SOMEIP_QNX_TX_COPY_PAYLOAD)
static void payload_fragment_freed(struct mbuf* packet)
{
    someip_payload_release_context* context = packet->m_ext.ext_arg1;
    if (refcount_release(&context->transport_references))
    {
        someip_routing_release_payload(context);
    }
}

static unsigned int page_fragment_count(const unsigned char* payload, unsigned int size)
{
    const uintptr_t first_page = (uintptr_t)payload >> PAGE_SHIFT;
    const uintptr_t last_page = ((uintptr_t)payload + size - 1U) >> PAGE_SHIFT;
    return (unsigned int)(last_page - first_page) + 1U;
}
#endif

int someip_transport_send_datagram(someip_transport_socket* entry,
                                   const unsigned char destination_ip[4],
                                   unsigned short destination_port,
                                   const unsigned char header[SOMEIP_HEADER_SIZE],
                                   const unsigned char* payload,
                                   unsigned int payload_size,
                                   void* context)
{
    /* A rejected call still owns the transferred release context. */
    if ((destination_ip == NULL) || (header == NULL) || ((payload_size > 0U) && (payload == NULL)))
    {
        someip_routing_release_payload(context);
        return EINVAL;
    }
    if (entry == NULL)
    {
        someip_routing_release_payload(context);
        return ENOTCONN;
    }

#if defined(SOMEIP_QNX_TX_COPY_PAYLOAD)
    /* Benchmark variant: copies header and payload into one mbuf and releases the sample immediately. */
    const int datagram_size = (int)(SOMEIP_HEADER_SIZE + payload_size);
    if (datagram_size > (int)MCLBYTES)
    {
        someip_routing_release_payload(context);
        return EMSGSIZE;
    }
    struct mbuf* packet = (datagram_size <= (int)MHLEN) ? m_gethdr(M_NOWAIT, MT_DATA)
                                                        : m_getcl(M_NOWAIT, MT_DATA, M_PKTHDR);
    if (packet == NULL)
    {
        someip_routing_release_payload(context);
        return ENOMEM;
    }
    /* Leaves leading space for the UDP and IP headers, as for the zero-copy header mbuf. */
    M_ALIGN(packet, datagram_size);
    memcpy(mtod(packet, unsigned char*), header, SOMEIP_HEADER_SIZE);
    if (payload_size > 0U)
    {
        memcpy(mtod(packet, unsigned char*) + SOMEIP_HEADER_SIZE, payload, payload_size);
    }
    packet->m_len = datagram_size;
    packet->m_pkthdr.len = datagram_size;
    someip_routing_release_payload(context);
#else
    /* Keep the header in writable mbuf storage; only the payload is attached zero-copy. */
    struct mbuf* packet = m_gethdr(M_NOWAIT, MT_DATA);
    if (packet == NULL)
    {
        someip_routing_release_payload(context);
        return ENOMEM;
    }

    /* Write the header into the mbuf */
    M_ALIGN(packet, SOMEIP_HEADER_SIZE);
    memcpy(mtod(packet, void*), header, SOMEIP_HEADER_SIZE);
    packet->m_len = SOMEIP_HEADER_SIZE;
    packet->m_pkthdr.len = SOMEIP_HEADER_SIZE + payload_size;

    if (payload_size == 0U)
    {
        someip_routing_release_payload(context);
    }
    else
    {
        /* Allocate all fragments before attaching the sample, so allocation failure cannot partially transfer it. */
        const unsigned int fragments = page_fragment_count(payload, payload_size);
        struct mbuf* data[MAX_PAYLOAD_FRAGMENTS] = {NULL};
        int allocated = (fragments <= MAX_PAYLOAD_FRAGMENTS) ? 1 : 0;
        for (unsigned int index = 0U; (allocated != 0) && (index < fragments); ++index)
        {
            data[index] = m_get(M_NOWAIT, MT_DATA);
            allocated = (data[index] != NULL) ? 1 : 0;
        }
        if (allocated == 0)
        {
            for (unsigned int index = 0U; index < MAX_PAYLOAD_FRAGMENTS; ++index)
            {
                if (data[index] != NULL)
                {
                    m_free(data[index]);
                }
            }
            m_freem(packet);
            someip_routing_release_payload(context);
            return (fragments <= MAX_PAYLOAD_FRAGMENTS) ? ENOMEM : EMSGSIZE;
        }

        /* Each fragment holds one reference; the last free releases the send context. */
        someip_payload_release_context* release_context = context;
        refcount_init(&release_context->transport_references, fragments);

        /* Attach each fragment to the mbuf chain, extending the packet with the payload fragments. */
        struct mbuf* tail = packet;
        const unsigned char* fragment = payload;
        unsigned int remaining = payload_size;
        for (unsigned int index = 0U; index < fragments; ++index)
        {
            const unsigned int fragment_size =
                someip_qnx_page_fragment_size((uintptr_t)fragment, remaining, PAGE_SIZE);
            MEXTADD(data[index],
                    (char*)fragment,
                    fragment_size,
                    payload_fragment_freed,
                    release_context,
                    NULL,
                    M_RDONLY,
                    EXT_MOD_TYPE);
            data[index]->m_len = (int)fragment_size;
            tail->m_next = data[index];
            tail = data[index];
            fragment += fragment_size;
            remaining -= fragment_size;
        }
    }
#endif

    struct sockaddr_in destination;
    memset(&destination, 0, sizeof(destination));
    destination.sin_len = sizeof(destination);
    destination.sin_family = AF_INET;
    memcpy(&destination.sin_addr.s_addr, destination_ip, sizeof(destination_ip[0]) * 4U);
    destination.sin_port = htons(destination_port);
    /* sosend consumes the complete mbuf chain, including when it returns an error. */
    return sosend(entry->socket, (struct sockaddr*)&destination, NULL, packet, NULL, MSG_DONTWAIT, curthread);
}

int someip_transport_copy_packet(const void* packet, unsigned int offset, unsigned int size, void* destination)
{
    m_copydata((const struct mbuf*)packet, (int)offset, (int)size, (char*)destination);
    return 0;
}

/* Returns 1 if the budget was used up before the receive buffer was empty, 0 otherwise. */
static int drain_socket(struct someip_transport_socket* entry)
{
    for (unsigned int count = 0U; count < MAX_DATAGRAMS_PER_DRAIN; ++count)
    {
        struct uio receive;
        memset(&receive, 0, sizeof(receive));
        receive.uio_resid = MAX_DATAGRAM_SIZE;
        receive.uio_segflg = UIO_SYSSPACE;
        receive.uio_rw = UIO_READ;
        receive.uio_td = curthread;
        struct sockaddr* from = NULL;
        struct mbuf* packet = NULL;
        int flags = MSG_DONTWAIT;
        const int ret = soreceive(entry->socket, &from, &receive, &packet, NULL, &flags);
        const unsigned int length = (packet != NULL) ? m_length(packet, NULL) : 0U;
        if ((ret == 0) && (from != NULL) && ((flags & MSG_TRUNC) == 0) && (length >= SOMEIP_HEADER_SIZE))
        {
            const struct sockaddr_in* sender = (const struct sockaddr_in*)from;
            someip_routing_datagram(
                entry->port, (const unsigned char*)&sender->sin_addr.s_addr, ntohs(sender->sin_port), packet, length);
        }
        else if ((ret == 0) && ((flags & MSG_TRUNC) != 0))
        {
            uint64_t suppressed = 0U;
            if (someip_log_limiter_check(&truncated_datagram_limiter, &suppressed))
            {
                someip_log(SOMEIP_LOG_WARNING,
                           "truncated datagram on port %u (suppressed %llu)",
                           entry->port,
                           (unsigned long long)suppressed);
            }
        }
        else if ((ret == 0) && (length < SOMEIP_HEADER_SIZE))
        {
            uint64_t suppressed = 0U;
            if (someip_log_limiter_check(&short_datagram_limiter, &suppressed))
            {
                someip_log(SOMEIP_LOG_WARNING,
                           "short datagram on port %u (suppressed %llu)",
                           entry->port,
                           (unsigned long long)suppressed);
            }
        }
        if (packet != NULL)
        {
            m_freem(packet);
        }
        if (from != NULL)
        {
            free(from, M_SONAME);
        }
        if (ret != 0)
        {
            if ((ret != EWOULDBLOCK) && (ret != EAGAIN))
            {
                someip_log(SOMEIP_LOG_ERROR, "receiving on port %u failed: %d", entry->port, ret);
            }
            return 0;
        }
    }
    return 1;
}

void someip_qnx_transport_run(void* arg __unused)
{
    someip_log(SOMEIP_LOG_INFO, "kernel thread started (tid %d)", someip_thread_id());
    for (;;)
    {
        someip_routing_poll();
        for (struct someip_transport_socket* entry = sockets; entry != NULL; entry = entry->next)
        {
            /* Cleared before draining, so datagrams arriving meanwhile mark the socket again. */
            if ((atomic_readandclear_int(&entry->rx_pending) != 0U) && (drain_socket(entry) != 0))
            {
                atomic_store_rel_int(&entry->rx_pending, 1U);
                someip_transport_wakeup();
            }
        }
        someip_wakeup_wait(WAKEUP_TIMEOUT_MS);
    }
}
