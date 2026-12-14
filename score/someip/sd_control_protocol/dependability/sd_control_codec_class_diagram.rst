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

SD Control Codec Class Design
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

``SDControlCodec`` encodes and decodes the messages that local applications (clients) and the SD daemon exchange
over ``score::message_passing`` (service identifier ``someip_sd``). Clients send requests, the SD daemon sends
notifications. ``kRegister`` is the only message sent with a reply request; the reply is a ``kRegister`` message
that carries the client id assigned by the SD daemon.

.. uml:: sd_control_codec_class_diagram.puml
   :align: center
   :alt: SD Control Codec Class Diagram
   :width: 100%

Functions
"""""""""

The public API (``sd_control_protocol.h``) consists of ``Encode``, ``Decode`` and ``IsClientOpcode``. All are
``noexcept``, ``[[nodiscard]]`` and allocate no memory.

- ``Encode(message)`` checks the opcode and the flag and returns the encoded ``Buffer``
  (``std::array<std::uint8_t, kMessageSize>``) or an ``ErrorCode``.
- ``Decode(data)`` checks size, protocol version, opcode and flag and returns the decoded ``Message`` or an
  ``ErrorCode``.
- ``IsClientOpcode(opcode)`` returns ``true`` for the opcodes a client sends (``kRegister`` to
  ``kStopOfferService``). The SD daemon uses it to reject notifications sent by a client.

Messages
""""""""

.. list-table::
   :header-rows: 1
   :widths: 25 15 60

   * - Opcode
     - Direction
     - Meaning and parameters
   * - ``kRegister``
     - client to daemon
     - request (with reply) for the client id; the reply carries ``client_id``
   * - ``kRequestService``
     - client to daemon
     - find ``service``/``instance`` (``major``, ``minor``) and notify its availability
   * - ``kReleaseService``
     - client to daemon
     - undo ``kRequestService`` including all subscriptions of the client to ``service``/``instance``
   * - ``kSubscribe``
     - client to daemon
     - subscribe ``eventgroup`` of ``service``/``instance`` (``major``) once the instance is available
   * - ``kUnsubscribe``
     - client to daemon
     - undo ``kSubscribe``
   * - ``kOfferService``
     - client to daemon
     - offer ``service``/``instance`` (``major``, ``minor``) via SOME/IP-SD
   * - ``kStopOfferService``
     - client to daemon
     - undo ``kOfferService``
   * - ``kAvailability``
     - daemon to client
     - ``service``/``instance`` (``major``, ``minor``) became available (``flag`` 1) or unavailable (``flag`` 0)
   * - ``kSubscriptionState``
     - daemon to client
     - subscription of ``eventgroup`` acknowledged (``flag`` 1), not acknowledged or lost (``flag`` 0)

Wire layout
"""""""""""

Protocol version ``kProtocolVersion`` (1), multi-byte integers little endian, ``kMessageSize`` (16) bytes:

====== ====== ======================================
Offset Size   Content
====== ====== ======================================
0      1      version
1      1      opcode
2      2      service
4      2      instance
6      1      major version
7      1      flag, 0 or 1
8      4      minor version
12     2      eventgroup
14     2      client id
====== ====== ======================================
