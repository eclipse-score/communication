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

Status: native listener-closure correction implemented; exact #1618 scenario remains unestablished
Area: functionality
Scope: QnxDispatchServer stopping/destruction and native connection lifetime
Owner: unassigned
Evidence checked: 2026-12-12; source, upstream report/proposal, native documentation and single-worker QNX VM tests

## Finding

[Communication issue #1618](https://github.com/eclipse-score/communication/issues/1618)
reports a sporadic `pure virtual method called` crash during server destruction
under continuing client traffic/reconnections, affecting v0.6.0. Its proposed
interleaving has native dispatch call `ProcessConnect` after destruction has
advanced beyond the concrete server.

The baseline destructor and `StopListening` both delegated to `StopServer`,
which ignored the close-mode detach result and reset the attachment ID.
Native tests reproduced successful detachment returning while an established
connection's input callback was still running, including on main with its
original single server worker and native attribute locks retained.
The demonstrated I/O gap therefore does not depend on attribute-lock relaxation.

Native references retain the OCB during I/O, but shared engine ownership does
not retain the concrete server or its callback captures. Stopping one listener
does not join the shared engine's worker. The implemented correction waits for
listener-scoped native closure and completed disconnect hooks, as described below.

The public return boundary matters independently of the reported crash:
`IServer` permits releasing callback captures after stopping or destruction
returns, and says stopping closes the remaining connections. Establishing
detachment alone is not a substitute for proving those lifetime obligations.
The exact native interleaving still needs discrimination against the documented
detach guarantees below; absence of a C++ handler mutex alone is not proof.

No existing issue owns this listener-wide completion question.
[Pending-connection destruction](functionality-qnx-server-unbound-connection-destruction.md)
concerns native lookup before OCB binding, while
[disconnection policy](functionality-qnx-server-disconnection-policy.md)
concerns the public no-op and ignored input result. Neither records #1618.

## Evidence

- [Server contract](../../../i_server.h): callback-capture lifetime, per-session
  serialization and the prohibition on calling `StopListening` from server callbacks.
- [Server implementation](../../../qnx_dispatch/qnx_dispatch_server.cpp):
  destructor, `StopListening`, `ProcessConnect` and connection callbacks/destruction.
- [Engine implementation](../../../qnx_dispatch/qnx_dispatch_engine.cpp):
  `StartServer`, `StopServer` and the `io_*` adapters.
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
- [Engine tests](../../../qnx_dispatch_engine_test.cpp) cover detach-error
  termination and failed-attachment reservation rollback.
  [Native server tests](../../../qnx_dispatch_server_test.cpp) retain open/input
  callbacks across stopping and destruction, observe real native detach, and
  require disconnect completion before stop returns.
  The [mock fixture](../../../resource_manager_fixture_base.h) closes its bound
  OCB on successful detach, but is not native lifetime evidence.

## Native Contract Boundary

The [QNX 8.0 detach reference](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/r/resmgr_detach.html)
states that detachment waits until the registered handle is no longer used by
connection functions, including open. It also warns against holding the
attribute lock while detaching and against freeing the handle after an
unsuccessful detach. The
[7.1 reference](https://www.qnx.com/developers/docs/7.1/com.qnx.doc.neutrino.lib_ref/topic/r/resmgr_detach.html)
explicitly lists `_RESMGR_DETACH_CLOSE`; the inspected 8.0 page instead describes
close behavior under `_RESMGR_DETACH_ALL`.

The repository pins SDP **8.0.4**. Its `sys/resmgr.h` defines
`_RESMGR_DETACH_ALL = 0`, `_RESMGR_DETACH_PATHNAME = 1`, and
`_RESMGR_DETACH_CLOSE = 0x8000`. The existing close flag is valid on the tested
SDK; its omission from the 8.0 reference is not a reason to substitute another flag.

Successful external close-mode detachment closes native admission and waits
for connection callouts, including open. Established-OCB I/O can still defer
native cleanup beyond that return. Native binding references retain the OCB
through active I/O; the listener wait additionally protects the concrete server
and captures through disconnect completion. These observations require
requalification if the SDK/library changes.

Do not claim that successful detach never waits for callouts or that the
reported pure-virtual/open interleaving has been reproduced. Native reference
protection and attribute/event/FIFO synchronization are distinct mechanisms.

## Implemented Correction

The correction stays at the resource-manager registration/server boundary:

1. `ResourceManagerServer` owns a connection count, mutex and closure condition.
2. `AttachConnection` reserves a count before native OCB publication and rolls
   it back on attachment failure.
3. `StopServer` checks the attachment ID and detaches under the existing
   attachment mutex. Failure logs the native error and terminates through the
   existing `void`/`noexcept` API; the ID is reset only after success.
4. After releasing the attachment mutex, stopping waits for the listener count
   to reach zero. The wait also applies after a previous stop reset the ID.
5. Native close performs OCB cleanup and `ProcessDisconnect`, including concrete
   destruction and the disconnect hook, before decrementing the count.
   It never accesses the OCB after that hook.
6. Close decrements and notifies while holding the listener mutex. Releasing it
   is the handler's final server access. Notifying after unlocking could race
   with destruction of the server's condition variable.

The engine retains one server runner and its original native attribute-lock
policy. No worker join, global handler mutex, heap registration-control block,
general software admission protocol or public API change is introduced.
Listener-scoped accounting is independent of the engine's worker count, so it
does not need a per-runner redesign when multiple server workers are added.

The common client's [scoped-operation lifetime helper](../../../client_connection_lifetime.h)
is not reused: it tracks descriptor operations and schedules client retirement,
whereas this correction tracks native connections and blocks listener stopping.

## Verification and Remaining Scope

A fresh single-worker native aggregate passed **72 cases** on 2026-12-12,
including six new shutdown/error/rollback cases. The public native library
built. Retained-input tests observe native detach returning before input
release, require exactly one completed disconnect before stopping/destruction
returns, and permit another listener's attachment lifecycle during the wait.
See the [engine verification inventory](../qnx-dispatch-engine-verification.md)
and [server inventory](../qnx-dispatch-server-verification.md).

The independent event-publication correction adds one native external-reply
case. The final **73-case** aggregate passed in each of three fresh runs,
as recorded in those inventories.

The exact #1618 pure-virtual/open interleaving remains unestablished. This is
not a universal resolution of that report, complete native scheduling
qualification, QNX C++ unit analysis or safety acceptance.
Native references do not track arbitrary externally retained connection-method
calls, and counting cannot repair acquisition of an already-retired object.
[Reply payload/membership synchronization](functionality-qnx-server-reply-serialization.md)
remains independent.

No finite stopping deadline, transport interruption or overlapping lifecycle
contract is added. Stopping from server callbacks remains prohibited; it must
not be converted into a success-shaped no-op.
