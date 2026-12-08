<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Review the Multiserver Concurrency Safety Analysis

Status: open
Area: safety
Scope: QNX callback concurrency, recursive calls, capacity measures and traceability; tooling 3.1.0
Owner: unassigned; safety review required
Evidence checked: 2026-12-04; source inspection and native tests, not safety acceptance

## Finding

The [failure-mode analysis](../../../dependability/safety_analysis/failure_modes.trlc)
contains assumptions that server callbacks do not overlap. The current
[server contract](../../../i_server.h) retains serialization only for
single-worker servers; multiworker callbacks may overlap within one session.
The formal safety analysis, measures, assumptions and traceability have not
yet been revised for this code-first integration.

The [blocking limiter](../../../blocking_call_limiter.h) and
[QNX admission path](../../../qnx_dispatch/qnx_dispatch_engine.cpp) reserve
one server worker from tracked `SendWaitReply` calls and reject client workers.
That mechanism is not a general deadlock-freedom argument: it does not count
every direct OS send or application blocking operation, qualify arbitrary
recursive depth, or eliminate dependencies involving the ordinary client's
pending request slot, native callback locks or application locks.

Concurrent access to application state, allocation resources and reply
storage, as well as listener/connection lifetime across workers, needs its
own argument. The upstream client lifetime/retirement fixes are preserved;
they do not establish equivalent server/OCB protection.

## Evidence

- [Native blocking tests](../../../qnx_dispatch_blocking_call_test.cpp)
  exercise pools of one, two and three workers, shared/separate outgoing
  engines, reserved-worker progress, mutual requests and permit restoration.
  The 74-case dispatch aggregate passed in a QNX OS 8.0 x86_64 guest.
  Those cases are bounded runtime evidence, not all-topology qualification.
- [Client tests](../../../client_connection_test.cpp) and
  [lifetime helper](../../../client_connection_lifetime.h) retain the
  existing admission, cancellation and descriptor-retirement mechanisms.
- Existing [reply-storage review](functionality-qnx-server-reply-serialization.md),
  [listener quiescence](functionality-qnx-server-stop-quiescence.md),
  [allocation review](functionality-allocation-containment.md) and
  [analysis completeness](safety-analysis-completeness.md) remain open concerns.
- [Callback requirement debt](requirements-multiserver-callback-sequencing.md)
  and [engine design debt](architecture-dispatch-channel-command-queue-design.md)
  are separate artifact updates, not substitutes for safety review.

## Next Check

### Deferred Callback Failure-Mode Alignment

Requirements review on 2026-12-08 confirmed that callback non-overlap is a
single-worker guarantee only. Local edits to the three callback failure modes
were undone because upstream main already contains newer failure-mode work.
Import and review that upstream baseline before changing the safety analysis.

The synchronized upstream main at `3f9c7dab` also upgrades `score_tooling` to
3.2.1 and supplies typed callback-interface mappings. Its callback contract
comments allow concurrency across sessions but still assume non-overlap within
one session. That assumption does not match the agreed multiworker contract.
Preserve these upstream artifacts during the rebase and resolve the remaining
multiserver-specific discrepancy in a separate reviewed safety change.

Re-evaluate the successors of `ConnectCallbackIsInvokedOutOfSequence`,
`DisconnectCallbackIsInvokedOutOfSequence` and
`MessageCallbackIsInvokedOutOfSequence` against the revised contract. Scope any
sequencing/non-overlap failure to an actual guaranteed configuration; do not
treat permitted multiworker overlap as a violation of that guarantee or
discard the separate risks of concurrent application-state access.
Review the newer API mappings, versions, causes and measures together rather
than replaying edits onto the old records by name. This work remains open;
neither the requirement change nor the upstream import is safety acceptance.

### Remaining Concurrency Review

Review the affected callback failure effects, causes, internal measures,
integrator obligations and versioned requirement links against the actual
QNX paths. Distinguish the implemented N-1 permit bound from unqualified
application/protocol dependency cycles and stop/lifetime behavior.
Review test allocation and traceability without assigning invented
requirements or promoting untraced implementation tests into coverage claims.

Use the [existing explicit safety/SEooC checks](../build-and-test.md)
and inspect generated reports and skipped inputs. Main already has seven
architecture findings, and unit analysis encountered an Ubuntu snapshot
download failure before artifact validation; neither is a safety acceptance.
The later client-unit attempt completed with 12 known representation findings,
while host QNX unit validation remained skipped. These outcomes do not resolve
the concurrency argument.
Resolve this documentation-debt record in the reviewed analysis-fix commit
with its evidence. Independently unresolved runtime and tooling findings
must remain visible.
