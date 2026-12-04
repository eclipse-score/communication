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

Status: open
Area: requirements
Scope: server callback contracts and their dependability allocation; tooling 3.1.0
Owner: unassigned; requirements review required
Evidence checked: 2026-12-04; source inspection and native QNX execution

## Finding

The code-first integration preserves main's dependability workflow, but does
not yet update its formal concurrency requirements.
`ServerCallbacksAreSequential@1` in
[component requirements](../../../dependability/requirements/component_requirements.trlc)
requires serialization across a server instance. The current
[server interface](../../../i_server.h) guarantees serialization only for a
single-worker server. Multiple workers permit nested calls between servers
and provide no general callback sequencing or non-overlap guarantee, including
within the same session.

This is intentional integration debt, not evidence that the unchanged
requirement is satisfied. The API comments and
[developer narrative](../../client-server.md) describe the current contract;
formal requirements and the affected server-unit descriptions remain pending.

Review `ServerProcessesSinglePendingRequest@1` separately. The ordinary
[client send queue](../../../client_send_queue.cpp) retains one pending reply
and queues later requests. That client correlation mechanism is not a
general server-side callback serialization or native-peer enforcement argument.
Message delivery ordering must remain distinct from callback execution order.

## Evidence

- [Engine configuration and interface](../../../i_shared_resource_engine.h)
  and [native engine](../../../qnx_dispatch/qnx_dispatch_engine.cpp).
- [Server unit design](../../../dependability/software_unit_design/qnx_dispatch_server.rst)
  and [client unit design](../../../dependability/software_unit_design/client_connection.rst).
- [Native blocking-call tests](../../../qnx_dispatch_blocking_call_test.cpp)
  cover single-worker refusal, shared/separate outgoing engines, reserved-worker
  progress and simultaneous requests in both directions. These cases do not
  qualify every same-session or nested callback combination.
- [Safety-analysis debt](safety-multiserver-concurrency-analysis.md) is a
  separate review; changing a requirement does not complete that argument.

## Next Check

Review the conditional single-worker guarantee and the responsibility for
request/reply correlation. Update the affected requirement descriptions and
semantic versions, review downstream pins and allocation, and synchronize
the relevant unit prose, activities and test traces without introducing
callback locks that prevent nested calls.

Run the owning TRLC and explicit server/component checks from the repository
root using the [existing workflow](../build-and-test.md). Inspect their findings
and generated traceability, not only exit status. Resolve this record in the
documentation-fix commit after the reviewed artifacts match the contract;
independent tooling and runtime qualification issues remain separate.
