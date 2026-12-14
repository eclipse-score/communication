<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# API-Object Sequence Validation: Problem and Proposed Solution

Status: open; solution proposed, not implemented or approved
Area: tooling
Scope: score_tooling 3.1.0; public API-object lifelines and IPC interactions
Owner: unassigned; upstream tooling design review needed
Evidence checked: 2026-11-30 and 2026-12-01; builds, strict validator probes,
participant-renaming experiments and inspection of the pinned tooling source

## Summary

The tooling currently identifies an architectural sequence participant by the
name of a unit, component or SEooC. The message-passing integration pilot
instead needs distinct objects typed by public interfaces. A listening server
and a connection are different objects even when one architectural unit
implements both.

Renaming participants can repair individual naming mismatches, but cannot
represent those objects faithfully or make IPC messages into C++ operation
calls. The proposed solution separates **instance identity**, **API type** and
**optional architectural ownership**, and adds an explicit **signal message
kind** with its own validation rather than exempting transport text.

This proposal changes upstream modeling and validation capabilities, not the
message-passing implementation, decomposition or safety argument.

## Current Problem and Evidence

The [integration pilot](../../../dependability/software_architectural_design/client_server_async_integration.puml)
shows two application actors, a client connection, a listening server and a
server-side connection. Its public operations and callbacks are declared in
the [public API](../../../dependability/software_architectural_design/public_api.puml).
The [static architecture](../../../dependability/software_architectural_design/static_design.puml)
places both server interfaces on each platform's server unit.

With the [pinned tooling](../../../../../MODULE.bazel), the pilot produces:

| Findings | Cause |
| --- | --- |
| Three Naming | `IClientConnection`, `IServer` and `IServerConnection` are API types, not architectural element identifiers |
| Two Interface | The IPC request arrows are interpreted as calls requiring a shared internal interface |
| Two Method | `IPC: connection attempt` and `IPC: request` are looked up as internal API operation names |

The [architecture target](../../../dependability/software_architectural_design/BUILD)
has development maturity, so its successful build does not mean validation
passed. The five implementation sequences pass strict validation without the
pilot. Explicit application actors, dashed operation replies and named callback
contracts already work in 3.1.0; they are not proposed as new features here.
Argument types and callback registration bindings are not currently checked.

### Why Renaming Is Insufficient

Temporary-copy experiments on 2026-12-01 established:

- Changing only `as client_api` leaves all seven findings. An alias is a local
  reference key, not the canonical participant identity.
- Changing the declared `IClientConnection` name to `client_connection` removes
  one Naming finding: seven findings become six.
- Changing both server object names to `qnx_dispatch_server` fails during
  resolution with `duplicate sequence participant id qnx_dispatch_server`,
  despite the different aliases.

The QNX rename is a counterexample, not a proposal to make the platform-neutral
pilot QNX-specific. Giving the two server objects different arbitrary names
does not give them architectural counterparts. Nor does any rename declare
a transport interaction contract.

The [validation research](../integration-sequence-validation-research.md)
retains the historical results and reproduction details.

## Root Cause

The current resolved `SequenceParticipant` has one `uid` derived from the
written name, but no separate API-type identity. The participant table rejects
duplicate UIDs. Validators then interpret the UID as an architectural element.
Consequently, an API type name is rejected, while using its implementing unit's
name for several objects collides.

The resolved message model already distinguishes synchronous calls,
asynchronous calls, replies, creation and deletion. It has no separate signal
kind. A solid open-head arrow becomes an asynchronous operation call; the
`IPC:` prefix remains ordinary label text. A dashed IPC response is classified
as a reply and skipped, not validated as a transport response.

There is a related validation gap: without architectural interface context,
the public-boundary validator searches the whole public API by name. Merely
suppressing the Naming findings would therefore not establish that an operation
belongs to the addressed object's type.

## Proposed Solution

All notation and model additions below are proposals. They are **not supported
authoring instructions for 3.1.0**. Final syntax and compatibility must be agreed
with the tooling maintainers before changing the live pilot.

### 1. Separate Instance Identity from Type and Ownership

Introduce an explicit API-object participant role. Keep these concepts separate:

| Concept | Example | Resolution rule |
| --- | --- | --- |
| Instance identity | `client`, `server`, `connection` | Unique within the scenario; not looked up as an architectural unit |
| Local alias | `client_api` | Reference key for messages, activation and lifecycle statements |
| Public API type | `score::message_passing::IClientConnection` | Resolves to a declared public API class or interface |
| Optional architectural binding | The QNX server unit | Checked independently; several instances may bind to the same unit |

