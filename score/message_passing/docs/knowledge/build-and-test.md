<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Build and Test

Read when choosing a build, runtime test, or SEooC validation command.
Scope: message-passing targets; run commands from the communication repository root.
Evidence: BUILD/macro inspection on 2026-11-05; recipes are not new passing results.

## Implementation Versus SEooC Targets

[The component BUILD](../../BUILD) distinguishes runtime libraries such as
`:message_passing`, the ownership-specific libraries below, and backend
libraries from `unit()` wrappers. The wrappers feed the SEooC structure in
[dependability/BUILD](../../dependability/BUILD).

| Library | Role |
| --- | --- |
| `:message_passing_client_connection` | Common client implementation; selected by the client unit and client tests. |
| `ClientSendQueue` / `ClientConnectionLifetime` | Helper classes in that same library and unit; each has a dedicated actor-based compilation-unit test target. |
| `:message_passing_timed_command_queue` | Shared engine queue and `TimedCommandQueueDriver`; selected by engine libraries, engine unit implementation inputs, and queue tests. |
| `:common_headers` | Shared interfaces, queue-entry type, protocol enums and the platform-independent `BlockingCallLimiter` header. |

The include-only [client lifetime translation unit](../../client_connection_lifetime.cpp)
is a source of the client library. Its single header include checks
[header self-containment](../../client_connection_lifetime.h) during Linux and
QNX compilation, without relying on preceding includes from another source.

Both backend client factories depend on the connection library. Their engines
depend on the queue library, not the connection implementation. The QNX engine
also declares its own `NonAllocatingFuture` dependency. Existing SEooC names,
nesting, and temporary QNX analysis guards are unchanged.

The queue-driver library declares its `NonAllocatingFuture` dependency for
cleanup synchronization; neither engine depends on the client implementation.
Code-first dependability drift is tracked by
[client blocking design](issues/architecture-client-blocking-call-design.md),
[engine ownership](issues/architecture-dispatch-channel-command-queue-design.md),
[callback requirements](issues/requirements-multiserver-callback-sequencing.md)
and [safety analysis](issues/safety-multiserver-concurrency-analysis.md).
Keep the existing checks enabled and report mismatches or unavailable inputs.

Runtime libraries, runtime tests, and `unit()` analysis are separate evidence.
Consult [QNX unit-analysis readiness](issues/tooling-qnx-unit-analysis.md) before
claiming coverage from a wrapper build or Linux documentation build.

## Runtime Checks

Use the narrowest relevant target first:

```sh
bazel test //score/message_passing:blocking_call_limiter_test
bazel test //score/message_passing:client_connection_lifetime_test
bazel test //score/message_passing:client_send_queue_test
bazel test //score/message_passing:client_connection_test
bazel test //score/message_passing:timed_command_queue_test
bazel test //score/message_passing:unix_domain_test
bazel test //score/message_passing:qnx_resource_path_test
```

For the Linux aggregate:

```sh
bazel test //score/message_passing:unit_tests
```

The aggregate includes the blocking limiter, common client, both helper suites, timed queue, Unix Domain, resource-path, logging,
and non-allocating-future tests. It currently excludes `:qnx_dispatch_test`.
Passing it is not evidence that native QNX dispatch tests ran.

The helper suites are implementation-level GoogleTests, not new SEooC `unit()`
targets. They use Given/When/Then comments and no `lobster-tracing` properties.
They do not contribute requirement-coverage claims. The client suite retains
facade/engine integration and its existing requirement annotations.

For helper-test compilation with the QNX toolchain, without executing tests:

```sh
bazel build --config=qnx //score/message_passing:client_connection_lifetime_test //score/message_passing:client_send_queue_test
```

With the configured QNX SDK, toolchain, and QNX test-runner/QEMU prerequisites:

```sh
bazel test --config=qnx //score/message_passing:client_connection_test
bazel test --config=qnx //score/message_passing:qnx_dispatch_test
```

The public forwarding targets build a guest image and start the QNX VM
automatically; no separate manual VM launch is needed. On 2026-11-17 the
VM-backed dispatch suite passed all 54 cases, and the timed-queue/resource-path
suites passed 6/4 cases. The guest log and XML establish the executed cases;
the dispatch suite mixes OSAL-mocked and backend integration tests. This is
runtime evidence, not QNX `unit()` C++ analysis or complete scheduling
qualification.

For a QNX compilation-only check of the public library, without invoking the
unsupported QNX unit-analysis wrappers:

```sh
bazel build --config=qnx //score/message_passing:message_passing
```

This compiles the native backend and both shared implementation libraries; it
does not execute QNX runtime tests or establish QNX unit-design analysis.

[cc_unit_test](../../../../quality/unit_testing/unit_testing.bzl) generates
`_linux` and `_qnx` targets plus a public forwarding target. Prefer that public
target: it selects the platform runner and forwards required QNX files. Calling
an underlying variant directly can bypass the forwarding target's platform
constraint. SDK setup and host prerequisites belong in the
[contribution guide](../../../../CONTRIBUTING.md) and repository toolchain setup.

`StateCallback` in [IClientConnection](../../i_client_connection.h) uses fixed-capacity
`score::cpp::callback` storage. An oversized test capture failed to compile with
`Configured capacity too small` during the 2026-11-06 lifecycle-test work.
`StoppedStateCallbackKeepsOwnedCaptureAliveDuringDestruction` in the
[client tests](../../client_connection_test.cpp) retains an owned `shared_ptr`
and one reference to a stack helper instead of capturing all helper inputs
directly. Keep that helper alive through callback execution; do not enlarge
production callback storage merely to fit a test. Retain an observable owned
capture in lifetime regressions: reference-only captures do not establish
callback-owned lifetime.

