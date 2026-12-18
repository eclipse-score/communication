<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Establish QNX Client-State Worker Confinement

Status: resolved
Area: functionality
Scope: client endpoint/poll/receive state shared by a two-worker engine
Owner: unassigned
Evidence checked: 2026-12-14; QNX x86_64 unit tests (engine with both runners),
failing before and passing after the change; Linux aggregate

## Original Finding

`IsOnCallbackThread` recognizes both the client and server runners. Public
endpoint registration/removal assert that predicate, and `CleanUpOwner` runs
cleanup inline when either worker satisfies it.

Client pulse handlers access `poll_endpoints_`, while registration/removal and
cleanup mutate endpoint/list/slot state. Registration can also grow the client
receive buffer used by `ReceiveProtocolMessage`. These engine methods do not
acquire a common lock covering that state and client-handler execution; the
timed command queue's mutex protects its own queue, not those structures.

A supported call sequence did race: a server handler that stops a client
connection (for example when a peer disconnects) ran the cleanup inline on the
server worker. It cleared the poll slot while the client worker was in the
connection-death pulse handler for the same endpoint, between its null check
and the `input()` call, and the client worker crashed on the null endpoint.
`ClientStopOnServerThreadDuringCoidDeathPulseKeepsEndpointForClientThread`
reproduces it: on main (`571246f0`) it failed in 20 of 20 runs on QNX x86_64.

## Resolution

The engine provides `IsOnClientThread`, true only on the client worker (on an
engine with one worker it equals `IsOnCallbackThread`). Endpoint registration,
removal and inline cleanup require it, and `ClientConnection` uses it to choose
inline or queued work. A stop from a server handler therefore queues the
existing disconnection command to the client worker and does not wait.
`SendWaitReply` still refuses on any engine worker, and `CleanUpOwner` asserts
that it is not called on the server worker, which must never wait for the
client worker.

## Evidence

- [Engine declarations](../../../qnx_dispatch/qnx_dispatch_engine.h):
  `IsOnCallbackThread`, the two runners and the client-side state members.
- [Engine implementation](../../../qnx_dispatch/qnx_dispatch_engine.cpp):
  `RegisterPosixEndpoint`, `UnregisterPosixEndpoint`, `UnselectEndpoint`,
  `CleanUpOwner`, `SelectPulseCallback` and `ReceiveProtocolMessage`.
- [Common-client implementation](../../../client_connection.cpp) and
  [public contract](../../../i_client_connection.h) define callers whose
  allowed callback/context combinations must be considered.
- [Engine tests](../../../qnx_dispatch_engine_test.cpp) schedule ordinary
  endpoint registration/removal through the engine command queue.
  `ClientStopOnServerThreadDuringCoidDeathPulseKeepsEndpointForClientThread`
  holds the client worker in the death pulse handler, stops the connection from
  a server handler, then releases it. It crashed before the fix.
  `ClientStartOnServerThreadRegistersEndpointOnClientThread` starts a
  connection with a synchronous first connect from a server handler and checks
  that the endpoint is registered on the client worker. Before the fix it was
  registered on the server worker. The QNX client factory does not offer a
  synchronous connect in callbacks; the test proves the routing only.
- `CleanUpOwnerOnServerThreadIsRefused` checks the `CleanUpOwner` assertion.
- `DestructorAssertsInDebugBuilds` (death test) and
  `DestructorLogsAnErrorWithoutDebugAssertions` check the destructor of a
  client that has not stopped, on a server worker. Each build runs one of them:
  the death test needs the debug assertion level. Run it from the
  communication repository root:

```sh
bazel test --config=qnx //score/message_passing:qnx_dispatch_test \
    --copt=-DSCORE_LANGUAGE_FUTURECPP_ASSERT_LEVEL_DEBUG \
    --nocache_test_results --test_output=all
```

## Remaining Qualification

A connection that has not stopped yet waits in its destructor until the client
worker has completed the queued stop, without a time limit. On the server
worker that wait can deadlock processes: the client worker may be in a send to
a peer whose server worker waits for this one. The LoLa client cache therefore
never destroys a connection before `kStopped`. The destructor checks this only
with a debug assertion; release builds log an error before they wait, so such
a hang can be diagnosed. Other users of `IClientConnection` must destroy a
connection on an engine worker only once it has stopped, as its contract
(`kStopped`: "can be safely destructed") states. More generally, no code on an
engine worker may wait for a connection to reach `kStopped`. For example,
[`SdClient::~SdClient`](../../../../someip/sd_client/sd_client.cpp)
waits for it. In the call sites inspected on 2026-12-14 (its owner
[`ServiceDiscoveryClient`](../../../../mw/com/impl/bindings/someip/service_discovery_client.h)
and the binding runtime that holds it), it is reached only from application
threads; nothing enforces this. A connection that the cache stops on the server
worker when its peer disconnects reaches `kStopped` later; the cache removes it
at its next removal of any peer, so it keeps only stops still in progress or
finished since the last removal.

A cache lookup that creates a client on the server worker still polls for it,
bounded by the cache's 500 ms connect timeout (about 540 ms measured on QNX
x86_64). Bounded QNX termination of a client worker that is blocked in IPC is
not qualified by this change.
