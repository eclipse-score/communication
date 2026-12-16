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
Scope: `QnxDispatchEngine` and `DispatchThreadRunner`; observed implementation,
not an additional API contract or safety argument.
Evidence: native/runner source inspection on 2026-11-18; client endpoint and
transport paths rechecked on 2026-11-19. Single-worker listener closure was
tested on 2026-12-12. Single-worker external event delivery and re-registration
were also tested on 2026-12-12.

## Source Map

| Concern | Owning source |
| --- | --- |
| Native adapters, OCB conversions, engine resources | [Engine declarations](../../qnx_dispatch/qnx_dispatch_engine.h) |
| Callback tables, attachment, I/O dispatch and client transport | [Engine implementation](../../qnx_dispatch/qnx_dispatch_engine.cpp) |
| Caller-side startup/stopping and worker dispatch | [Runner header](../../qnx_dispatch/dispatch_thread_runner.h), [implementation](../../qnx_dispatch/dispatch_thread_runner.cpp) |
| Concrete adapter overrides and outgoing storage | [Server declarations](../../qnx_dispatch/qnx_dispatch_server.h), [implementation](../../qnx_dispatch/qnx_dispatch_server.cpp) |
| Selected class/activity views | [Engine unit design](../../dependability/software_unit_design/qnx_dispatch_engine.rst) |
| Test history, tooling checks and review limits | [Verification inventory](qnx-dispatch-engine-verification.md) |

## Two Workers, Not One Implicit Callback Context

The engine embeds separate client and server runners. `Start`, its supplied
initialization callable, context allocation, and `Stop` execute on their callers.
Creating `std::thread` starts a separate worker; its initial mutex handshake
precedes `RunOnThread`. Do not draw that loop as another synchronous step in
the interface caller's control flow.

The client worker handles timer, select and connection-death pulses. The server
worker handles resource-manager requests. Both recognize quit pulses.
`IsOnCallbackThread` accepts either worker; it is not a mutual-exclusion
guarantee between them. The timed-queue mutex does not protect endpoint indexes
or client receive storage.
The [worker-confinement review](issues/functionality-qnx-client-worker-confinement.md)
separates that observation from a demonstrated supported-call data race.

Stopping sends a quit pulse and joins before freeing that runner's dispatch
context. Engine destruction stops the server runner, destroys the client timer,
then stops the client runner. No finite completion or self-join permission is
established by that sequence.
Review [progress-defining OS failures](issues/functionality-qnx-dispatch-progress-errors.md)
separately from ordinary teardown results, and
[overdue timer rearming](issues/functionality-qnx-overdue-timer-rearming.md)
separately from whether the OS accepts an arm request.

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
  `dispatch_context_alloc`, retained in the server runner's `context_pointer_`.
  `InitServerThread` configures resource-manager buffering before this
  allocation. The worker's native callbacks use its request context/message
  pointers; the stopping caller frees the allocation after joining.
- **Queued server replies and notifications:** owned by the concrete
  `QnxDispatchServer::ServerConnection`, not the engine's client vector or its
  native dispatch context. Keep that implementation in the server unit.

## Client Endpoints, Pulses, and Transport

The endpoint list and indexed poll slots borrow consumer-owned entries.
Registration asserts engine callback context, grows the client receive vector,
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
delegate to engine attachment operations under the server runner mutex.
Detach failure logs and terminates rather than forgetting a live attachment.
After successful detach, stopping releases that mutex and waits for this
listener's tracked native connections to finish their disconnect hooks.
The base destructor does not call `Stop`. Concrete `QnxDispatchServer` supplies
`ProcessConnect`; it is not an invented common server abstraction.

The attachment mutex is not held around `dispatch_handler`, and shared engine
ownership does not keep a concrete server alive. The
[listener-stop quiescence record](issues/functionality-qnx-server-stop-quiescence.md)
records the reproduced I/O shutdown gap on main, the native connection-callout
guarantee and the implemented listener-scoped closure wait. It does not
establish the reported `ProcessConnect` pure-virtual interleaving.

