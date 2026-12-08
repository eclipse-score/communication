<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Review Server Single-Pending-Request Enforcement

Status: open
Area: requirements
Scope: request admission and reply correlation, separate from callback non-overlap
Owner: unassigned; requirements and protocol review required
Evidence checked: 2026-12-08; source and requirement inspection on synchronized main

## Finding

`ServerProcessesSinglePendingRequest@1` in
[component requirements](../../../dependability/requirements/component_requirements.trlc)
requires the server to withhold a later sent-with-reply callback on a connection
until the previous request has been replied to. The QNX
[server input path](../../../qnx_dispatch/qnx_dispatch_server.cpp) dispatches
each REQUEST to the callback or handler without a pending-request guard.

The ordinary [client queue](../../../client_send_queue.cpp) has one pending
reply slot and queues later requests. This client-side discipline does not
prove enforcement against native peers, nor does one server worker prevent a
later callback after an earlier callback returns without replying.

The reviewed direction for [direct blocking calls](functionality-qnx-direct-send-wait-reply.md)
also permits bypassing that client serialization. The intended server/protocol
obligation therefore needs a separate decision; it was not relaxed or declared
satisfied by the single-worker callback-requirement update.

## Evidence

- `QnxDispatchServer::ServerConnection::ProcessInput` invokes REQUEST handlers
  directly; its [declaration](../../../qnx_dispatch/qnx_dispatch_server.h)
  contains no pending-request state or execution guard.
- `ClientSendQueue::SendWaitReply`, `SendWithCallback`, `HandleReply` and
  `DrainUnderLock` implement the ordinary client's reply-slot discipline.
- The [server design](../../../dependability/software_unit_design/qnx_dispatch_server.rst)
  describes this limit without claiming native-peer enforcement.
- [Callback requirement alignment](requirements-multiserver-callback-sequencing.md)
  and [concurrency safety analysis](safety-multiserver-concurrency-analysis.md)
  have independent scope and status.

## Next Check

Agree whether this is an internally enforced server requirement, a guarantee
restricted to the ordinary queued protocol, or a peer/integrator obligation.
Review that decision together with direct-call correlation and nested-call
progress before changing versions, allocation or runtime behavior. Do not add
a callback lock merely to make the current requirement appear satisfied.
