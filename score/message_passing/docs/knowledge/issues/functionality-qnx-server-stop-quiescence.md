<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Quiesce QNX Server Registrations Before Listener Destruction

Status: resolved for the reproduced native I/O shutdown gap
Area: functionality
Scope: QnxDispatchServer stopping/destruction and resource-manager callback lifetime across server workers
Owner: unassigned
Evidence checked: 2026-12-11; source, pinned SDK headers, native QNX 8 VM tests on main and multiserver
Contract/context: permitted external-thread stopping/destruction; no new callback sequencing or finite completion guarantee

## Finding

[Communication issue #1618](https://github.com/eclipse-score/communication/issues/1618)
reports a sporadic `pure virtual method called` crash during server destruction
under continuing client traffic/reconnections, affecting v0.6.0. Its proposed
interleaving has native dispatch call `ProcessConnect` after destruction has
advanced beyond the concrete server.

The shutdown lifetime gap is reproduced, but not that exact interleaving.
On upstream main `571246f0`, retaining a native write callback makes
`StopListening` return before either the input callback or its disconnect
callback finishes, even with main's attribute lock still held. A retained
open callback instead blocks stopping until it finishes. The main comparison
ran 68 cases: 67 passed and only the retained-write probe failed.

The rebased multiserver implementation reproduced the same early return with
one worker and with two active writes in a three-worker pool. The native
detach succeeded; native OCB cleanup occurred later, after those I/O uses
retired. Releasing the attribute lock around `ProcessInput` does not remove
the documented connection-callout wait or cause this baseline I/O gap.

The public return boundary matters independently of the reported crash:
`IServer` permits releasing callback captures after stopping or destruction
returns, and says stopping closes the remaining connections. Establishing
detachment alone is not a substitute for proving those lifetime obligations.
The precise pure-virtual crash and its claimed open interleaving remain
unestablished. The observed I/O gap is sufficient to violate the return
boundary without invoking that hypothesis.

No existing issue owns this listener-wide completion question.
[Pending-connection destruction](functionality-qnx-server-unbound-connection-destruction.md)
concerns native lookup before OCB binding, while
[disconnection policy](functionality-qnx-server-disconnection-policy.md)
concerns the public no-op and ignored input result. Neither records #1618.

## Evidence

- [Server contract](../../../i_server.h): callback-capture lifetime, single-worker
  serialization, no general multiworker sequencing, and the prohibition on
  calling `StopListening` from server callbacks.
- [Server implementation](../../../qnx_dispatch/qnx_dispatch_server.cpp):
  destructor, `StopListening`, `ProcessConnect` and connection callbacks/destruction.
- [Engine implementation](../../../qnx_dispatch/qnx_dispatch_engine.cpp):
  `StartServer`, `StopServer`, `AttachConnection` and the `io_*` adapters.
  [Declarations](../../../qnx_dispatch/qnx_dispatch_engine.h) show the embedded
  native handle/OCB bases and binding-dependent server lookup.
- [Runner implementation](../../../qnx_dispatch/dispatch_thread_runner.cpp):
  `RunOnThread` dispatches independently of the attachment mutex; runner stopping
  and joining are separate engine-lifetime operations.
- [PR #1632](https://github.com/eclipse-score/communication/pull/1632), inspected
  at [fbc38b5](https://github.com/eclipse-score/communication/pull/1632/commits/fbc38b5f14df1a8b2500e681c0121318b1a7d83e),
  adds a per-runner handler mutex and waits on the current server runner after
  detach. The [review comment](https://github.com/eclipse-score/communication/pull/1632#issuecomment-6984403077)
  identifies future multiple-server-worker/recursive-call support as a constraint.
- [Native server tests](../../../qnx_dispatch_server_test.cpp):
  `StopWaitsForInFlightConnect` and `StopWaitsForUnlockedInputAcrossWorkers`
  retain callbacks with promises, observe entry to the real native detach,
  and verify stopping/destruction and disconnect completion.
- [Engine tests](../../../qnx_dispatch_engine_test.cpp):
  `ServerStop_DetachFailure` checks the approved logged fail-fast policy.
  Existing attachment-failure and start/stop cases cover reservation rollback
  and ordinary cleanup.
- The [mock fixture](../../../resource_manager_fixture_base.h) now invokes
  native close adapters for its bound OCB during mocked detach. It remains
  a single-worker emulation, not evidence of native reference counting.

## Native Contract Boundary

The [QNX 8.0 detach reference](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/r/resmgr_detach.html)
states that detachment waits until the registered handle is no longer used by
connection functions, including open. It also warns against holding the
attribute lock while detaching and against freeing the handle after an
unsuccessful detach. The
[7.1 reference](https://www.qnx.com/developers/docs/7.1/com.qnx.doc.neutrino.lib_ref/topic/r/resmgr_detach.html)
explicitly lists `_RESMGR_DETACH_CLOSE`; the inspected 8.0 page instead describes
close behavior under `_RESMGR_DETACH_ALL`.

The repository pins SDP 8.0.4; both comparisons use the same x86_64 SDK
package and their guest logs identify QNX OS 8.0. Its `sys/resmgr.h` defines
`_RESMGR_DETACH_ALL` as `0x0000`, `_RESMGR_DETACH_PATHNAME` as `0x0001`, and
`_RESMGR_DETACH_CLOSE` as `0x8000`. The existing close flag is present and
was tested; its omission from the 8.0 reference is not evidence of an invalid
flag or permission to silently substitute another value.

[Native OCB binding](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/r/resmgr_open_bind.html)
owns its link count and invokes the close-OCB callout when its links retire.
On the tested SDK, outstanding I/O defers that close beyond successful
detach. Attribute locking protects mutable attributes and combine-message
atomicity; it is not that binding's lifetime reference.
The close callout may free the OCB, so native dispatch cannot require it
after the callout returns. These native boundaries, not a runner-wide
handler mutex, support the correction.

## Implemented Correction

The per-listener native-closure wait and logged fail-fast policy were approved
for implementation on 2026-12-11. No new public API, callback-execution mutex
or runner join is introduced. The later callout audit below refines the
single-worker attribute policy and synchronizes native event state.

1. `ResourceManagerServer` owns a connection count, short mutex and closure
   condition shared by every worker serving that listener.
2. `AttachConnection` reserves a count before publishing the OCB through
   `iofunc_ocb_attach`, then rolls it back on failure. A successful native
   detach waits for connection callouts, including these binding attempts,
   so no accepted attachment can appear after that successful return.
3. `io_close_ocb` completes native OCB cleanup and `ProcessDisconnect` before
   releasing a count. The concrete hook can destroy the connection and invoke
   application disconnect delivery. No OCB access follows it. Count decrement
   and notification occur under the listener mutex; unlocking is the handler's
   last server access, preventing a final-notification use-after-free.
4. `StopServer` checks detach success before resetting the attachment ID.
   Failure logs the native error and terminates: the existing `void`/`noexcept`
   API cannot safely report a completed stop while the attachment survives.
   After releasing the shared attachment mutex, it waits for the connection
   count to reach zero. Repeated stopping also observes this completion.

Native binding retirement covers I/O entry and tails through the OCB lifetime,
instead of acquiring a new C++ ticket through a potentially retired target.
Connection callouts retain the separate native detach protection. A custom
registration control block/admission protocol is therefore unnecessary for
the demonstrated gap on this SDK.

## Verification and Limits

The corrected public QNX dispatch target passes three fresh runs of all 93
native VM cases (279 case executions), including eight retained-callout
combinations: open/write, one/three workers,
and stop/destruction. In the three-worker write cases, two callbacks remain
blocked while a third worker successfully handles another listener. Each
target disconnect finishes exactly once and only after its input finishes,
before stopping/destruction returns. The retained open can be invalidated by
detach and report `ENOENT` without entering replacement callbacks.

The existing recursive-call, N-1 admission, restart, payload-size and
attachment-error regressions remain passing. No general multiworker callback
sequencing, finite shutdown deadline, transport interruption, arbitrary
application-held pointer safety, or concurrent start/destruction contract is
added. Keep the prohibition on callback-thread stopping; do not replace it
with a success-shaped no-op. Independently review
[reply storage synchronization](functionality-qnx-server-reply-serialization.md).

Next: repeat the linked lifecycle reproducer and capture the actual failing
detach result/native callout for upstream #1618. The exact pure-virtual/open
claim has not been reproduced or disproved in every entry interleaving.
Requalify native binding retirement when changing SDK/library versions.
These runtime results do not supply QNX unit-design analysis or safety
acceptance.

The public native library builds. Both owning host unit/render targets build
and both engine/server HTML/SVG tests pass. Fresh architecture validation
retains the seven inherited integration-sequence findings, and both host QNX
implementation validation logs remain `SKIPPED` for missing required inputs.
The Linux client and Unix Domain runtime suites also pass.

## Native Callout Concurrency Audit

On 2026-12-12, native probes verified that the same OCB's close callout does
not enter during read/write/message I/O groups, including before the
synthesized attribute lock and after its unlock. A read can already have
replied to the client, and that client can close its last descriptor, while
native group retirement still defers OCB closure. The listener count correctly
waits for this deferred cleanup.

Different OCBs can overlap: an idle connection's close/disconnect executes on
the detach caller while another connection's multiworker input runs. Their
native attribute mutations remain locked and their connection storage is
independent. Shared application state still needs synchronization.
The audit also reproduced that overlap with only one worker, violating the
existing per-listener callback serialization contract. Input now retains
the native attribute lock in one-worker mode; only multiworker input relaxes it.

Same-OCB write/message overlap is also reproduced. It exposed a separate,
non-benign event-buffer mutation during `MsgDeliverEvent`. The approved
correction adds a per-connection event mutex through publication and delivery
in registration, close, `Reply` and `Notify`. Registration publishes before
its FIFO query but releases the event mutex across that query, preserving
wakeup progress and the producer's send/event lock order.

The [engine concurrency matrix](../qnx-dispatch-engine.md#native-callout-concurrency)
owns the scope details. This does not qualify arbitrary external connection
pointer use or the independent reply-record access/reuse question, and it
does not introduce an engine-wide callback lock.

The corrected native aggregate passes all 104 cases in each of three fresh
runs. The public native library and owning unit/render targets build, and both
engine/server HTML/SVG tests pass. Host QNX implementation analysis remains
`SKIPPED` for missing inputs.