A candidate notation uses conventional UML typed lifeline labels:

```plantuml
@startuml
actor ExternalClient
actor ExternalServer
participant "client : score::message_passing::IClientConnection" as client_api <<api_object>>
participant "server : score::message_passing::IServer" as server_api <<api_object>>
participant "connection : score::message_passing::IServerConnection" as connection_api <<api_object>>

ExternalClient -> client_api : Start(state_callback, notify_callback)
ExternalServer -> connection_api : Reply(reply)
@enduml
```

The parser must recognize the explicit role and typed label; deriving a UID
from the entire quoted label is not sufficient. Store the instance identifier,
API-type identifier and optional architectural binding separately in the AST,
resolved model and serialized exports. Preserve local alias resolution.

Multiple objects of one API type, and multiple objects belonging to one unit,
must remain distinct lifelines. Duplicate instance declarations still fail.
Independent scenarios must not merge instances merely because both call one
`client`; shared cast files must retain explicit, unambiguous resolution.

No architectural binding is required for a platform-independent public API
view. Do not select a backend arbitrarily when several units implement the
type. Existing unit/component lifelines keep their current identity rules.

### 2. Dispatch Validation by Participant Role

- **Architectural lifeline:** retain unit/component naming, interface
  connectivity, consumer/provider and internal API checks.
- **Actor to API object:** check the operation against the receiving object's
  declared public type, not against all public methods. `Reply()` on
  `IServerConnection` is valid; `Reply()` on `IServer` is not.
- **API object to actor:** retain required public callback-contract validation.
  Keep named contracts such as `StateCallback(...)` distinct even though their
  UML operation is named `Invoke`. Report registration/instance binding as
  unchecked unless it is actually resolved.
- **API object to architectural lifeline:** require an explicit architectural
  binding and a valid operation/interface context, or report the interaction
  as unsupported. Do not silently skip mixed-abstraction calls.

Unknown or ambiguous API types must produce a diagnostic, not fall back to a
global method-name search. An API-object marker must not turn a library object
into an environment participant.

API objects do not satisfy implementation-unit coverage. Their interactions
do not satisfy internal interface-connection or method coverage. Keep the
implementation sequences in the validation set, rather than replacing them
with the public integration pilot.

### 3. Model Transport as Signals, Not Operation Calls

Extend the message model with an asynchronous signal kind, separate from an
asynchronous operation call. An illustrative explicit marker is:

```plantuml
client_api ->> server_api : <<signal>> ConnectRequest()
server_api ->> client_api : <<signal>> ConnectAccepted()
client_api ->> connection_api : <<signal>> Request(message)
connection_api ->> client_api : <<signal>> Reply(reply)
```

The marker must be parsed into message metadata, not ignored as prose.
Ordinary unmarked `->>` messages remain operation calls. Reject contradictory
signal/reply/create/delete annotations instead of guessing the author's intent.

Both IPC directions are signals here. The pilot's dashed IPC responses would
need explicit migration; they must not obtain validation merely because dashed
arrows currently bypass operation checks. Dashed returns from actual API and
callback invocations remain replies.

Route signals to transport-contract validation, not C++ operation lookup.
The proposed logical contract for this pilot is:

| Signal | Sender API type | Receiver API type |
| --- | --- | --- |
| `ConnectRequest` | `IClientConnection` | `IServer` |
| `ConnectAccepted` | `IServer` | `IClientConnection` |
| `Request` | `IClientConnection` | `IServerConnection` |
| `Reply` | `IServerConnection` | `IClientConnection` |

These are diagram-level interaction roles, not new C++ methods or a claim about
wire encoding. The contract must explicitly declare signal identities,
allowed endpoint types and direction. Payload schema checking can be added
when typed payload contracts are supplied.

A separate protocol-contract input, using UML signal declarations and typed
relationships, is preferable to adding invented operations to `private_api`.
Its exact PlantUML grammar and Bazel input shape remain upstream design
decisions. An undeclared signal or wrong endpoint direction must fail when
contract validation is enabled.

For staged adoption, a signal without a supported contract may be reported as
**unvalidated transport**. That is not successful semantic validation: strict
acceptance must reject it when verified transport is required. Simply excluding
`IPC:` labels from method lookup is not the proposed solution.

### 4. Report Validation Scope Explicitly

