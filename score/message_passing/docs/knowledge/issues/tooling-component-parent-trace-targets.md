<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Resolve Standalone Component Parent Trace Targets

Status: open
Area: tooling
Scope: standalone component_message_passing Lobster report context; tooling 3.2.1
Owner: unassigned; tooling and requirements review required
Evidence checked: 2026-12-08; reproduced before edits on 3.1.0 and after rebase on 3.2.1

## Finding

The standalone `component_message_passing` test fails with 51
`unknown tracing target req` findings for feature-level parents, including
`MessagePassing.ServerInterface` and
`MessagePassing.SynchronousBidirectionalCommunication`.
The same target failed before the conditional callback-requirement edit;
the upstream rebase did not remove or increase this finding count.

The three owning TRLC tests and explicit server test pass. Parent references
can therefore resolve in TRLC while remaining unresolved in this standalone
Lobster report context. This is not a passing component check or complete
requirement-coverage evidence.

## Evidence

- [Dependability wiring](../../../dependability/BUILD) allocates component
  requirements and safety measures to the component; feature and assumed-system
  requirements are allocated to the outer dependable element.
- [Requirement dependencies](../../../dependability/requirements/BUILD)
  supply parent records to TRLC. Dependency visibility and report allocation
  are different concerns.
- [Safety-measure dependencies](../../../dependability/safety_analysis/BUILD)
  are part of the same observed standalone report failure.

From the communication repository root:

```sh
bazel test //score/message_passing/dependability:component_message_passing --test_output=errors
```

Inspect the target's test log, not only generated HTML or a successful build.

## Next Check

Confirm the intended standalone validation scope and whether the pinned rules
should include referenced parents in the report context. Recheck against the
complete dependable-element context without silently moving feature
requirements into component allocation or disabling the failing check.
Keep this baseline tooling failure separate from
[callback requirement alignment](requirements-multiserver-callback-sequencing.md)
and safety acceptance.
