<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Integration Sequence Validation Research

Status: tooling 3.1.0 revalidated; API-object and IPC gaps remain
Scope: integration/API sequence modeling and upstream tooling capabilities
Evidence: 2026-11-30 and 2026-12-01 command reproduction; older experiments are dated below

The 3.1.0 readiness section records the current pinned-tooling checks; the
historical sections retain their original scope, not evidence about tooling main.
Use [the tooling guide](tooling.md) to resolve the actual dependency before
reproduction. This research is developer knowledge, not a design contract.

## Purpose And Scope

This document records compatibility experiments, reproduction and behavioral
grounding. The current [problem statement and solution proposal](issues/tooling-api-object-sequence-validation.md)
owns the proposed upstream changes and acceptance cases, replacing the
preliminary capability proposals previously collected here. Neither document
changes the tooling or claims that development maturity is validation acceptance.

The concrete example is
[the integration pilot](../../dependability/software_architectural_design/client_server_async_integration.puml): setup and one
asynchronous request/reply through the OS-independent public API. Existing
QNX/Linux sequences remain implementation views; the pilot does not replace them.
Disconnect teardown, notifications, connection rejection/retry, synchronous
request/reply, and the per-connection-handler alternative are outside this pilot.

## Pilot Modeling Conventions

- Applications have distinct identities and explicit `actor` declarations in
  every sequence. They are not library units and must not be added to the
  certified unit hierarchy.
- Library lifelines are API object instances: `client : IClientConnection`,
  `server : IServer`, and `connection : IServerConnection`. A connection handle
  is not interchangeable with the listening server object.
- Public API contracts include both library-provided operations and
  application-provided callbacks. In [the static view](../../dependability/software_architectural_design/static_design.puml), the
  latter are required interfaces. In [the public API view](../../dependability/software_architectural_design/public_api.puml),
  `<<callback>>` and UML `Invoke` operations abstract existing
  `score::cpp::callback` type aliases and their C++ `operator()`, not new
  C++ virtual interfaces or implementation method names.
- Callback calls are solid arrows to the application that supplied the callable.
  Their labels name the public callable contract; registration arguments retain
  the real C++ variable names. Dashed arrows return from a C++ call. `IPC:` labels
  identify asynchronous transport messages, not calls to an invented C++
  interface. This label is a provisional documentation convention, not an
  existing checker capability.
- The drawing shows one permitted interleaving. Vertical placement does not
  establish an additional cross-thread guarantee. In particular, a completion
  callback is not promised to occur after `SendWithCallback()` returns.

## Historical Tooling Evidence

Observed on 2026-10-23 with the repository's resolved `@score_tooling` dependency:

- Before the pilot, validation reported **9 findings**: external-participant
  naming and interface-connection findings in the existing sequences.
- Adding the callback declarations and signatures to the public API alone did
  not add findings. The parser accepts the `operator()` notation.
- With the pilot registered in `architectural_design.dynamic`, validation reported
  **37 findings**, including **28 additional findings**: 3 Naming, 5 Interface,
  and 20 Method. There are no additional public/internal API declaration errors.
- The build exits successfully because the target is in development maturity;
  that is not evidence that the new public interactions have been checked.

The additional findings were explained by the pilot's model, rather than by
missing implementation units:

| Observed pilot behavior | Pilot evidence | Needed distinction |
| --- | --- | --- |
| Every non-reserved participant must name an internal unit | `client_api`, `server_api`, `server_connection_api` are rejected | Public API object instance versus internal unit |
| Only the literal alias `ExternalEndpoint` is special | Distinct application actors are rejected | Explicitly declared external actors |
| Cross-lifeline messages require a shared internal interface | Application calls and `IPC:` messages are rejected | Public boundary call versus transport message versus internal call |
| Sequence method validation receives only the internal API index | `StartListening`, `Start`, `SendWithCallback`, `Reply`, and callbacks are rejected | Public contract and callback invocation resolution |
| Dashed responses are also processed as method names | `void`, `expected_blank<Error>{}`, and returned `UserData` are rejected | C++ return value versus function call |

