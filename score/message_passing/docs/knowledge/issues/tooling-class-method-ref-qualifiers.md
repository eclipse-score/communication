<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Parse Ordinary Class Method Ref-Qualifiers

Status: needs-revalidation
Area: tooling
Scope: PlantUML class method declarations; 3.1.0 reproducer, adopted pin 3.2.1
Owner: unassigned
Evidence checked: 2026-12-07; unit-parser failure and pinned grammar inspection
Dependency update: 2026-12-08; upstream rebase adopts 3.2.1, exact ref-qualifier
reproducer not rerun

## Finding

The 3.1.0 class parser rejected an ordinary declaration such as:

```plantuml
class DispatchChannel {
    + GetDispatchPointer() const& noexcept : dispatch_t*
}
```

The synchronized QNX engine unit build failed at `const&`, expecting ordinary
const/noexcept/override/final qualifiers or a return type. The pinned
`plantuml/parser/puml_parser/src/grammar/class.pest` allows `ref(&)` and
`ref(&&)` only as mock-method modifiers, not ordinary method ref-qualifiers.
That mock spelling is not an appropriate substitute for a real declaration.

## Evidence

- [C++ declarations](../../../qnx_dispatch/dispatch_thread_runner.h) retain
  const lvalue-qualified handle/coid getters and lvalue-only mutex access.
- The [selected class view](../../../dependability/software_unit_design/qnx_dispatch_engine_class_diagram.puml)
  uses parser-supported method notation and states those source constraints
  explicitly in its channel note. The [unit prose](../../../dependability/software_unit_design/qnx_dispatch_engine.rst)
  preserves the same constraints.
- `bazel build //score/message_passing:qnx_dispatch_engine`, run from the
  repository root before that notation adjustment, reproduced the parser
  error. Real PlantUML rendering accepted the ref-qualified declaration;
  parser and renderer support remain separate.

## Next Check

First rerun the exact ordinary-method reproducer on 3.2.1. The current engine
build passes with the supported selected-view notation; that does not prove
the original ref-qualified declaration is now supported.

If the gap remains, in a separately reviewed tooling change add ordinary `&`, `&&` and their
const/noexcept combinations to parsing, extraction and comparison tests
without dropping their C++ meaning. Recheck against the adopted tooling pin,
restore exact ref-qualified declaration notation where supported, and resolve
this record in the corresponding fix/adoption commit. Do not remove source
qualifiers or patch an external tooling cache to clear the current check.