Distinguish checked API operations, checked callback contracts, checked signals,
and unresolved or unvalidated interactions. Report argument checking and
callback binding separately from method-name checking.

Signals and replies must not contribute internal operation coverage. Invalid
or unvalidated interactions must not be used to claim coverage. Preserve source
locations and distinct instance identities in findings and diagram links.

## Implementation Outline for Upstream Tooling

The pinned source identifies these change areas:

| Area | Existing upstream source |
| --- | --- |
| Participant identity and alias resolution | `plantuml/parser/puml_resolver/src/sequence_diagram/src/participant_table.rs` and `participant_uid.rs` |
| Message classification | `plantuml/parser/puml_resolver/src/sequence_diagram/src/statement_resolver.rs` |
| Resolved participants and message kinds | `tools/metamodel/sequence/sequence_logic.rs` |
| Serialized model and readers/writers | `tools/serialization/flatbuffers/sequence/sequence_diagram.fbs` and its serializers/readers |
| Architecture checks and coverage | `validation/core/src/validators/component_sequence_validator.rs` and `sequence_internal_api_validator.rs` |
| Public type-scoped checks | `validation/core/src/validators/sequence_public_api_boundary_validator.rs` |
| Profile/input wiring | `validation/core/src/profiles/architectural_design.rs` and the `architectural_design` Bazel rule |

Update the parser AST, clickable-diagram identity mapping, validator
specifications and focused tests alongside these model changes. Preserve
existing serialized field/enum meanings; older consumers must reject unsupported
new features rather than silently ignore them.

Suggested implementation increments:

1. Add typed API-object identity and type-scoped operation validation, with
   regressions proving existing architectural checks are unchanged.
2. Add explicit signals and honest unvalidated-transport reporting.
3. Add protocol contracts and signal validation, then migrate and validate all
   four IPC arrows in the pilot.

Do not announce full pilot support after step 1 or 2 alone.

## Acceptance Cases

| Case | Expected result |
| --- | --- |
| Two client objects of type `IClientConnection` | Accepted as distinct instances |
| Listener and connection bound to one server unit | No duplicate participant UID; their API types remain different |
| Duplicate instance name with different aliases | Rejected |
| Change only a local alias | No change in resolved instance/type identity |
| Missing or ambiguous public API type | Rejected without global method-name fallback |
| Actor calls `Reply()` on the connection | Accepted against `IServerConnection` |
| Actor calls `Reply()` on the listener | Rejected despite `Reply` existing elsewhere in the public API |
| Named required callback versus actor calling that callback as a provided operation | Correct direction accepted; reversed direction rejected |
| Bare `Invoke` could name several callbacks | Ambiguity reported; not counted as exercising every callback |
| Declared signal with allowed endpoints | Checked as transport, not as an internal method call |
| Unknown signal or reversed protocol endpoints | Rejected by the protocol check |
| Signal annotation on a dashed return | Rejected as contradictory |
| Ordinary asynchronous operation | Still checked against its operation/interface context |
| Missing internal interface or reversed unit roles | Existing implementation validation still fails |
| API-object/signal-only sequence | Does not claim implementation-unit or internal method coverage |
| Full pilot with typed objects and declared IPC signals | The original seven mismatches are resolved without removing implementation checks or hiding unchecked capabilities |

Per-instance callable registration, argument/result types, request/reply
correlation, scheduling, lifetime and runtime delivery guarantees are follow-up
work, not acceptance claims for the first implementation. In particular,
`state_callback`, `notify_callback` and `reply_callback` belong to their
registered client, while the server's connect/disconnect/message callbacks and
per-connection handler alternative need separate registration-context tracking.

## Reproduction and Next Decision

From the communication repository root:

```sh
bazel build //score/message_passing/dependability/software_architectural_design:message_passing_architectural_design
cat bazel-bin/score/message_passing/dependability/software_architectural_design/message_passing_architectural_design/validation.log
```

The expected current result is seven findings, despite a successful development
build. See the [readiness checks](../integration-sequence-validation-research.md#tooling-310-readiness)
and [rename experiments](../integration-sequence-validation-research.md#participant-renaming-experiments)
for the validation scopes and temporary-copy results.

Request upstream agreement on typed instance identity, callback-validation
scope and explicit signal/protocol semantics before implementing the extension.
Until then, retain the pilot's known findings; do not introduce dummy units,
reclassify library objects as external, merge listener/connection lifelines or
weaken the public/private API contracts to obtain a green log.
