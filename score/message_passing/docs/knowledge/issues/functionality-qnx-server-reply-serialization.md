<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Establish QNX Server Reply Serialization and Record Reuse

Status: resolved for reply-record access and reuse
Area: functionality
Scope: Reply payload access, native read retirement and single-record membership
Owner: unassigned
Evidence checked: 2026-12-16; implementation, agreed admission discipline and focused test scope

## Original Finding

Each connection has one embedded `reply_message_`. Previously, `Reply` copied the payload
into that record before acquiring `send_mutex_`, then appended the same record
to the outgoing intrusive FIFO without checking whether it was already linked.

`ProcessReadRequest` accessed the queued record and its payload under the mutex
through the native `MsgReplyv` attempt, then unlinked it. That lock did not
protect the preceding payload copy in another `Reply` invocation. A repeated
reply before retirement can also reuse the same storage and attempt duplicate
intrusive membership.

## Resolution

`Reply` now acquires `send_mutex_` before checking `reply_pending_`, copying the
payload and linking the record. An occupied slot returns `ENOBUFS` before
mutation, including when the queued reply has an empty payload. The flag is set
on admission and cleared only when `ProcessReadRequest` unlinks that reply,
under the same mutex. Retiring a notification does not clear it.

The read mutex already spans `MsgReplyv`, so a concurrent reply cannot change
the borrowed vector while that call is active. It can wait for retirement and
then admit the next reply. No reply pool, new allocation or transaction ID is
introduced. The private intrusive-node membership query is not exposed or bypassed.

Retirement still occurs after an ignored native reply error; this change
preserves that existing policy rather than claiming successful delivery.

## Evidence

- [Server implementation](../../../qnx_dispatch/qnx_dispatch_server.cpp):
  `Reply` and `ProcessReadRequest`.
- [Server declarations](../../../qnx_dispatch/qnx_dispatch_server.h):
  one reply record, the queue mutex and its cross-thread access comment.
- [Server contract](../../../i_server.h): single-worker callback serialization
  and no general multiworker sequencing.
  [Connection interface](../../../i_server_connection.h) does not state a
  QNX occupied-slot rejection.
- Three focused cases in the
  [mocked server tests](../../../qnx_dispatch_mocked_server_test.cpp) cover
  pending empty replies and notification retirement, native-attempt failure
  reuse, and payload stability through a controlled OSAL read overlapping an
  application reply. These are implementation tests, not new requirement coverage.
- On 2026-12-16 all 110 aggregate cases pass in a fresh QNX OS 8.0 x86_64
  guest, including the three new request-backed cases. The explicit server
  HTML test passes and the architecture render target builds; see the
  [verification inventory](../qnx-dispatch-server-verification.md).

## Remaining Boundaries

- This slot guard is not
  [server single-pending-request enforcement](requirements-server-single-pending-request.md)
  or request-specific reply correlation. The ordinary client queue is unchanged.
- Application-held connection pointers still require lifetime coordination
  with disconnect; taking an object's mutex cannot retain a retired object.
- Native event/reply errors retain their
  [independent failure-policy review](functionality-qnx-server-outgoing-error-policy.md).
  Local queuing does not establish event delivery or client receipt.
- The [multiserver callback requirement](requirements-multiserver-callback-sequencing.md)
  still provides no general multiworker serialization guarantee. The focused
  OSAL-mocked cases do not qualify every native scheduling or lifetime interleaving.
