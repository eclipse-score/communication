# Client Connection Unit Design Type Comparison Limits

Status: open
Area: tooling
Scope: common-client class comparison; current pin 3.2.1, with historical 3.1.0/3.0.2 observations
Evidence checked: 2026-11-13; focused unit build and generated validation report
Additional evidence: 2026-11-17; engine parser reproduction and project
clarification of parameter constness and upstream fix status
Additional evidence: 2026-12-04; tooling 3.1.0 client unit build reproduces
the 12 documented field-type representation findings
Additional evidence: 2026-12-08; tooling 3.2.1 owning-unit build reports three
remaining helper-type qualification findings

## Finding

The [class view](../../../dependability/software_unit_design/client_connection_class_diagram.puml)
uses declaration-level C++ type names. The current 3.2.1 class validator reports three
type-representation differences, while its build succeeds with explicit
development maturity. Before this pilot the same wrapper built successfully
but reported `SKIPPED` because there were no design-class inputs.
The earlier baseline had 11 findings. The original `const ReplyCallback*` owner
added one callback-alias expansion difference. The owner is now
`const ReplySlotToken*`, independent of callback moves; its remaining difference
is qualification of the nested token type during C++ extraction. Its pointee
const remains meaningful; this is not permission to remove it.
Tooling 3.1.0 retained 12 findings after the two-helper extraction. Queue fields and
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

The tooling 3.1.0 recheck on 2026-12-04 reports the same 12 field-type surfaces:
qualified nested/shared types, callback lowering, PMR vector aliases and the
reply-slot token pointer. No missing-entity, inheritance, visibility or method
finding was reported. The build still succeeds through development maturity.
This structural check does not validate the changed blocking-admission behavior;
its [activity/prose debt](architecture-client-blocking-call-design.md) is separate.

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

The current 3.2.1 report begins `FAILED (3 error(s))`; development maturity makes
these findings non-blocking without hiding the report. `unit()` defaults to
release maturity, independently of the enclosing DE's development setting.
Do not assume that a successful `unit_design` target build alone runs the
implementation comparison; the owning unit does that.

## Representation Differences

| Count | Surface | Observed difference |
| --- | --- | --- |
| 3 on 3.2.1 | Helper field types | The design qualifies `ClientConnection::lifetime_`, `ClientConnection::sends_` and `ClientSendQueue::lifetime_`; C++ extraction retains the local helper type spellings. |
| 12 on 3.1.0 | Historical field types | Nested/shared type qualification, callback lowering, PMR vector spellings and the reply-slot token pointer. The current owning-unit report no longer lists the other nine differences. |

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

The parser accepted `const void*` but rejected the source spelling
`const void* const` at `RegisterImmediateEntry` before validation could run.
The validator subsequently treated the omitted top-level pointer `const` as
a mismatch. Dropping that qualifier from a by-value parameter does not change
the C++ function type; pointer-to-const was retained. Do not remove const from
the implementation to accommodate this notation limitation.

## Parameter Constness and Pointer Qualifiers

The project's lint rules require by-value parameters to be declared `const`
when their values are not modified in the function body. This includes the
pointer value independently of the pointed-to object: `T* const p` prevents
reassignment of `p`, but permits modification of `*p`. Pointee constness
(`const T*`) is a separate property and must not be discarded.

The pinned tooling's failures to parse or compare `* const` parameters are
known limitations, not reasons to change lint-compliant implementation
declarations. The engine pilot also reproduced rejection of the
`memory_resource* const` member declarator. Its selected class view omits that
member rather than changing the type; ownership is still described.
Unlike top-level const on a by-value parameter, member constness is meaningful
to the class design and must not be normalized away.

Per project clarification on 2026-11-17, fixes for this handling are already on
tooling main and were expected in the next tooling version. The 3.0.2 pilot
had not adopted them. This checkout now pins 3.2.1, but the individual
pointer-qualifier reproducers were not rerun by the upstream rebase.
The remaining field-type findings do not establish their fix status; recheck
the owning parsing/comparison cases before resolving that part of the record.

Keep the constness convention and parser-workaround explanations in developer
knowledge, not the published unit-design artifacts. Those artifacts should
describe ownership and behavior without explaining routine lint requirements
or temporary notation restrictions.

## Follow-Up

Keep readable source spellings and development-mode findings visible during
this pilot. Recheck on tooling upgrades before moving the unit to release
maturity. Separately reviewed tooling work should preserve qualified type and
alias identity across extraction and comparison, support pointer qualifiers,
and ignore only function-type-irrelevant top-level const on by-value parameters.
It must not erase pointee const or meaningful allocator distinctions.

The [unit rationale](../../../dependability/software_unit_design/client_connection.rst)
records cleanup behavior; the [verification inventory](../client-connection-verification.md)
owns regression evidence. Runtime tests address those changes separately;
they do not resolve these type-comparison findings. Native
QNX extraction remains a [separate tooling limitation](tooling-qnx-unit-analysis.md).