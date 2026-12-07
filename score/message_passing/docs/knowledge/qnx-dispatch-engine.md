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
2026-12-04 with native tests; earlier transport findings retain their review limits.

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

The client worker handles timer, select and connection-death pulses. Server
workers handle resource-manager requests; all recognize quit pulses.
`IsOnClientCallbackThread` recognizes only this engine's client worker.
Endpoint registration/removal require that context, and engine-owner cleanup
is queued there from other contexts. Thread-local `GetCurrent` identifies
the calling runner and its engine. This is not general mutual exclusion;
see the [confinement qualification](issues/functionality-qnx-client-worker-confinement.md).

Blocking admission uses the calling worker's engine, not necessarily the
outgoing connection's engine. Client workers are refused; a server pool of
N workers permits at most N-1 tracked `SendWaitReply` calls. A successful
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
The base destructor does not call `Stop`. Concrete `QnxDispatchServer` supplies
`ProcessConnect`; it is not an invented common server abstraction.

The attachment mutex is not held around `dispatch_handler`, and shared engine
ownership does not keep a concrete server alive. The
[listener-stop quiescence record](issues/functionality-qnx-server-stop-quiescence.md)
tracks the reported shutdown crash, native contract boundary and proposed
per-server completion across multiple server workers.

`ResourceManagerConnection` privately embeds the native OCB and stores the
receive ID plus select/ping events. `AttachConnection` binds a supplied OCB
to server attributes; allocation and application policy belong to the concrete
server. `GetServer` follows the native attribute binding, not another stored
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
| `io_write` | Validate the request and received extent, release the server-wide attribute lock around `ProcessInput`, then reacquire it before returning. The borrowed code/payload is callback-local; its boolean result is currently ignored. |
| `io_read` | Verify access/xtype, special-case zero bytes, otherwise return `ProcessReadRequest`'s result. |
| `io_msg` | Check the private manager ID, fetch the select/ping registration, store its events and notify already-pending data. |
| `io_close_ocb` | Attempt a select wakeup, detach under attribute locking, then invoke `ProcessDisconnect`. |

Do not infer connection-closing behavior from `ProcessInput` returning false:
the engine currently discards that result. Event delivery and several teardown
results are unchecked. The design records those paths without inventing error
recovery or delivery guarantees.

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
