<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# QNX Dispatch Engine: Contexts and Ownership

Read when changing native dispatch, receive storage, resource-manager adapters,
or engine/server callback boundaries.
Scope: `QnxDispatchEngine`, `DispatchChannel` and `DispatchThreadRunner`; observed implementation,
not an additional API contract or safety argument.
Evidence: channel/runner, blocking-policy and queue ownership rechecked on
2026-12-04 with native tests; listener closure tested on 2026-12-11.
Native callout overlap and event publication were tested on 2026-12-12.
Earlier transport findings retain their review limits.

## Source Map

| Concern | Owning source |
| --- | --- |
| Native adapters, OCB conversions, engine resources | [Engine declarations](../../qnx_dispatch/qnx_dispatch_engine.h) |
| Callback tables, attachment, I/O dispatch and client transport | [Engine implementation](../../qnx_dispatch/qnx_dispatch_engine.cpp) |
| Caller-side startup/stopping and worker dispatch | [Runner header](../../qnx_dispatch/dispatch_thread_runner.h), [implementation](../../qnx_dispatch/dispatch_thread_runner.cpp) |
| Concrete adapter overrides and outgoing storage | [Server declarations](../../qnx_dispatch/qnx_dispatch_server.h), [implementation](../../qnx_dispatch/qnx_dispatch_server.cpp) |
| Selected class/activity views | [Engine unit design](../../dependability/software_unit_design/qnx_dispatch_engine.rst) |
| Test history, tooling checks and review limits | [Verification inventory](qnx-dispatch-engine-verification.md) |

## Client Worker and Shared Server-Worker Pool

`EngineConfig` selects an optional client worker and a configurable server pool.
Defaults retain one client worker and one server worker. `DispatchChannel`
owns a dispatch handle and side connection; the server runners share one
channel, while each started runner owns a separate native dispatch context.
Channel creation, initialization, context allocation and startup execute on
their callers. Creating `std::thread` starts a separate worker whose mutex
handshake precedes `RunOnThread`.

`IsClientEnabled` reports whether the client channel was initialized.
`QnxDispatchClientFactory` requires it to be true and logs a fatal error before
terminating on a server-only engine. Client-only engines remain supported;
this factory check is not a general admission layer for direct engine methods.

The client worker handles timer, select and connection-death pulses. Server
workers handle resource-manager requests; all recognize quit pulses.
`IsOnClientCallbackThread` recognizes only this engine's client worker.
Endpoint registration/removal require that context, and engine-owner cleanup
is queued there from other contexts. Thread-local `GetCurrent` identifies
the calling runner and its engine. This is not general mutual exclusion;
see the [confinement qualification](issues/functionality-qnx-client-worker-confinement.md).

Blocking admission uses the calling worker's engine, not necessarily the
outgoing connection's engine. Client workers and native connect callbacks are
refused with `EDEADLK`. `io_open` retains its attribute lock and saves/restores
a thread-local connect-callback flag around `ProcessConnect`; refusal applies
across outgoing engines without consuming a permit. Safely unlocking this path
is [deferred](issues/functionality-qnx-connect-callback-blocking.md).
A server pool of N workers permits at most N-1 other tracked `SendWaitReply` calls. A successful
permit is released on the same caller after helper completion. This does
not count every other blocking operation or qualify arbitrary dependency cycles.

Destruction requests every server runner to stop before awaiting any join,
then destroys the shared server channel. It subsequently destroys the client
timer, joins the client runner and destroys its channel. No finite completion
or self-join permission is established by that sequence.
Review [progress-defining OS failures](issues/functionality-qnx-dispatch-progress-errors.md)
separately from ordinary teardown results, and
[overdue timer rearming](issues/functionality-qnx-overdue-timer-rearming.md)
separately from whether the OS accepts an arm request.

`TimedCommandQueueDriver` wraps the unchanged raw queue with wakeup,
owner-resource removal and cleanup-future synchronization for both backends.
An engine null-owner cleanup is still a no-op, unlike raw-queue null-key cleanup.
The synchronized formal views and their check evidence are recorded in
[channel/queue design debt](issues/architecture-dispatch-channel-command-queue-design.md)
and [client blocking design debt](issues/architecture-client-blocking-call-design.md).

## Distinguish Three Kinds of Buffer Storage

`EngineConfig::max_message_size` is the maximum configured user-provided
client-to-server payload (default 2048 bytes), not a native message extent.
Configure it before engine construction to cover all sharing servers'
`ServiceProtocolConfig::max_send_size`. QNX adds `sizeof(io_write_t)` and the
protocol code byte, preserves a 2088-byte minimum, and rejects configurations
whose full extent exceeds `INT32_MAX` by logging and terminating before setup.
It sizes receive storage rather than introducing a per-service admission check;
Unix Domain ignores this field. Existing memory-resource/logger constructors
retain their default behavior.

- **Client protocol receive storage:** engine-owned `posix_receive_buffer_`.
  Endpoint registration grows it by the endpoint receive bound plus one code
  byte. `ReceiveProtocolMessage` reads into it and returns a borrowed payload
  span; it is not server-side message storage.
