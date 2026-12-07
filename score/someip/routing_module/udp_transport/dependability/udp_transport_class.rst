..
   # *******************************************************************************
   # Copyright (c) 2026 Contributors to the Eclipse Foundation
   #
   # See the NOTICE file(s) distributed with this work for additional
   # information regarding copyright ownership.
   #
   # This program and the accompanying materials are made available under the
   # terms of the Apache License Version 2.0 which is available at
   # https://www.apache.org/licenses/LICENSE-2.0
   #
   # SPDX-License-Identifier: Apache-2.0
   # *******************************************************************************

UDP Transport
^^^^^^^^^^^^^

The UDP transport moves UDP datagrams between the network and the routing module through the C interface
``udp_transport.h``. The build selects one implementation: QNX kernel sockets inside io-sock, the production
deployment, or Linux sockets in a standalone process, which is used for testing.

The transport owns the data-path thread. It calls ``someip_routing_poll()`` and the datagram callbacks of the routing
bridge on that thread. ``someip_transport_wakeup()`` wakes the data-path thread from any thread; wakeups while it is
awake coalesce. Transport messages are logged through mw::log by the routing bridge and limited to 255 bytes.

``someip_transport_open_udp_socket()`` opens a UDP socket on a local port for all local IPv4 addresses. Opening an
open port succeeds; sockets are never closed. Receiving and sending share these sockets. TX services request a stable,
non-owning handle during open; RX services omit the handle because they only need the socket registered for receiving.
Calls for the same port return the same handle, which remains valid until transport shutdown.

Receiving
"""""""""

For each received datagram holding at least a SOME/IP header, the transport calls ``someip_routing_datagram()`` with
the local port, the sender endpoint and a platform-specific packet handle, which is valid only during the call.
Shorter datagrams are dropped and logged at most once per second; the next log reports the number suppressed.

``UdpPacketReader`` reads the packet through ``someip_transport_copy_packet()``, which copies a range of the packet
directly into a destination, e.g. a LoLa sample slot. Its calls are statically dispatched. ``Copy()`` returns false if
the range does not lie within the packet or the transport reports a read failure.

Sending
"""""""

``someip_transport_send_datagram()`` sends one UDP datagram through an opened socket handle. TX services pass the
handle retained during local service registration, avoiding a port lookup for each datagram. The send uses the header
only during the call and retains the payload until it calls ``someip_routing_release_payload()`` with the context of
the call. It calls it exactly once per call, including
when sending fails or the payload is empty, possibly before returning and from any thread. The payload is read-only and shall remain
unchanged until it is released. The context points to a routing-owned release descriptor; its handler is invoked with
the descriptor's owner context and ends the send's use of the storage containing the descriptor. The transport owns
the descriptor from the start of the call until the release and may use its reserved ``transport_references`` field
meanwhile. It returns 0 or the errno of a failed local send; datagrams lost after a successful return are not
reported.

The Linux ``udp_transport_send_contract_test`` uses a fake transport to retain payload pointers and release contexts
in a controlled order, including from another thread and before the send call returns. It verifies the interface
contract only; platform-specific tests for QNX mbuf attachment and Linux ``sendmsg()`` will be added with their
respective implementations.

.. uml:: udp_transport_class.puml
   :align: center
   :alt: UDP Transport Classes
