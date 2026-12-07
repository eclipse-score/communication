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

Linux UDP Transport
^^^^^^^^^^^^^^^^^^^

The Linux transport runs the routing module in the standalone process ``linux_routing_module``, which is used for
testing. It implements ``udp_transport.h`` with Linux sockets.

Data-path thread
""""""""""""""""

- The main thread prepares logging, handles SIGINT and SIGTERM, creates the wakeup descriptor with
  ``someip_linux_transport_init()`` and starts the routing module. It is the data-path thread until a signal stops
  the process.
- It repeatedly calls ``someip_linux_transport_poll()``, which calls ``someip_routing_poll()``, waits for the UDP
  sockets or a wakeup, at most 1 s, and passes received datagrams to the routing bridge.
- ``someip_transport_wakeup()`` writes to an eventfd.

Receiving
"""""""""

- The transport requires UDP support for ``SO_PEEK_OFF`` and fails initialization if it is unavailable.
- It peeks the datagram length and sender and leaves the datagram in the socket receive queue while
  ``someip_transport_copy_packet()`` uses ``SO_PEEK_OFF`` and ``MSG_PEEK`` to copy headers and selected payloads
  directly into their destinations. It consumes the datagram after the routing callback returns.
- Recoverable UDP socket errors are logged and the affected socket is retried after 100 ms; other sockets and wakeups
  remain active. Invalid descriptors and unrecoverable poll or socket errors stop the process.

Sending
"""""""

``someip_transport_send_datagram()`` sends header and payload from separate buffers with non-blocking ``sendmsg()``.
The kernel copies both, so the payload is released before the call returns.

Sequences
"""""""""

.. uml:: linux_transport_receive_sequence.puml
   :align: center
   :alt: Receiving datagrams in the Linux transport