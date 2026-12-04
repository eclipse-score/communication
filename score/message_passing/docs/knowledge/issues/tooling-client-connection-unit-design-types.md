# Client Connection Unit Design Type Comparison Limits

Status: open
Area: tooling
Scope: common-client class comparison; tooling pin 3.1.0
Evidence checked: 2026-12-01; owning-unit build, strict extraction/comparison
replays, and isolated pointer-qualifier probes
Historical evidence: 2026-11-13 and 2026-11-17 with tooling 3.0.2

## Finding

The [class view](../../../dependability/software_unit_design/client_connection_class_diagram.puml)
uses declaration-level C++ type names. The unit's class validator reports 12
type-representation differences, while its build succeeds with explicit
development maturity. This count was reproduced on tooling 3.1.0; its
pointer-qualifier fixes do not resolve these field-type differences.
Before this pilot the same wrapper built successfully
but reported `SKIPPED` because there were no design-class inputs.
The earlier baseline had 11 findings. The original `const ReplyCallback*` owner
added one callback-alias expansion difference. The owner is now
`const ReplySlotToken*`, independent of callback moves; its remaining difference
is qualification of the nested token type during C++ extraction. Its pointee
const remains meaningful; this is not permission to remove it.
The two-helper extraction retains 12 representation findings. Queue fields and
the owner pointer are now declared on `ClientSendQueue`; descriptor retirement
is declared on `ClientConnectionLifetime`. The unit remains in development maturity.

The initial view also modeled `TimedCommandQueue` because both classes shared
the original compilation target, and produced 16 findings. That queue belongs
to the engine's client support, not the `ClientConnection` design. Removing it
from this view removed
five out-of-scope findings; no tooling defect was fixed by that scope correction.

The client unit now selects `message_passing_client_connection` for extraction;
engine unit inputs select their backend library and the separate
`message_passing_timed_command_queue`. This library split does not resolve the
type-representation limitations below.

The findings are presently assessed as representation limitations, not observed
runtime defects. Missing entities, inheritance, member visibility, and method
presence were not reported. This is not complete behavioral verification or
review acceptance of the design.

## Reproduction

Run from the communication repository root:

```sh
bazel build //score/message_passing:client_connection
cat bazel-bin/score/message_passing/client_connection/validation.log
```

The checked report begins `FAILED (12 error(s))`; development maturity makes
these findings non-blocking without hiding the report. `unit()` defaults to
release maturity, independently of the enclosing DE's development setting.
Do not assume that a successful `unit_design` target build alone runs the
implementation comparison; the owning unit does that.

On 2026-12-01, replaying the owning unit's C++ extraction without
`--allow-parse-errors` exited 0 and produced a byte-identical class model.
Replaying its validator without `--warn-on-errors` exited 1 with the same
12 findings. The baseline therefore does not depend on tolerated C++ parse
errors, but it is not zero-finding design acceptance.

Obtain the active commands with:

```sh
bazel aquery 'mnemonic("CppAnalyze|UnitValidate", //score/message_passing:client_connection)'
```

For strict replays, remove the respective leniency flag and redirect outputs
to temporary files; do not overwrite Bazel-managed outputs.

## Representation Differences

| Count | Surface | Observed difference |
| --- | --- | --- |
| 12 | Field types | Unqualified nested types, including the reply-slot token, become qualified; callback aliases expand to `move_only_function`; PMR vector spellings become `vector`. |

The declaration anchors are [ClientConnection](../../../client_connection.h),
[ClientSendQueue](../../../client_send_queue.h), and
[ClientConnectionLifetime](../../../client_connection_lifetime.h)
and the callback aliases in [IClientConnection](../../../i_client_connection.h).

## Earlier Queue Findings

The original view's five additional findings were a qualified queue field type,
the expansion of `ProcessQueue`'s `TimePoint` return alias, and three owner
parameter qualifier differences in [TimedCommandQueue](../../../timed_command_queue.h).
These remain relevant when authoring the engine designs, not findings in the
current client view.

On tooling 3.0.2, the parser accepted `const void*` but rejected the source spelling
`const void* const` at `RegisterImmediateEntry` before validation could run.
The validator subsequently treated the omitted top-level pointer `const` as
a mismatch. Dropping that qualifier from a by-value parameter does not change
the C++ function type; pointer-to-const was retained. Do not remove const from
the implementation to accommodate a notation limitation. These qualifier
failures are historical, not the 3.1.0 result below.

## Parameter Constness and Pointer Qualifiers

The project's lint rules require by-value parameters to be declared `const`
when their values are not modified in the function body. This includes the
pointer value independently of the pointed-to object: `T* const p` prevents
reassignment of `p`, but permits modification of `*p`. Pointee constness
(`const T*`) is a separate property and must not be discarded.

The 3.0.2 engine pilot also reproduced rejection of the
`memory_resource* const` member declarator. Its selected class view omits that
member rather than changing the type; ownership is still described. The
2026-11-17 project clarification identified upstream qualifier fixes. The
following 3.1.0 probes now confirm their relevant parsing/comparison behavior.

A minimal C++ class declaring `Call(const void* const owner)` and
`int* const pointer_{nullptr}` was extracted strictly. Each design was parsed
separately and compared without development leniency:

| Design probe | Observed 3.1.0 result |
| --- | --- |
| Parameter `const void* const` | Parses; strict comparison exits 0 |
| Parameter `const void*` | Parses; strict comparison exits 0, ignoring only top-level parameter const |
| Parameter `void*` | Parses; strict comparison exits 1 with one parameter-type finding |
| Member `int* const` | Parses; strict comparison exits 0 |
| Member `int*` | Parses; strict comparison exits 1 with one field-type finding |
| Member `score::cpp::pmr::memory_resource* const` | Parses; parser-only probe, not an allocator-type comparison |

Pointer-qualifier parsing and the tested top-level parameter-const comparison
are no longer blockers on 3.1.0. Pointee const and member const remain meaningful
and were not erased by normalization. The selected engine view was not expanded
during this recheck, and native QNX implementation comparison remains separate.

Keep the constness convention and parser-workaround explanations in developer
knowledge, not the published unit-design artifacts. Those artifacts should
describe ownership and behavior without explaining routine lint requirements
or temporary notation restrictions.

## Follow-Up

Keep readable source spellings and the remaining development-mode findings
visible during this pilot. Recheck on tooling upgrades before moving the unit
to release maturity. Separately reviewed tooling work still needs to preserve
qualified type and alias identity across extraction and comparison, without
erasing pointee const, member const or meaningful allocator distinctions.

The [unit rationale](../../../dependability/software_unit_design/client_connection.rst)
records cleanup behavior; the [verification inventory](../client-connection-verification.md)
owns regression evidence. Runtime tests address those changes separately;
they do not resolve these type-comparison findings. Native
QNX extraction remains a [separate tooling limitation](tooling-qnx-unit-analysis.md).