The relevant upstream entry points are
`validation/core/src/profiles/architectural_design.rs`,
`validation/core/src/validators/component_sequence_validator.rs`, and
`validation/core/src/validators/sequence_internal_api_validator.rs` in
`@score_tooling`. In this historical model, the architectural-design profile
passed public API information to the component/public-API validator, but not to
sequence method validation.

Reproduce from the repository root:

```sh
bazel build //score/message_passing/dependability/software_architectural_design:message_passing_architectural_design
cat bazel-bin/score/message_passing/dependability/software_architectural_design/message_passing_architectural_design/validation.log
```

## Tooling Update Compatibility

Rechecked on 2026-11-05 against the pinned `score_tooling` 3.0.2 and the exact
merge commit `c502e34c413f73725694099314ed311a32969f99` of
[tooling PR #548](https://github.com/eclipse-score/tooling/pull/548). The merged
revision was tested with a temporary command-line module override and local
action execution; this was not a full CI or QNX analysis run.

| Tooling | Before compatibility changes | After compatibility changes |
| --- | --- | --- |
| Pinned 3.0.2 | 37 findings | 37 findings |
| PR #548 merge commit | 11 findings | 7 findings |

The pilot now labels callback invocations with the declared public contract:

| Registered callable | Callback arrow label |
| --- | --- |
| `state_callback` | `StateCallback(...)` |
| `reply_callback` | `ReplyCallback(...)` |
| `connect_callback` | `ConnectCallback(...)` |
| `sent_with_reply_callback` | `MessageCallback(...)` |

These labels remove four findings with the new validator. They do not establish
registration bindings or argument-type correctness. Application actors remain
distinct, with explicit `actor` declarations in every diagram. Under PR #548,
an actor is checked against the public API; a `<<external>>` participant denotes
a platform or another SEooC whose calls are not checked.

The remaining seven findings are all in the pilot: three Naming findings for
API-object lifelines, and two Interface plus two Method findings for IPC calls.
PR #548 accepts unit, component and SEooC lifelines, but not arbitrary public
API-object lifelines. It treats solid `->>` arrows as operation calls; `IPC:`
does not exempt transport requests. Dashed replies are skipped, not verified
transport interactions. No dummy units or invented IPC methods were added.

Unwrapping the existing parenthesized API calls in the five implementation
sequences was tested but deferred on 3.0.2: it increased the findings from 37 to
54. Those labels were retained until the 3.1.0 recheck below. They are now
unwrapped, slash-separated operation alternatives are separate calls, and
narrative annotations are notes rather than part of the operation name.

## Tooling 3.1.0 Readiness

Reproduced on 2026-11-30 with the repository's pinned `score_tooling` 3.1.0,
introduced by [communication commit febc573](https://github.com/eclipse-score/communication/commit/febc57344612b3724c3934283abbe6146289a202).
No module override or external tooling edits were used.

| Check | Observed result |
| --- | --- |
| Unchanged message-passing architecture on 3.1.0 | Seven findings: three Naming, two Interface and two Method, all in the integration pilot |
| UML public API plus unwrapped implementation calls | Exactly the same validation log; no new findings |
| Five implementation sequences, strict validation without the pilot | Zero findings; exit 0 without `--warn-on-errors` |
| All six callback contract names with UML `Invoke` declarations | Accepted in the correct required-interface scope |
| Misspelled operation, wrong provided interface, reversed callback direction, wrong callback unit, misspelled callback | Each rejected with one Method finding and strict exit 1 |
| Dashed reply carrying a non-operation label | Accepted as a reply, not checked as an operation |
| Wrong argument type and unregistered callback argument to `SendWithCallback` | Accepted: validation remains name-based, not signature/binding validation |
| Generated public API | 31 `ApiMethod` records retained; `in`/`inout` and constructor overloads preserved |
| Real PlantUML rendering | Public API and all six sequences render as SVG |
| Unchanged mw::com UML reference target | Architecture build succeeds |

The public API uses `Message` for borrowed byte storage and `Result<T>` for
fallible results; notes retain ownership and C++ mappings. Callback operations
are modeled as `Invoke`. Their six generated IDs therefore change from the
`_operator_call` suffix to `_Invoke`; no handwritten TRLC references currently
need migration. Other generated operation IDs are unchanged. Generated display
signatures retain return-type-first formatting even for UML source parameters.

The remaining seven findings have the same causes as in the PR #548 experiment:
public API-object lifelines do not resolve to architectural units, and solid
`IPC:` messages are treated as operation calls. Do not add dummy units, invent
IPC operations, mark library objects external, or turn requests into dashed
replies to silence them. The full target remains in development maturity and
must not be described as passing semantic validation.

Reproduce the full check and independent rendering from repository root:

```sh
bazel build //score/message_passing/dependability/software_architectural_design:message_passing_architectural_design //score/message_passing/dependability/software_architectural_design:message_passing_architectural_design_render
bazel build //score/mw/com/dependability/architectural_design:software_architectural_design
```

Inspect the fresh architecture `validation.log`, not only the build exit code.
The strict implementation-only check uses the same `validation_cli` command
as the architecture action, without `--warn-on-errors`, and a temporary copy
of `validation_inputs.json` with only the pilot removed from `sequence_diagrams`.
Obtain the active command with:

```sh
bazel aquery 'mnemonic("ArchitecturalDesignValidate", //score/message_passing/dependability/software_architectural_design:message_passing_architectural_design)'
```

The negative probes add a parsed sequence export to those five inputs; they do
not change the registered scenario set. These checks establish UML authoring,
extraction, rendering and scoped method-name validation, not API-object/IPC
support, argument correctness, QNX extraction, runtime behavior or safety
acceptance.

## Participant Renaming Experiments

Reproduced on 2026-12-01 with the pinned tooling 3.1.0 parser and strict
architectural-design validator. Only temporary copies of the pilot were changed;
the registered diagram and architecture were not modified.

| Temporary change | Observed result |
| --- | --- |
| None | Seven findings: three Naming, two Interface and two Method |
| Rename only the `client_api` alias and its references | Same seven findings |
| Rename declared `IClientConnection` to `client_connection` | Six findings: two Naming, two Interface and two Method |
| Also rename both server object declarations to `qnx_dispatch_server`, keeping distinct aliases | Resolver failure: `duplicate sequence participant id qnx_dispatch_server` |

The single-client rename is a valid identity alignment at unit level. The
two-server rename is not: the listener and connection are distinct objects
implemented by one backend unit, not two copies of that architectural element's
identifier. These experiments do not establish that an arbitrary pair of
different architectural names would preserve the pilot's meaning.

See the [solution proposal](issues/tooling-api-object-sequence-validation.md)
for separate instance/type/ownership identities, typed operation checks,
explicit signal semantics and acceptance cases. Renaming does not supply a
missing transport contract or validate IPC labels as C++ methods.

## Behavioral Grounding

The pilot was checked against [the client contract](../../i_client_connection.h),
[client configuration](../../i_client_factory.h),
[the server contract](../../i_server.h),
[callback types](../../server_types.h), and
[the connection contract](../../i_server_connection.h), with code-path checks in
[ClientConnection](../../client_connection.cpp) and
[QNX dispatch server](../../qnx_dispatch/qnx_dispatch_server.cpp):

- `Start`/`DoRestart` invoke the starting-state callback synchronously. Other
  state-callback ordering and thread guarantees come from the public contract.
- `SendWithCallback` rejects an oversized message before queuing it. In the
  chosen `truly_async` configuration, accepted requests use the background send
  queue; local acceptance is not delivery confirmation.
- `ProcessInputEvent`, `ProcessSendQueueUnderLock`, and `SwitchToStopState`
  deliver reply data or an asynchronous error through the supplied callback.
- `ProcessConnect` obtains `UserData` from the connect callback.
  `ServerConnection::ProcessInput` dispatches a request either to the registered
  callback or the handler stored in `UserData`.
- Returning success from the request callback is separate from calling
  `IServerConnection::Reply`; the callback receives the handle used for that call.

No requirements, safety-analysis records, implementation code, or shared
tooling are changed by this pilot.