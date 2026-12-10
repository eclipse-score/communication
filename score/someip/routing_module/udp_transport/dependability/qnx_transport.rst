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

QNX UDP Transport
^^^^^^^^^^^^^^^^^

The QNX transport is the production deployment. It runs inside io-sock, the QNX network stack, as module
``mods-someip-routing.so``. ``qnx/module.c`` registers the module and ``qnx/transport.c`` implements the transport with
kernel sockets.

Data-path thread
""""""""""""""""

- Loading the module prepares logging, initializes the wakeup semaphore, starts the routing module and creates one
  kernel thread, the data-path thread. Unloading is refused, because there is no coordinated stop of the kernel
  thread.
- The kernel thread calls ``someip_routing_poll()``, drains the pending sockets and then waits for the next wakeup,
  at most 1 s.
- ``someip_transport_wakeup()`` posts a POSIX semaphore.

Receiving
"""""""""

- The receive upcall runs in the network stack with the receive buffer locked. It only marks the socket pending and
  wakes the kernel thread.
- The kernel thread drains each pending socket with non-blocking ``soreceive()``, at most 32 datagrams per socket and
  wakeup. It passes each datagram as mbuf chain to ``someip_routing_datagram()`` and frees it when the call returns.
- ``someip_transport_copy_packet()`` copies from the mbuf chain with ``m_copydata()``.
- Truncated datagrams are dropped and logged like short datagrams.

Sending
"""""""

- The header is copied into a packet header mbuf. The payload is attached without copying as read-only external
  storage, one mbuf per memory page, because drivers require physically contiguous buffers.
- The datagram is sent with non-blocking ``sosend()``, which consumes the mbuf chain also on failure.
- The free callback of the payload mbufs calls ``someip_routing_release_payload()`` after the last of them is freed,
  on the thread that frees it. The payload mbufs are counted in the ``transport_references`` field of the release
  descriptor, so sending allocates only mbufs. When the release happens depends on the network driver. The release
  handler shall be thread-safe and non-blocking; it shall not release a LoLa sample directly from this callback thread.
- An empty payload is released before the call returns.

The transport contract test uses a fake release callback and does not verify io-sock mbuf or driver behavior.
The host-side page-fragment test verifies fragment sizing at virtual page boundaries, not physical contiguity or NIC
behavior.

Sequences
"""""""""

.. uml:: qnx_transport_receive_sequence.puml
   :align: center
   :alt: Receiving datagrams in the io-sock module

.. uml:: qnx_transport_send_sequence.puml
   :align: center
   :alt: Sending datagrams in the io-sock module
