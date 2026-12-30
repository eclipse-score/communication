<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Single-Pending-Request Protocol Scope

Status: resolved
Area: requirements
Scope: ordinary queued request/reply protocol, separate from callback non-overlap
Owner: unassigned
Evidence checked: 2026-12-16; approved scope decision and source inspection

## Finding

`ServerProcessesSinglePendingRequest@2` in
[component requirements](../../../dependability/requirements/component_requirements.trlc)
requires the ordinary `ClientConnection` request/reply protocol to defer a later
accepted request while an earlier request awaits its reply on that connection.
The ordinary [client queue](../../../client_send_queue.cpp) implements this
through one pending-reply slot. An initial request can be sent directly by the
helper while still participating in that slot; "queued protocol" does not mean
every request must first enter the FIFO.

The QNX [server input path](../../../qnx_dispatch/qnx_dispatch_server.cpp)
dispatches each REQUEST without a pending-request guard. The revised requirement
does not promise server-side enforcement against arbitrary native peers.
Single-worker callback non-overlap does not itself prevent a later callback
after an earlier callback returns without replying.

## Evidence

- `QnxDispatchServer::ServerConnection::ProcessInput` invokes REQUEST handlers
  directly; its [declaration](../../../qnx_dispatch/qnx_dispatch_server.h)
  contains no pending-request state or execution guard.
- `ClientSendQueue::SendWaitReply`, `SendWithCallback`, `HandleReply` and
  `DrainUnderLock` implement the ordinary client's reply-slot discipline.
  Failed-send cleanup releases its reservation; stopping cancels pending and
  queued requests. Local admission remains bounded and can return an error.
- The [server design](../../../dependability/software_unit_design/qnx_dispatch_server.rst)
  describes this limit without claiming native-peer enforcement.
- [Callback requirement alignment](requirements-multiserver-callback-sequencing.md)
  and [concurrency safety analysis](safety-multiserver-concurrency-analysis.md)
  have independent scope and status.

## Resolution

Resolution: 2026-12-16; requirements review selected the ordinary queued
`ClientConnection` protocol scope. Version 2 replaces the unqualified server-side
withholding obligation in version 1. The existing record identity, ASIL B,
parent and component allocation are retained; no authored downstream pin or
test annotation references this record. No runtime guard or callback lock is
added, and this documentation correction does not establish new test coverage.

[Direct blocking transactions](functionality-qnx-direct-send-wait-reply.md)
that bypass the reply slot remain deferred. Their request-specific correlation,
mixing with queued requests and nested-call progress need a separate reviewed
design; they are not covered by this guarantee.
