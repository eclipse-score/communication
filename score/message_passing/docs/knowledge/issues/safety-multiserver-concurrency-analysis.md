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
Scope: QNX callback concurrency, recursive calls, capacity measures and traceability; tooling 3.2.1
Owner: unassigned; safety review required
Evidence checked: 2026-12-16; callback contract/source inspection and explicit safety baseline, not safety acceptance

## Finding

The [failure-mode analysis](../../../dependability/safety_analysis/failure_modes.trlc)
now scopes callback non-overlap failures to single-worker servers, matching the
[server contract](../../../i_server.h). Multiworker callbacks may overlap within
one session without violating that guarantee. This contract correction does not
complete the concurrency safety argument, its measures or traceability.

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
- The [reply-storage correction](functionality-qnx-server-reply-serialization.md)
  covers payload access and record reuse only.
  The
  [listener quiescence](functionality-qnx-server-stop-quiescence.md),
  [allocation review](functionality-allocation-containment.md) and
  [analysis completeness](safety-analysis-completeness.md) remain independent concerns.
- [Callback requirement debt](requirements-multiserver-callback-sequencing.md)
  and [engine design debt](architecture-dispatch-channel-command-queue-design.md)
  are separate artifact updates, not substitutes for safety review.

## Next Check

### Callback Failure-Mode Alignment (Resolved)

Resolution: 2026-12-16; `ConnectCallbackIsInvokedOutOfSequence`,
`DisconnectCallbackIsInvokedOutOfSequence` and
`MessageCallbackIsInvokedOutOfSequence` are updated to version 2. Each describes
its callback overlapping another callback of the same `IServer` when exactly
one server worker is configured. The guarantee spans sessions and includes
callbacks routed through `IConnectionHandler`; it is not merely per-session
serialization. The descriptions and effects no longer imply a general callback
execution-order or multiworker non-overlap guarantee.

The typed callback-interface mappings and ASIL B from synchronized upstream
main are retained. No FTA alias, assessment or versioned measure references
these records in the current authored baseline. The
[safety BUILD](../../../dependability/safety_analysis/BUILD) has no FTA sources
and [assessments](../../../dependability/safety_analysis/assessments.trlc) is
empty. Before this correction, the explicit dependability-analysis test fails
with 67 missing references to Root Causes, including all three callback modes.
No causes, measures or sufficiency judgments are invented to clear that gap.
Permitted multiworker access to shared application state remains a separate
safety concern, not a violation of the single-worker guarantee.

The multiserver documentation review accepts existing and newly exposed FTA
completeness findings as non-blocking debt while the baseline FTAs are unfinished.
Keep the checks enabled and report their actual results; this review boundary
does not establish safety acceptance.

### Remaining Concurrency Review

Review the affected callback failure effects, causes, internal measures,
integrator obligations and versioned requirement links against the actual
QNX paths. Distinguish the implemented N-1 permit bound from unqualified
application/protocol dependency cycles and stop/lifetime behavior.
Review test allocation and traceability without assigning invented
requirements or promoting untraced implementation tests into coverage claims.

Use the [existing explicit safety/SEooC checks](../build-and-test.md)
and inspect generated reports and skipped inputs. The rebased 3.2.1 failure-mode
parser test passes, while architecture validation retains seven inherited
findings and client class comparison has three remaining representation
findings. Host QNX implementation validation is still skipped, and the
[standalone component trace check](tooling-component-parent-trace-targets.md)
retains 51 baseline parent-target findings. None resolves the concurrency
argument or establishes safety acceptance.
This record remains open for those independent concurrency arguments and
traceability gaps. The resolved callback-contract subsection does not establish
safety acceptance or close independently unresolved runtime and tooling findings.
