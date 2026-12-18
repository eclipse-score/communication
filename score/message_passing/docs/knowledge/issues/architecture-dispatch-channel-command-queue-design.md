<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Synchronize Dispatch-Channel and Command-Queue Ownership

Status: resolved
Area: architecture
Scope: engine configuration, channel/runner ownership, command cleanup and unit views; tooling 3.1.0
Owner: unassigned; architecture review required
Evidence checked: 2026-12-07; source/design comparison, parser/render and published-HTML checks
Resolution: 2026-12-07; synchronized channel/worker/queue artifacts in this documentation commit

## Finding

The [engine unit design](../../../dependability/software_unit_design/qnx_dispatch_engine.rst),
its [ownership view](../../../dependability/software_unit_design/qnx_dispatch_engine_class_diagram.puml),
and runner/lifecycle/cleanup activities modeled two runners that each
own a dispatch handle and side connection. The code-first integration instead
separates [DispatchChannel ownership](../../../qnx_dispatch/dispatch_thread_runner.h)
from individual worker contexts.

The [QNX engine](../../../qnx_dispatch/qnx_dispatch_engine.cpp) has an optional
client channel/worker and a configurable server pool sharing one server
channel. Each started runner owns its own native dispatch context.
Server attachment serialization belongs to that shared channel, not a
callback-execution mutex. Destruction requests all server workers to stop
before joining them, then destroys the shared channel after all joins.
Client timer/worker/channel teardown remains separate.

[TimedCommandQueueDriver](../../../timed_command_queue_driver.h) now owns
wakeup and engine-owner cleanup orchestration around the existing raw queue,
including its cleanup future synchronization. Both backends use it.
The [library split](../../../BUILD) retains client helpers in the client
library, the driver in the timed-queue library, and the platform-independent
blocking limiter in common headers. These helpers are not new SEooC units.

At code-first integration, formal engine construction, selected class views,
activities and server-unit context descriptions were not synchronized. Configuration
views must distinguish QNX optional roles from the Unix Domain shared worker
and must not invent guarantees for unsupported disabled-role calls.

## Evidence

- [Engine declarations](../../../qnx_dispatch/qnx_dispatch_engine.h),
  [runner implementation](../../../qnx_dispatch/dispatch_thread_runner.cpp),
  and [engine configuration](../../../i_shared_resource_engine.h).
- [Unix Domain implementation](../../../unix_domain/unix_domain_engine.cpp).
- [Public construction view](../../../dependability/software_architectural_design/public_api.puml)
  and [unit-design inputs](../../../dependability/software_unit_design/BUILD).
- [Runner tests](../../../dispatch_thread_runner_test.cpp) retain the six
  baseline cases, moving checked setup failures to channel creation or
  worker context allocation as appropriate.
- [Verification inventory](../qnx-dispatch-engine-verification.md) records
  the 74-case native aggregate and its limits. Listener stopping is still
  tracked independently by [quiescence review](functionality-qnx-server-stop-quiescence.md).

## Resolution

The ownership view now separates channels, worker contexts, caller-owned
blocking capacity, queue-driver synchronization and stored registered-event
handles. Lifecycle, runner, dispatch, command, cleanup and endpoint views
match those source boundaries. A new blocking-admission activity covers
foreign callers, client-worker refusal, caller-engine N-1 admission and release.
Construction/public API and server prose distinguish QNX optional resources,
Unix Domain's shared worker and single-worker-only callback serialization.

All owning unit/parser/render targets build. Explicit client, engine and
server HTML checks passed, including the engine's 12 views and new anchors.
The seven inherited architectural findings and 12 known client field-type
findings remain visible; host QNX implementation comparison is still skipped.
The [ordinary method ref-qualifier parser gap](tooling-class-method-ref-qualifiers.md)
is separate: source constraints are retained in class notes/prose without
changing C++. Requirements and safety analysis remain separate open debt.

## Retained Check Procedure

Update the owning prose, selected class inventories, public construction
model and lifecycle/dispatch/command/cleanup activities. Represent separate
channel and worker-context lifetime, thread-local identity, the blocking
limiter and the queue driver's cleanup synchronization. Preserve upstream
registered-event bookkeeping, client-state confinement and unsigned timer
arithmetic rather than restoring their old implementations to match diagrams.

Run the existing parser, render and explicit HTML checks; review fresh logs
and the [QNX analysis boundary](tooling-qnx-unit-analysis.md). Resolve this
record in the documentation-fix commit once the artifacts match the code
and check outcomes are recorded. A host wrapper selecting no QNX
implementation is not native class/code validation.
