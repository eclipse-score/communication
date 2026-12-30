<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Synchronize the Client Blocking-Call Design

Status: resolved
Area: architecture
Scope: ClientConnection blocking admission, engine context and permit lifetime; tooling 3.1.0
Owner: unassigned; architecture review required
Evidence checked: 2026-12-07; source/design comparison, unit/render and published-HTML checks
Resolution: 2026-12-07; synchronized client blocking artifacts in this documentation commit

## Finding

The [client unit design](../../../dependability/software_unit_design/client_connection.rst)
and its [blocking-send activity](../../../dependability/software_unit_design/client_connection_send_wait_reply_activity.puml)
described callback-context rejection with `EAGAIN` at code-first integration. The current
[facade](../../../client_connection.cpp) first calls
`ISharedResourceEngine::TryBeginBlockingCall`, propagates refusal, then delegates
to the unchanged `ClientSendQueue::SendWaitReply`.

Successful admission is paired with `EndBlockingCall` by a scope that retains
shared engine ownership until delegation and permit release finish.
This includes validation failures, transport/reply errors and cancellation.
The existing lifetime helper still owns admitted-operation retirement and
descriptor protection; the permit is not a replacement for that fence.

The [QNX engine](../../../qnx_dispatch/qnx_dispatch_engine.cpp) bases admission
on the calling worker's engine, even when the outgoing connection belongs to
another engine. It rejects client workers and connect callbacks that still hold
native listener attributes, and limits other tracked server calls to N-1 of
that caller's N-worker pool, returning `EDEADLK`.
The connect-callback restriction is a [temporary mitigation](functionality-qnx-connect-callback-blocking.md),
not a safe-unlocking implementation.
`IsOnClientCallbackThread` separately controls client-side cleanup and
endpoint dispatch. Callback kind alone is not a universal thread classifier.

The [Unix Domain backend](../../../unix_domain/unix_domain_engine.cpp)
remains a single-worker implementation with its own rejection policy.
Do not infer full cross-backend or arbitrary-deadlock qualification from the
QNX policy or the Linux tests.

## Evidence

- [Engine interface](../../../i_shared_resource_engine.h) and
  [client API](../../../i_client_connection.h).
- [Client facade tests](../../../client_connection_test.cpp) check refusal,
  balanced permit release and preservation through stop/retirement, alongside
  upstream late-error, queue and descriptor-lifetime regressions.
  All 59 facade cases passed in the QNX guest on 2026-12-04.
- [Native blocking tests](../../../qnx_dispatch_blocking_call_test.cpp) cover
  foreign-engine contexts, capacity refusal/progress and permit restoration.
- The [type-comparison record](tooling-client-connection-unit-design-types.md)
  and [safety debt](safety-multiserver-concurrency-analysis.md) remain distinct.
  The tooling 3.1.0 client-unit build completed with the 12 known field-type
  representation findings; it did not compare this activity's behavior to C++.

## Resolution

The unit prose, blocking activity, selected class note and operation/context
inventory now describe backend admission before helper validation, retained
engine ownership and same-caller release after helper completion. Internal
API declarations and platform success/refusal sequences cover the three
new context/permission methods.

The owning client unit and render targets build. Its existing 12 field-type
representation findings remain tracked separately. The explicit client HTML
test passed, validating the 21 published diagrams and their navigation.
Engine and server HTML checks also passed; the architectural check retains
only the seven inherited findings after adding real method coverage.
Runtime code and the recorded 2026-12-04 behavior are unchanged.

## Retained Check Procedure

Synchronize the selected class/operation inventory, blocking-send activity,
client prose and relevant internal API/context descriptions. Preserve admission
before helper validation and release after helper completion. Replace only
the obsolete blocking-rejection description; retry and receive `EAGAIN`
paths are not changed.

Run the owning unit, render and explicit HTML checks from the repository root.
Inspect class-comparison findings and unavailable inputs separately from
rendering. Resolve this record in the documentation-fix commit with reviewed
artifact agreement and recorded check outcomes, without weakening the
existing validation workflow.
