<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# QNX Unit Analysis Remains Blocked

Status: blocked
Area: tooling
Scope: Bazel `unit()` QNX build/analysis; tooling pin 3.1.0
Owner: upstream tooling support; component follow-up unassigned
Evidence checked: 2026-12-01; wrapper builds, strict native parser probes and
resolved rule/toolchain inspection. Runtime evidence below retains its dates.
Original platform/tooling clarification: 2026-11-04.

## Finding

`ClientConnection` supports QNX, as do the native QNX dispatch runtime libraries.
The current 3.1.0 analysis integration still does not establish native QNX
class/implementation agreement. Its registered libclang toolchain supplies
Linux target/sysroot flags even for QNX-configured implementation targets.
Strict extraction of the QNX engine and server fails to find `sys/neutrino.h`.
This is a validation dependency, not missing runtime functionality or a claim
that every possible upstream QNX integration is unsupported.

[The BUILD](../../../BUILD) guards `client_connection` and
`qnx_dispatch_{engine,client_factory,server,server_factory}` wrappers with Linux
compatibility. QNX wrappers retain QNX implementation selections, but select no
implementation on Linux. A successful Linux documentation build therefore does
not establish QNX AST/design validation.

## Tooling 3.1.0 Recheck

On 2026-12-01, both existing host wrappers built successfully but their fresh
`validation.log` files reported:

```text
SKIPPED

No validators ran for profile unit: required inputs were not present.
```

Both engine class views and its nine activities, and both server class views
and its seven activities, parsed and rendered successfully. These are diagram
checks, not QNX implementation comparisons. The
[client comparison](tooling-client-connection-unit-design-types.md) has its own
strict baseline and remaining type findings.

[The registered libclang toolchain](../../../../../bazel/toolchains/clang_with_libclang/BUILD)
selects `@llvm_toolchain//:cc-clang-x86_64-linux`. In the resolved 3.1.0
`cpp/libclang/libclang_toolchain.bzl`, its `cc_toolchain` attribute uses the
execution configuration. `cpp/libclang/cpp_parser.bzl` derives parser flags
from that toolchain, separately from the native QNX compiler.

To exercise that path without changing the unit guards, a temporary analysis
aspect required `cpp_parser_target_aspects()` and called the public
`run_cpp_parser_action` helper with its strict default. It declared the
`@score_tooling//cpp/libclang:libclang_toolchain_type` toolchain and the helper's
internal attributes, and requested its class outputs through an output group.
It was applied with `--config=qnx --keep_going` to:

- `//score/message_passing:message_passing_client_connection`
- `//score/message_passing:message_passing_qnx_dispatch_engine`
- `//score/message_passing:message_passing_qnx_dispatch_server`

The resulting `CppAnalyze` actions all used
`--target=x86_64-unknown-linux-gnu` and the Ubuntu 24.04 sysroot, not a QNX
target/sysroot. The common-client parser action completed, but that is still
Linux-flag extraction. Both native backend actions exited 1 with
`fatal error: 'sys/neutrino.h' file not found`. Partial class outputs can exist
after this failure; their presence is not accepted extraction.

The diagnostic used `--lockfile_mode=off` after the default error mode rejected
stale imagefs-extension metadata. Module dependencies, the checked-in lockfile,
external tooling sources and compatibility guards were not edited. The
temporary aspect was removed after the check.

## Wrapper and Runtime Boundaries

Explicitly requesting an incompatible wrapper and skipping it are not successful
analysis. A focused `--config=qnx --nobuild` request still rejected the client
unit because it requires the Linux constraint; the QNX backend unit guards
remain the same in the BUILD. Wildcard builds can skip incompatible wrappers
too. Runtime test wrappers are separate; see
[build and test](../build-and-test.md).

The 2026-11-17 engine-design baseline executed the public `qnx_dispatch_test`,
`timed_command_queue_test`, and `qnx_resource_path_test` targets with
`--config=qnx`. The infrastructure built the guest image and started the VM;
the guest identified QNX OS 8.0 on x86_64, and all 54/6/4 cases passed.
This confirms runtime execution is available independently of `unit()` analysis.
The [engine design](../../../dependability/software_unit_design/qnx_dispatch_engine.rst)
records selected behavior; the [verification inventory](../qnx-dispatch-engine-verification.md)
owns test scope and remaining checks.
These runtime tests were not repeated during the 3.1.0 analysis recheck.
The blocked analysis status and compatibility guards are unchanged.

## Next Check

On a tooling or analysis-toolchain update, check the resolved implementation for
target-aware QNX parsing with the configured SDK. Require a strict extraction
with the correct target/header context and an actual class/design comparison
before reviewing removal of compatibility guards in a separately scoped change.
Do not substitute tolerated parse errors, partial outputs, a successful host
wrapper, or the expected roadmap for that evidence.

See [the platform/tooling decision](../decisions/2026-11-04-platform-and-tooling-scope.md).