<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# QNX Dispatch Engine Verification Evidence

Read when interpreting engine test coverage, development evidence or the
distinction between documentation checks and QNX implementation analysis.
Scope: the [engine unit design](../../dependability/software_unit_design/qnx_dispatch_engine.rst).
Evidence: source review and the dated runtime/design checks below.
Historical pilot runs and focused shutdown reproductions have distinct scopes.

## Source Review Boundary

The pilot inspected the [engine](../../qnx_dispatch/qnx_dispatch_engine.cpp),
[runner](../../qnx_dispatch/dispatch_thread_runner.cpp),
[timed queue](../../timed_command_queue.cpp), their declarations, the
[engine interface](../../i_shared_resource_engine.h) and
[future helper](../../non_allocating_future/non_allocating_future.h).
The [concrete server](../../qnx_dispatch/qnx_dispatch_server.cpp) establishes
adapter subclasses and separate reply/notification storage, not an expansion
of the engine unit's ownership boundary.

## Existing Test Evidence

| Source/cases | Scope and remaining limits |
| --- | --- |
| [Runner tests](../../dispatch_thread_runner_test.cpp) | Unstarted lifetime, successful startup/destruction and four checked setup-failure death cases through OSAL mocks. No concurrent-stop or restart-after-stop qualification. |
| [Engine tests](../../qnx_dispatch_engine_test.cpp) | Setup failures, construction/destruction with a dispatch-block error, endpoint/resource-manager/protocol cases and null/nonmatching owner cleanup. The cleanup smoke case is not matching-owner cancellation or a submission-barrier test. |
| `ServerStart_Unsuccessful`, `ServerStartStop` | Attachment error and start/stop behavior. |
| `ServerStop_DetachFailure` | Native detach error is logged before termination; no success-shaped stopping return. |
| `ServerOpenCheckFailure`, `ServerOpenCheckSuccess`, `ServerOpenCheckSuccessConnectionAttached` | Open verification errors, attribute-lock scope and OCB binding. |
| `ServerWriteChecks*`, `ServerReadChecks*`, `ServerIoMsg*` | Native adapter guards/delegation through OSAL mocks, not exhaustive native callback/lifetime qualification. |
| `PosixEndpoint` | Register/unregister and disconnect completion. |
| `PosixEndpointEventFailures` | Two event-registration error logs and one send-error log while removal still runs; not the complete client's readiness and later delivery. |
| `PosixEndpointCoidDeathPulse` | Nonmatching, obsolete and different-ID lookup results. Its input callback explicitly unregisters the endpoint, producing the later disconnect callback. |
| `SendProtocolMessageFailure`, `ReceiveProtocolMessageFailure` | Write errors, read errors and zero-byte `EPIPE`; not exhaustive short-write or borrowed-buffer lifetime coverage. |
| [Timed queue tests](../../timed_command_queue_test.cpp) | Immediate/timed execution, equal-deadline ordering, owner-key cleanup/capture destruction and null-key distinction, not native timer delivery. |
| [Resource-path tests](../../qnx_resource_path_test.cpp) | Identifier bounds/path formation, not QNX transport/dispatch. |
| `ClientFactory_RejectsEngineWithoutClientWorker` | Fatal diagnostic and termination at QNX client-factory construction with client functionality disabled. |
| `ClientOnlyEngineCanSendAndReceiveReplies` | Native request/reply with client functionality enabled and no server workers in the outgoing engine. |
| `ConnectCallbackIsRefusedForConnectionsOfAnyEngine` | Two server workers; connect-callback blocking calls through shared and separate outgoing engines return `EDEADLK` without sending. A later message callback can still acquire the permit and complete a request. This qualifies the temporary refusal, not safe native attribute unlocking. |

## Recorded Runtime Baselines

With the conservative connect-callback refusal and disabled-client-factory
check on 2026-12-16, a fresh QNX OS 8.0 x86_64 VM run passed all 107 aggregate
cases: the 104-case baseline plus the three admission cases above. The common
client runtime test and explicit client/engine HTML tests also passed, and the
architecture render target built. Architectural validation retained the seven
inherited `client_server_async_integration.puml` findings. This evidence covers
the temporary refusal and factory boundary, not safe native open unlocking or
the independent reply-record ownership question.

A fresh, non-cached VM run on 2026-11-19 passed all 54 cases in
`qnx_dispatch_test`. The supporting QNX baseline on 2026-11-17 passed 6
`timed_command_queue_test` and 4 `qnx_resource_path_test` cases.
Guest logs identified QNX OS 8.0 on x86_64.