- **Native server receive workspace:** part of the allocation returned by
  `dispatch_context_alloc`, retained in each server runner's `context_pointer_`.
  `InitServerChannel` configures resource-manager buffering before these
  allocations. Each worker's native callbacks use its request context/message
  pointers; the stopping caller frees the allocation after joining.
- **Queued server replies and notifications:** owned by the concrete
  `QnxDispatchServer::ServerConnection`, not the engine's client vector or its
  native dispatch context. Keep that implementation in the server unit.

## Client Endpoints, Pulses, and Transport

The endpoint list and indexed poll slots borrow consumer-owned entries.
Registration asserts client-worker context, grows the client receive vector,
and reuses a null slot with an incremented 16-bit nonce or appends a zero-nonce
slot. It registers data/ping events and sends their private registration message.
Failures are logged without rolling back list/slot state or returning an error.
The new-index overflow guard also leaves the prior list insertion in place.
The [registration failure-policy record](issues/functionality-qnx-endpoint-registration-failures.md)
tracks the effect on common-client readiness without prescribing a new policy.

Select events pack a 32-bit index, 16-bit signal and 16-bit nonce. The client
worker rejects an invalid index, mismatched nonce or null slot, then dispatches
ping versus input. Every non-ping signal takes the input branch; only data and
ping are constructed locally. Removal clears the slot before unregistering
both native events, retains its nonce, and invokes a non-empty disconnect
callback even if no slot was found. It does not directly close the descriptor.
Public unregistration's intrusive-list erase is not a missing-entry no-op.

A connection-death pulse uses an integer connection ID instead. A successful
`ConnectServerInfo` returning that same ID makes the pulse obsolete. Lookup
failure or a different ID leads to matching-descriptor input delivery, not a
direct disconnect. Keep later consumer-side receive/error handling distinct.

The transport wrappers run in their callers: open formats a resource path,
close ignores its OS result, send prefixes a byte code through `writev`, and
receive extracts that code from the shared client vector. Successful writes
are not byte-count checked; a non-positive successful read maps to `EPIPE`.
The returned payload span is borrowed: later reads overwrite contents and
vector growth can invalidate it. No readiness/size policy, handoff, timeout,
or transport interruption is added by these wrappers.

## Resource-Manager Adapter Boundaries

`ResourceManagerServer` privately embeds native extended attributes, retains
shared engine ownership and tracks its attachment ID. Its `Start`/`Stop`
delegate to engine attachment operations under the shared server channel mutex.
Detach failure logs and terminates rather than forgetting a live attachment.
After successful detach, stopping releases that mutex and waits for this
listener's tracked native connections to finish their disconnect hooks.
The base destructor does not call `Stop`. Concrete `QnxDispatchServer` supplies
`ProcessConnect`; it is not an invented common server abstraction.

The attachment mutex is not held around `dispatch_handler`, and shared engine
ownership does not keep a concrete server alive. The
[listener-stop quiescence record](issues/functionality-qnx-server-stop-quiescence.md)
records the reproduced I/O shutdown gap on main, the native connection-callout
guarantee and the implemented multiworker closure wait. It does not establish
the reported `ProcessConnect` pure-virtual interleaving.

`ResourceManagerConnection` privately embeds the native OCB and stores the
receive ID plus select/ping events. `AttachConnection` binds a supplied OCB
to server attributes; allocation and application policy belong to the concrete
server. The engine reserves a connection count before native attachment and
rolls it back on failure. Native close releases it only after
`ProcessDisconnect`, including concrete destruction, finishes. Counting OCB
lifetimes covers native I/O tails without adding a callback-execution mutex.
`GetServer` follows the native attribute binding, not another stored
shared engine pointer.

The engine is the adapters' friend and dispatches their virtual hooks:
`ProcessConnect`, `ProcessInput`, `ProcessReadRequest`, `HasSomethingToRead`,
and `ProcessDisconnect`. Their visibility and ownership are internal C++
details, not new public SEooC interfaces.

For the concrete admission and connection-storage implementation, use the
[server guide](qnx-dispatch-server.md); the engine owns only the native adapter
and dispatch boundary described here.

## Native Callback Routing

`SetupResourceManagerCallbacks` initializes native defaults and replaces five
entries. The table follows native request dispatch through a server worker's
`dispatch_handler`:

| Callback | Boundary to preserve |
| --- | --- |
| `io_open` | Native open verification and attribute locking precede concrete `ProcessConnect`; unlock before returning either result. |
| `io_write` | Validate the request and received extent. With multiple workers, release the server-wide attribute lock around `ProcessInput`, then reacquire it. With one worker, retain it to serialize same-listener detach-triggered disconnects. The borrowed code/payload is callback-local; its boolean result is currently ignored. |
| `io_read` | Verify access/xtype, special-case zero bytes, otherwise return `ProcessReadRequest`'s result. |
| `io_msg` | Check the private manager ID and fetch registration. Publish receive ID/select/ping under `events_mutex_`, release it before the FIFO query, then hold it through any pending-data delivery. |
| `io_close_ocb` | Attempt a select wakeup under `events_mutex_`, release it before native attribute locking, detach the OCB, invoke `ProcessDisconnect`, then release the listener's connection count and notify closure waiters under its mutex. |

