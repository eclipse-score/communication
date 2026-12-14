<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->
<!-- AI Disclosure: This file was largely AI-generated. The AI-generated
  portions are made available under CC0-1.0 and not subject to the
  project's license. The human contributor has reviewed and verified
  that the content is correct.
  SPDX-License-Identifier: Apache-2.0 AND CC0-1.0
  Assisted-by: Anthropic Claude Opus 5.5 (claude-opus-5-5) -->

# Omitted Server Callbacks Are Optional

Status: proposed
Date: 2026-12-14
Scope: `IServer::StartListening` disconnect and message callbacks, QNX dispatch and Unix domain servers

## Context

`IServer::StartListening` defaults the disconnect, one-way message and request
callbacks to empty values. For connections whose UserData is not a handler
pointer, both servers invoked them without an emptiness check. Invoking an
empty `score::cpp::callback` breaks its non-empty precondition. Release builds
do not check that precondition, and the server process faults when such a
client disconnects, sends or requests. The question was open in
[optional callback behavior](../issues/functionality-qnx-server-optional-callbacks.md).

## Decision

Keep the defaults and honour them as optional:

- an empty `DisconnectCallback` is not called;
- a message whose `MessageCallback` is empty is refused like a message whose
  callback returns an error, with `ENOSYS`.

Rejected alternatives:

- making the callbacks required, which contradicts the defaults and changes the API;
- validating them in `StartListening`, where the UserData mode is not yet known;
- treating an empty message callback as success, which would hide a missing
  handler from the backend's failed-callback handling.

## Consequences

Callers that pass callbacks see no change. A refused message follows each
backend's existing failed-callback path:

- Unix domain closes the connection, so a pending request fails on the client.
- QNX acknowledges the write and discards the result. A request then gets no
  reply until the connection stops; see the
  [disconnection policy](../issues/functionality-qnx-server-disconnection-policy.md).
  A `SendWaitReply` to such a server therefore blocks until the connection
  stops, where the server used to fault, and a `SendWithCallback` holds its
  reply slot as long.

Null handler pointers are not covered.

## Evidence

Proposed in the pull request that adds the `DefaultCallbacks` tests in
`unix_domain_server_test.cpp` and `qnx_dispatch_mocked_server_test.cpp`.
Only the Unix domain tests pin the `ENOSYS` refusal: the QNX engine discards
the result, so the QNX tests cannot tell a refusal from an accepted message.
Accepted only on maintainer approval.
