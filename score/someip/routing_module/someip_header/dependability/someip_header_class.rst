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

SOME/IP Header
^^^^^^^^^^^^^^

``SomeipHeader`` implements the SOME/IP message header format shared by the RX and TX paths.

``SomeipMessageHeaderParser`` validates one fixed-size SOME/IP header and its declared length against the bytes remaining in a datagram. It does not copy packet data, filter message types, or apply routing state; the RX path performs those operations.

``Parse(header, bytes_remaining_in_datagram)`` returns the service and method/event IDs, client and session IDs, protocol and interface versions, message type, return code, total message size, and payload size. It returns an error for an incomplete header, unsupported protocol version, a length below eight, or a message extending past the remaining datagram bytes.

The length field is big endian and counts bytes after the length field. Thus the fixed eight-byte suffix (client ID, session ID, protocol version, interface version, message type, return code) is subtracted to obtain the payload size. An empty payload is valid.

``SomeipMessageHeaderWriter`` writes a header into 16 bytes of storage. It encodes every field in network byte order
and sets the length field to the payload size plus eight. ``TxHandler`` writes the header of each notification it sends
with it.

Wire format
"""""""""""

All multi-byte fields are unsigned and encoded in network byte order (big endian). The fixed header is 16 bytes;
the payload, if any, starts at offset 16.

.. list-table:: SOME/IP message header
   :header-rows: 1
   :widths: 8 10 22 60

   * - Offset
     - Size
     - Field
     - Meaning
   * - 0
     - 2
     - Service ID
     - Identifies the service.
   * - 2
     - 2
     - Method ID / Event ID
     - Identifies the method or event; for notifications this is the Event ID.
   * - 4
     - 4
     - Length
     - Number of bytes from offset 8 to message end: the 8-byte suffix plus payload.
   * - 8
     - 2
     - Client ID
     - First half of the Request ID.
   * - 10
     - 2
     - Session ID
     - Second half of the Request ID.
   * - 12
     - 1
     - Protocol Version
     - Only version ``1`` is parsed; the TX path writes ``1``.
   * - 13
     - 1
     - Interface Version
     - Service interface major version.
   * - 14
     - 1
     - Message Type
     - ``0x02`` denotes Notification; the parser returns other types for filtering.
   * - 15
     - 1
     - Return Code
     - Message return code.
   * - 16
     - variable
     - Payload
     - ``Length - 8`` bytes. A zero-length payload is valid.

The total message size is ``8 + Length`` bytes. A Length smaller than 8 is malformed, and the declared total must
not exceed the bytes remaining in the UDP datagram.

.. uml:: someip_header_class.puml
   :align: center
   :alt: SOME/IP Header Classes
