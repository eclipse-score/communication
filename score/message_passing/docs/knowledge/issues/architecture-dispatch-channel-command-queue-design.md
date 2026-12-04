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

Status: open
Area: architecture
Scope: engine configuration, channel/runner ownership, command cleanup and unit views; tooling 3.1.0
Owner: unassigned; architecture review required
Evidence checked: 2026-12-04; source inspection and native QNX execution

## Finding

The [engine unit design](../../../dependability/software_unit_design/qnx_dispatch_engine.rst),
its [ownership view](../../../dependability/software_unit_design/qnx_dispatch_engine_class_diagram.puml),
and runner/lifecycle/cleanup activities still model two runners that each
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

Formal engine construction, selected class views, activities and relevant
server-unit context descriptions have not yet been synchronized. Configuration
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

## Next Check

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