These are retained run results, not executions repeated by research relocation
or fault-injection proofs for the new review records. The dispatch suite mixes
OSAL-mocked and backend integration cases. From the repository root, with the
configured SDK/runner prerequisites:

```sh
bazel test --config=qnx //score/message_passing:qnx_dispatch_test //score/message_passing:timed_command_queue_test //score/message_passing:qnx_resource_path_test
```

Public forwarding targets build the guest image and launch the VM. Inspect the
guest log and XML, not just the number of Bazel test targets.

### Listener Shutdown Regression

On 2026-12-11, the multiserver branch was rebased onto upstream main
`571246f0`, retaining the extracted `EngineConfig` payload-size behavior.
Before the closure correction, all 84 aggregate cases passed, but new
retained-write probes demonstrated early stopping return with one and three
workers. Retained opens instead waited for their native connection callouts.

An isolated comparison on untouched main retained its original attribute
locking. Its 66 existing cases and retained-open probe passed; the retained-write
probe alone failed because stopping returned before input and disconnect
completion. Thus the demonstrated gap predates the multiserver lock relaxation.
The exact upstream #1618 pure-virtual/open interleaving was not reproduced.

With listener-scoped native OCB retirement and checked detach, all 93 QNX
aggregate cases pass in each of three fresh runs. The public native library
also builds. The eight native
[shutdown cases](../../qnx_dispatch_server_test.cpp) cover open/write,
one/three workers and stop/destruction; two active target writes leave a third
worker able to handle another listener. The new death case checks detach
failure containment, and existing attachment-failure cases check reservation
rollback. The guest identifies QNX OS 8.0 on x86_64.

The [shutdown record](issues/functionality-qnx-server-stop-quiescence.md)
owns the native boundary, observed flag values, correction and remaining
qualification limits. These runtime results do not clear QNX unit analysis,
establish a finite shutdown deadline or accept the safety argument.

Both owning engine/server host unit and render targets build, and both
explicit HTML/SVG integrity tests pass. Fresh architecture validation retains
the seven inherited integration-sequence findings. Both host QNX implementation
validation logs still report `SKIPPED` for missing inputs. The Linux client
and Unix Domain runtime suites pass.

### Native Callout Concurrency

