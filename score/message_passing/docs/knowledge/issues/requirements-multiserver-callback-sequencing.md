<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Synchronize Multiserver Callback Sequencing Requirements

Status: resolved
Area: requirements
Scope: single-worker server callback contract and its allocation; tooling 3.2.1
Owner: unassigned; requirements review required
Evidence checked: 2026-12-08; reviewed intent, source inspection and rebased validation

## Finding

`ServerCallbacksAreSequential@2` in
[component requirements](../../../dependability/requirements/component_requirements.trlc)
makes callback non-overlap conditional on exactly one server worker, matching
the reviewed [server interface](../../../i_server.h) contract. Multiple workers
permit nested calls between servers and provide no general callback sequencing
or non-overlap guarantee, including within the same session. ASIL B and the
`ServerInterface@2` parent are unchanged.

The requirement note explicitly separates callback execution, transport
delivery ordering and requests awaiting replies. No authored downstream pin
or existing test annotation references this requirement; its existing component
allocation is retained. The synchronized API/developer and unit-design views
are unchanged by this requirement pass.

[Pending-request scope](requirements-server-single-pending-request.md)
is independently resolved for the ordinary queued client protocol.
[Direct blocking-call work](functionality-qnx-direct-send-wait-reply.md)
remains deferred. The ordinary client queue remains unchanged; its correlation
mechanism is not a server/native-peer enforcement argument.

## Evidence

- [Engine configuration and interface](../../../i_shared_resource_engine.h)
  and [native engine](../../../qnx_dispatch/qnx_dispatch_engine.cpp).
- [Server unit design](../../../dependability/software_unit_design/qnx_dispatch_server.rst)
  and [client unit design](../../../dependability/software_unit_design/client_connection.rst).
- [Native blocking-call tests](../../../qnx_dispatch_blocking_call_test.cpp)
  cover single-worker refusal, shared/separate outgoing engines, reserved-worker
  progress and simultaneous requests in both directions. These cases do not
  qualify every same-session or nested callback combination.
- [Safety-analysis debt](safety-multiserver-concurrency-analysis.md) remains a
  separate review. The three callback failure modes are now scoped to violations
  of single-worker non-overlap; permitted multiworker overlap is not such a
  violation. Root-cause and measure traceability remain unfinished.
- With tooling 3.2.1, the three owning TRLC tests and explicit server check pass.
  The combined runtime/requirements/failure-mode run has 14 passing targets;
  the standalone component check retains its separately recorded
  [51 unresolved parent trace targets](tooling-component-parent-trace-targets.md).
- Fresh QNX logs identify OS 8.0 x86_64 and show 59 client cases and 74 dispatch
  cases passing. All three explicit HTML/SVG integrity tests execute and pass.
  These are scoped evidence, not complete implementation or safety acceptance.

## Resolution

Resolution: 2026-12-08; the conditional requirement is persisted in `49c24bf4`
on synchronized main `3f9c7dab`, with this documentation commit recording the
review boundary and independent remaining debt. No callback lock, transport
ordering change or failure-mode rewrite was introduced.

The pending-request scope and callback failure-mode contract alignment were
completed independently on 2026-12-16. Continue the direct-call and broader
safety reviews.
Keep the [existing workflow](../build-and-test.md) enabled and distinguish
artifact alignment from runtime qualification and safety acceptance.
