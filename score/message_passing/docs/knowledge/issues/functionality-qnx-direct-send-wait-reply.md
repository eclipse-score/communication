<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Design Direct Blocking Request-Reply Transactions

Status: open
Area: functionality
Scope: direct SendWaitReply without ordinary client-queue serialization; QNX path
Owner: unassigned; protocol and runtime review required
Evidence checked: 2026-12-08; source inspection and explicit requirements-first decision

## Intended Direction and Current Behavior

Requirements review allowed direct blocking `SendWaitReply` calls without
client-side queue serialization and explicitly deferred runtime work until
after requirements alignment and the upstream rebase. This does not relax the
asynchronous `SendWithCallback` queue or remove upstream lifetime/race fixes.

The current [facade](../../../client_connection.cpp) still delegates blocking
calls to [ClientSendQueue](../../../client_send_queue.cpp). Blocking and
asynchronous requests share one pending-reply slot. The
[wire protocol](../../../client_server_communication.h) has REQUEST and REPLY
codes but no transaction identifier; the
[QNX transport](../../../qnx_dispatch/qnx_dispatch_engine.cpp) writes requests
and reads reply payloads later through that shared connection.
Simply bypassing the queue would not establish correct reply matching for
concurrent calls on the same connection.

## Constraints

- Provide transaction-specific reply correlation for direct calls, including
  when responses complete out of order on one shared client connection.
- Agree how server `Reply` associates with a request, including nested
  callbacks and deferred/cross-thread replies; a connection alone does not
  identify multiple concurrent transactions.
- Preserve [lifetime operation admission](../../../client_connection_lifetime.h),
  descriptor retirement, cancellation behavior and active buffer lifetime.
  `ExecuteTransaction` is an existing lifetime hook, not a correlation mechanism.
- Retain caller-owned QNX blocking admission, client-worker rejection and
  same-caller permit release. The N-1 limit is not global deadlock freedom.
- Keep ordinary asynchronous queue behavior intact. Explicitly review/gate
  any changed ordering or backend behavior; no uniform Linux concurrency
  guarantee is established by this requirements stage.

## Next Check

Choose the native transaction or protocol-correlation design before changing
the engine/server API. Review
[single-pending-request obligations](requirements-server-single-pending-request.md)
and [safety debt](safety-multiserver-concurrency-analysis.md) independently.

Focused verification must hold one call pending while another uses the same
client connection, return replies out of order and check each caller's payload.
Also cover mixing direct/queued requests, nested calls, stop/retirement during
an active transaction, failures and permit restoration. Existing queued-call
tests do not establish this future behavior.