On 2026-12-12, the expanded native aggregate passes all 104 cases in each of
three fresh runs (312 case executions), and the public native library builds. The owning
[concurrency matrix](qnx-dispatch-engine.md#native-callout-concurrency)
distinguishes native lifetime exclusion from attribute/event/FIFO data locks.

| Cases in the native server suite | Discriminating scope |
| --- | --- |
| `NativeCloseWaitsForIoEntryAndTail` | Six read/write/message combinations pause before native attribute locking or after unlocking. Successful detach returns, but same-OCB close and listener stopping wait for native group retirement. |
| `LastClientCloseWaitsForReadTail` | A successful read has replied and its last client descriptor closes, while the native read tail still excludes close. Listener stopping waits for that deferred cleanup. |
| `DisconnectOverlapHonorsWorkerCount` | Close for another OCB runs on the detach caller. Multiworker callback overlap is allowed; the reproduced one-worker serialization failure is corrected by retaining the input attribute lock. |
| `MessageRegistrationCanOverlapWriteOnSameOcb` | At least two native I/O groups use one OCB while multiworker input has released attributes; close remains excluded. This is not per-session I/O serialization. |
| `RegistrationCannotMutateAnEventDuringDelivery` | A real registered ping event is held at native delivery while another group fetches replacement registration. Before correction its buffer changed; with the event mutex it remains stable and registration completes after delivery without lock inversion. |

The probes delegate real native binding/lock/unlock/close operations and use
the public VM target, not a simulated binding reference count.
They do not establish every combine/unblock/SDK interleaving, arbitrary
application-held pointer safety or single-reply-record access/reuse.
Existing recursive-call/N-1 and earlier shutdown regressions remain passing.
Both owning unit/render targets build and both explicit engine/server HTML/SVG
tests pass. The host QNX implementation validation logs still report `SKIPPED`
for missing required inputs; runtime and rendering do not clear that analysis gap.

## Documentation and Implementation Checks Are Separate

### Synchronized Upstream Main

The 2026-12-08 rebase imports main `3f9c7dab` and tooling 3.2.1, preserving the
new upstream failure modes exactly. Fresh public QNX test logs identify OS 8.0
x86_64 and show 59 client cases and 74 dispatch aggregate cases passing,
including the two/three-worker N-1 capacity controls. The public QNX library
also builds. Direct blocking-call concurrency remains deferred.

All seven owning client/engine/server unit, render and architecture targets
build; all three explicit HTML/SVG integrity tests execute and pass. The
published views remain 21 client, 12 engine and nine server diagrams.
Client class comparison now reports three helper-type qualification findings;
architecture retains seven inherited findings. Both host QNX implementation
validation logs still report `SKIPPED` because required inputs are absent.
The [standalone component trace failure](issues/tooling-component-parent-trace-targets.md)
is separate baseline debt, not safety acceptance.

### Multiserver Integration Baseline

Fresh runs on 2026-12-04 used Bazel 8.8.2 and the repository's tooling 3.1.0 pin:

| Runtime revision | QNX facade cases | QNX dispatch aggregate cases |
| --- | --- | --- |
| Main `b63f0a17` | 58 passed | 56 passed |
| Multiserver integration | 59 passed | 74 passed |

The integration retains all six runner baseline cases, moving setup-failure
checks to channel creation or runner allocation. The two endpoint-context
death controls now name client-worker confinement; registered-event cleanup
regressions are retained. New modes/permits and the
[blocking-call suite](../../qnx_dispatch_blocking_call_test.cpp) add 18 aggregate
cases, including reserved-worker progress, mutual requests and direct N-1
capacity controls for two- and three-worker pools. Guest logs
identify QNX OS 8.0 on x86_64; no all-topology or shutdown qualification follows.

Main's three render targets built, while architecture validation reported
seven inherited findings in `client_server_async_integration.puml`.
The unit-analysis build stopped fetching the pinned Ubuntu snapshot indexes
with HTTP 502/503 before artifact validation. These outcomes do not clear
the [engine artifact debt](issues/architecture-dispatch-channel-command-queue-design.md)
or [safety debt](issues/safety-multiserver-concurrency-analysis.md).

The subsequent client-unit attempt recovered the snapshot fetch and completed,
reproducing the [12 known field-type findings](issues/tooling-client-connection-unit-design-types.md).
Both host QNX unit wrappers also built, but their validation logs still report
`SKIPPED` because required implementation inputs are absent. Manual HTML tests
were not run in this code-integration stage.

### Existing Entry Points and Analysis Limits

On 2026-12-07, all owning client/engine/server unit and render targets built.
The three explicit HTML integrity tests executed and passed, checking the
published 21 client, 12 engine and nine server views and caption navigation.
The new engine blocking activity and construction anchor are covered.
Architecture validation retains seven inherited findings; client class
comparison retains the 12 known representation differences, and host QNX
implementation validation is still skipped.

The source-grounded [engine artifact update](issues/architecture-dispatch-channel-command-queue-design.md)
and [client blocking update](issues/architecture-client-blocking-call-design.md)
are resolved. The [ref-qualifier parser gap](issues/tooling-class-method-ref-qualifiers.md),
callback requirements, safety analysis and independent runtime qualification
remain separate. Runtime suites were not rerun for these documentation-only changes.

```sh
bazel build //score/message_passing:qnx_dispatch_engine //score/message_passing/dependability/software_unit_design:qnx_dispatch_engine_render
bazel test //score/message_passing/dependability/software_unit_design:qnx_dispatch_engine_html_test
```

The wrapper consumes diagram-parser outputs; the render target uses real
PlantUML. The HTML contract checks published views and caption navigation.
None proves C++ implementation fidelity or complete behavioral coverage.

With the current 3.2.1 tooling pin, the Linux-only wrapper selects no implementation on
Linux and is incompatible with QNX. The observed `validation.log` reports
`SKIPPED` because required inputs are absent. Its test list also remains empty;
this inventory adds no requirement-coverage claim or QNX-test attachment to
the Linux wrapper. See [the QNX analysis record](issues/tooling-qnx-unit-analysis.md).

The source-level descriptive inventory covers both engine paths, not complete
qualification. Independent review records track
[timer rearming](issues/functionality-qnx-overdue-timer-rearming.md),
[progress errors](issues/functionality-qnx-dispatch-progress-errors.md),
[registration failure policy](issues/functionality-qnx-endpoint-registration-failures.md)
and [worker confinement](issues/functionality-qnx-client-worker-confinement.md).
Matching-owner cancellation/reentrant submission, endpoint/pulse and borrowed-
buffer lifetime, timing and shutdown contexts also require focused evidence.
Passing ordinary tests does not resolve those questions or establish safety acceptance.