Do not infer connection-closing behavior from `ProcessInput` returning false:
the engine currently discards that result. Event delivery and several teardown
results are unchecked. The design records those paths without inventing error
recovery or delivery guarantees.

## Native Callout Concurrency

The distinction is per **OCB**, not per server worker. On the tested SDP 8.0.4
library, native binding references span the whole I/O group, including the
synthesized attribute lock/unlock callouts. The
[native probes](../../qnx_dispatch_server_test.cpp) pause before attribute
locking and after unlocking, without replacing native binding accounting.

| Overlap | Observed boundary and synchronization |
| --- | --- |
| Same OCB: read/write/message versus close | Close does not enter while the I/O group is live, including entry/tail gaps and a completed read whose client closes its last descriptor. Native OCB lifetime, not the attribute mutex, provides this exclusion. |
| Different OCBs of one listener | Their callout frames may overlap. Shared native attribute mutations remain locked; connection event and FIFO storage are separate. Close does not touch the other connection's storage. |
| Different OCBs: input/disconnect application callbacks | With multiple workers, an idle connection can disconnect on the detach caller while another input is active. This is permitted; shared application captures must be thread-safe. With one worker, input retains the attribute lock so same-listener disconnect waits before invoking its application hook. |
| Different listeners sharing an engine | Detach-related callbacks can overlap other listeners' work. The single-worker callback guarantee is per listener, not an engine-wide execution lock. |
| Same OCB: write versus read/message | Releasing attributes for multiworker input allows other I/O groups to enter. Write/message overlap is reproduced. Native lifetime still excludes close, but does not serialize those groups' state access. |

The last row permits non-benign event publication: re-registration can mutate
an event buffer while `Notify` is passing it to `MsgDeliverEvent`.
`ResourceManagerConnection::events_mutex_` now protects `rcvid_`,
`select_event_` and `ping_event_` through publication and delivery in
`io_msg`, close, `Reply` and `Notify`.

Producers hold `send_mutex_` before taking the event mutex. Registration
publishes under the event mutex, releases it, then queries the FIFO, and
reacquires it only for delivery. Publishing first ensures either the producer
sees the new registration or the FIFO query sees its queued record.
Not holding the event mutex across `HasSomethingToRead` prevents inversion
with producers waiting for it while holding the send mutex.

### Which Event-Publication Races Are Covered

With ordinary asynchronous client startup and one registration per OCB, the
handshake finishes before client data traffic. Reply/Notify calls made only by
subsequent input callbacks do not race initial registration on that path.
That ordering does not cover unsolicited `Notify` from another application
thread before the first send: it can overlap initial publication even with
one server worker. Inline early notification during the connect callback is
distinct from such concurrent external signaling.

The server also accepts repeated registrations on the same OCB without a
one-shot guard. A custom or misbehaving client can therefore replace events
during delivery. The native event-buffer regression deliberately used this
re-registration case, rather than an ordinary one-shot request/reply race.

There is also a client ordering caveat: `sync_first_connect` outside client
callback context queues registration, then publishes ready without waiting.
Direct sends can precede completion. With multiple workers, releasing attributes
around input permits registration to overlap callback signaling when client
ordering does not prevent it. One worker still serializes ordinary native
handlers, not external connection API calls.

The mutex covers ping/select active checks and the consistent receive-ID/event
pair through the entire native call, not only `sigev_notify != SIGEV_NONE`.
Without it, delivery can observe a mutated event buffer or mix fields from
different registrations. It does not validate event contents or authorize delivery.

These are native callout/lifetime and library-state boundaries, not arbitrary
external connection-pointer safety. Native references do not track application
method calls outside native dispatch. Such uses need caller-managed lifetime
coordination with disconnect/destruction; locking a retired object's mutex
cannot make it alive. The
[reply-record correction](issues/functionality-qnx-server-reply-serialization.md)
protects payload access and record reuse while the connection is alive, not
arbitrary external-pointer lifetime. Multithreaded use of injected resources and shared callback
captures must be supported by their respective implementations.
Requalify native lifetime observations when changing SDK/library versions.

## Verification and Scope

From the repository root, the public `qnx_dispatch_test` target runs via the
VM with `bazel test --config=qnx //score/message_passing:qnx_dispatch_test`.
The suite includes OSAL-mocked adapter/dispatch cases and backend integration
cases; inspect the guest log/XML to establish what executed.
See the [build and test guide](build-and-test.md) for separate parser, rendering
and HTML checks, and the [unit-design inventory](../../dependability/software_unit_design/qnx_dispatch_engine.rst)
for implemented behavior. The [verification inventory](qnx-dispatch-engine-verification.md)
keeps dated results, test scope and remaining review work.

Runtime execution does not supply the missing QNX C++ design comparison.
Keep the [QNX analysis dependency](issues/tooling-qnx-unit-analysis.md) separate;
do not remove wrapper guards or change runtime declarations to clear it.
