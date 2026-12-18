<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Defer Safe Blocking from QNX Connect Callbacks

Status: deferred; temporary refusal implemented
Area: functionality
Scope: native open attributes, callback blocking admission and OCB attachment
Owner: unassigned; native lifecycle review required
Evidence checked: 2026-12-16; source inspection and PR-scope decision

## Why Full Unlocking Is Deferred

The [native open handler](../../../qnx_dispatch/qnx_dispatch_engine.cpp) holds
the listener's attribute lock through `ProcessConnect`, including the
application's connect callback. The N-1 blocking limit alone cannot preserve
progress: a connect callback on A can wait on B while B requests A, whose
reserved worker then waits for that same listener lock.

Releasing attributes around `ProcessConnect` also changes synchronization of
native open verification, `AttachConnection`/`iofunc_ocb_attach`, concurrent
opens and detach-triggered disconnects. The single-worker callback guarantee
must remain intact. This is not currently an application use case, so the
multiserver PR does not change native locking.

Preliminary budget for a full implementation is 20-40 production lines plus
150-250 native-test lines, excluding documentation. Review complexity is the
cross-path lifetime and locking proof, not the number of changed lines.

## Temporary Mitigation

`io_open` saves a thread-local connect-callback flag, marks it while calling
`ProcessConnect`, and restores its previous value before unlocking attributes.
`TryBeginBlockingCall` rejects this context with `EDEADLK` before taking any
server permit, including calls through another outgoing engine. The ordinary
client scope therefore has no permit to release on refusal.

The [native blocking-call tests](../../../qnx_dispatch_blocking_call_test.cpp)
cover both outgoing-engine arrangements with two server workers and check that
a later message callback still has blocking capacity. The 2026-12-16 fresh
QNX aggregate passed all 107 cases; see the
[verification inventory](../qnx-dispatch-engine-verification.md).
These cases do not establish safe unlocking or general deadlock freedom. Direct OS calls, synchronous
connection establishment and application blocking remain outside this guard.

## Next Check

Revisit only when connect-callback blocking becomes a required use case.
Agree where to release and reacquire attributes, keep native verification and
OCB binding synchronized, and preserve one-worker callback non-overlap.
Add a bounded A-connect-to-B-to-A regression, concurrent-open/attach checks,
and stop/disconnect overlap tests before removing the refusal. Keep
[listener quiescence](functionality-qnx-server-stop-quiescence.md) and native
OCB lifetime evidence separate from the attribute-lock argument.