## Requirements and Architecture

For the documentation-check pilot, the existing unit check, fast rendering,
and published HTML integrity are distinct targets:

```sh
bazel build //score/message_passing:client_connection
bazel build //score/message_passing/dependability/software_unit_design:client_connection_render
bazel test //score/message_passing/dependability/software_unit_design:client_connection_html_test
```

The render target uses declared pinned tools, fonts, and include inputs rather
than a personal cache path. The HTML test consumes the existing Sphinx output
and [client page contract](../../dependability/software_unit_design/client_connection_html_expectations.json).
It is manually tagged and must be requested explicitly; recursive wildcard
tests do not run it. Rendering and HTML contracts do not clear the unit's known
class-comparison findings or establish behavioral/safety acceptance. See
[documentation checks](../../../../tools/documentation/README.md) for generic
target usage and checker limits.
The [client verification inventory](client-connection-verification.md) keeps
the pilot's case scopes, historical normal/debug runs and remaining reviews.

The QNX engine design has the same separate checks:

```sh
bazel build //score/message_passing:qnx_dispatch_engine
bazel build //score/message_passing/dependability/software_unit_design:qnx_dispatch_engine_render
bazel test //score/message_passing/dependability/software_unit_design:qnx_dispatch_engine_html_test
```

The host wrapper consumes parser outputs for the selected ownership/adapter
class views and activities, but selects no QNX implementation. Its successful
build cannot establish class/implementation agreement. The manual HTML test checks the
[engine page contract](../../dependability/software_unit_design/qnx_dispatch_engine_html_expectations.json);
it does not execute runtime tests or clear the pending QNX analysis dependency.
The [engine verification inventory](qnx-dispatch-engine-verification.md) owns
the dated native runs, test scopes and observed skipped implementation check.

The QNX server uses the same separation:

```sh
bazel build //score/message_passing:qnx_dispatch_server
bazel build //score/message_passing/dependability/software_unit_design:qnx_dispatch_server_render
bazel test //score/message_passing/dependability/software_unit_design:qnx_dispatch_server_html_test
```

Its manual HTML contract covers the two ownership views and seven activities.
The [server verification inventory](qnx-dispatch-server-verification.md) records
the existing aggregate VM test scope and source-level review limits. Its host
wrapper still selects no QNX implementation and does not execute the native suite.

```sh
bazel test //score/message_passing/dependability/assumed_system/... //score/message_passing/dependability/requirements/...
bazel build //score/message_passing/dependability/software_architectural_design:message_passing_architectural_design
bazel build //score/message_passing/dependability/software_architectural_design:message_passing_architectural_design_render
```

The requirement command runs generated TRLC verification tests. The optional
manual AI-quality check is separate and non-deterministic. Building only a
requirement source target does not establish semantic completeness or refresh
every downstream report.

After the architecture build, inspect its newly produced log:

```sh
cat bazel-bin/score/message_passing/dependability/software_architectural_design/message_passing_architectural_design/validation.log
```

Development maturity permits findings without a failing build. Use the actual
findings and their scope, not just the exit code. For changed diagrams, also
run the separate architecture render target: it checks the public API and all
six sequence diagrams with real PlantUML, whose accepted syntax differs from
`puml_cli`. The [sequence-validation research](integration-sequence-validation-research.md#tooling-310-readiness)
records the current seven-finding pilot baseline and strict implementation-only
checks; these are not C++ runtime or argument-type validation.

## Explicit SEooC Checks and Reports

These targets are manually tagged and must be requested explicitly when their
validation is intended:

```sh
bazel test //score/message_passing/dependability:client //score/message_passing/dependability:engine //score/message_passing/dependability:server
bazel test //score/message_passing/dependability:component_message_passing
bazel test //score/message_passing/dependability:dependable_element_message_passing
bazel test //score/message_passing/dependability/safety_analysis:message_passing_dependability_analysis
```

Recursive wildcard tests skip manual-tagged tests; do not call their success a
complete SEooC check. The current safety/traceability baseline is unfinished.
Record an observed failure separately from the behavior being changed; do not
silently weaken validation to accommodate it.

On the 2026-12-08 synchronized-main baseline with tooling 3.2.1, the standalone
component test still fails with
[51 unresolved feature-parent trace targets](issues/tooling-component-parent-trace-targets.md).
The three TRLC tests, explicit server check and fresh failure-mode parser test
pass. The same standalone failure was present before the requirement edit on
tooling 3.1.0; neither rendering nor the other passing checks clear it.

To regenerate published SEooC documentation and traceability reports:

```sh
bazel build //docs/sphinx:sphinx_doc
```

The knowledge pages are developer documentation, not registered Sphinx/Bazel
inputs. A knowledge-only edit does not by itself require the full docs build.
Generated outputs can be stale until their owning action runs. When searching
`bazel-bin`, account for symlink traversal or inspect a direct artifact path.

## Test Traceability

Use the [testing skill](../../../../.github/skills/score-testing/SKILL.md) for
`lobster-tracing`, Given/When/Then properties, and test-to-element attachment.
A traced test must reference a requirement visible in the owning component's
requirement allocation; a matching ID in a test alone does not establish that
wiring. Do not claim a coverage lock exists, or run its `.update` target, unless
the owning component declares `test_case_coverage_lock`.

## Knowledge-Only Validation

Check Markdown links, provenance, source paths, and changed-file whitespace.
In a fresh assistant session, check discovery and task-scoped reads as described
in [the maintenance guide](README.md#agent-discovery). Runtime tests cannot
establish that an instruction file was discovered or that linked files load
selectively.