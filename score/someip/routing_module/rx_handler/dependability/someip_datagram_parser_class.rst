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

SOME/IP Datagram Parser
^^^^^^^^^^^^^^^^^^^^^^^

``SomeipDatagramParser`` iterates over the SOME/IP messages of a received datagram. It is templated on a concrete
packet reader, so ``Size()`` and ``Copy()`` calls are statically dispatched. ``UdpPacketReader`` forwards ``Copy()``
to the platform transport's ``someip_transport_copy_packet()``.

For each message, the parser copies only the fixed 16-byte header into stack storage and validates it with
``SomeipMessageHeaderParser``. ``NextMessage()`` returns the header metadata and payload offset of the next message
of any message type and advances by its total message size; it does not copy or flatten the payload. ``RxHandler``
drops non-notification messages and copies the payload of a selected notification from the packet storage into its
LoLa sample. QNX reads the mbuf chain directly; Linux peeks the UDP receive queue. When the datagram is exhausted the
parser returns an empty optional; malformed framing or a packet-read failure returns an error and stops iteration.

.. uml:: someip_datagram_parser_class.puml
   :align: center
   :alt: SOME/IP Datagram Parser Class

Sequences
"""""""""

.. uml:: someip_datagram_parser_sequence.puml
   :align: center
   :alt: SOME/IP datagram notification parsing and payload delivery