`ResourceManagerConnection` privately embeds the native OCB and stores the
receive ID plus select/ping events. `AttachConnection` binds a supplied OCB
to server attributes; allocation and application policy belong to the concrete
server. The engine reserves a connection count before native attachment and
rolls it back on failure. Native close releases it only after
`ProcessDisconnect`, including concrete destruction, finishes. Counting OCB
lifetimes covers deferred I/O cleanup without adding a callback-execution mutex.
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
entries. The table follows native request dispatch through the server worker's
`dispatch_handler`:

| Callback | Boundary to preserve |
| --- | --- |
| `io_open` | Native open verification and attribute locking precede concrete `ProcessConnect`; unlock before returning either result. |
| `io_write` | Validate the native request and received payload extent, then pass a borrowed code/payload to `ProcessInput` without releasing native attributes; its boolean result is currently ignored. |
| `io_read` | Verify access/xtype, special-case zero bytes, otherwise return `ProcessReadRequest`'s result. |
| `io_msg` | Check the private manager ID and fetch registration. Publish receive ID/select/ping under `events_mutex_`, release it before the FIFO query, then hold it through any pending-data delivery. |
| `io_close_ocb` | Attempt a select wakeup under `events_mutex_`, release it before native attribute locking, detach the OCB, invoke `ProcessDisconnect`, then release the listener's connection count and notify closure waiters under its mutex. |

Do not infer connection-closing behavior from `ProcessInput` returning false:
the engine currently discards that result. Event delivery and several teardown
results are unchecked. The design records those paths without inventing error
recovery or delivery guarantees.

## Native Lifetime and Listener Closure

On the tested SDP 8.0.4 library, successful external close-mode detachment
waits for connection callouts, including open, but established-connection I/O
can defer OCB cleanup beyond its return. Native references retain the OCB;
the listener count additionally keeps the concrete server and callback captures
alive until native cleanup and disconnect hooks finish.

The count is reserved before OCB publication, rolled back on attachment failure
and released after the disconnect hook. Close notifies while holding the
count mutex, then unlocks as its final server access. Notifying after that
unlock could race with destruction of the waiting server's condition variable.
Stopping waits outside the runner's attachment mutex, including repeated stops
after the attachment ID is reset.

The engine still has one server worker and retains its native attribute-lock
policy. Neither listener counting nor shared engine ownership protects arbitrary
externally retained connection pointers. No stopping deadline, transport
interruption or permission to stop from a server callback is introduced.

## Connection Event Synchronization

With ordinary asynchronous client startup and one registration per OCB, the
handshake finishes before client data traffic. Reply/Notify calls made only by
subsequent input callbacks do not race initial registration on that path.
That ordering does not cover unsolicited `Notify` from another application
thread before the first send: it can overlap initial publication even with
one server worker. Inline early notification during the connect callback is
distinct from such concurrent external signaling.

The server also accepts repeated registrations on the same OCB without a
one-shot guard. A custom or misbehaving client can therefore replace events
during external delivery. The native external-reply regression deliberately
used this re-registration case; it did not reproduce an ordinary one-shot
request/reply race.

There is also a client ordering caveat: `sync_first_connect` outside engine
callback context queues registration, then publishes ready without waiting.
Direct sends can precede completion. A single server worker still serializes
ordinary native handlers, not externally initiated connection API calls.

`ResourceManagerConnection::events_mutex_` protects `rcvid_`,
`select_event_` and `ping_event_` through publication and delivery in
registration, close, `Reply` and `Notify`. This covers ping/select active checks
and the consistent receive-ID/event pair through the entire native call, not
only `sigev_notify != SIGEV_NONE`. Without it, delivery can observe a mutated
event buffer or mix fields from different registrations.
Producers hold `send_mutex_` before
taking the event mutex. Registration publishes under the event mutex, releases
it before querying the FIFO, and reacquires it only for delivery. Publishing
first ensures either the producer sees the new registration or the FIFO query
sees the queued record; releasing before the query prevents lock inversion.

Close releases the event mutex before native attribute locking and disconnect.
This protects library state, not event-content validation, delivery authorization
or object lifetime for arbitrary external pointers.
The independent reply payload/membership problem remains recorded in the
[reply serialization review](issues/functionality-qnx-server-reply-serialization.md).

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
