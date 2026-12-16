---
name: score-architecture
description: "Software architectural design for S-CORE SEooCs using the rules_score Bazel rules. USE FOR: writing PlantUML static/dynamic/public_api/internal_api diagrams, structuring dependable_element → component → unit hierarchies, wiring architectural_design / unit / unit_design / component / dependable_element targets, PlantUML stereotype and interface/port conventions, the modeled-vs-implemented architecture consistency check, integrity levels, certified scope, and requirement allocation to architectural elements. Use when working on architecture, .puml files, component/unit structure, or the rules_score architecture rules."
argument-hint: "component/unit or diagram to model"
---

<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# S-CORE Architecture Skill

Software architectural design for a **Safety Element out of Context (SEooC)** using the
`rules_score` Bazel rules. Architecture is expressed as PlantUML diagrams **and** as Bazel
targets; `rules_score` automatically verifies that the two stay consistent and assembles them
into Sphinx documentation with a traceability report.

**The PlantUML `static` diagram is the design; the Bazel model is a mechanical transcription of
it.** Always design first (collaboratively, in PlantUML), agree the decomposition with the user,
*then* write the Bazel targets. See **Workflow** below.

> **Source of truth**: the rule macros under `bazel/rules/rules_score/private/`
> (`architectural_design.bzl`, `unit.bzl`, `unit_design.bzl`, `component.bzl`,
> `dependable_element.bzl`), the validator specifications in
> [validator specifications](https://eclipse-score.github.io/tooling/latest/development/validator_specs.html) (what is
> checked + which PlantUML notation is valid), and the standalone examples in
> [`bazel/rules/rules_score/examples/`](../../../bazel/rules/rules_score/examples)
> (`seooc/` and `minimal/`). When source and documentation disagree, the source wins. Every
> code block in this skill is quoted verbatim from those examples/specs.

## When to use

- Writing PlantUML architecture diagrams (`static`, `dynamic`, `public_api`, `internal_api`)
- Structuring the `dependable_element → component → unit` hierarchy in Bazel
- Wiring `architectural_design`, `unit`, `unit_design`, `component`, `dependable_element`
- Understanding the architecture consistency, certified-scope, and integrity-level checks

## Not for

- Requirement records and traceability → **score-requirements**
- FMEA / FailureMode / FTA safety analysis → **score-safety-analysis**
- Test annotation and coverage → **score-testing**
- End-to-end SEooC assembly / choosing which skill to use → **rules-score**

---

## Workflow: design first in PlantUML, then model in Bazel

Architecture work in `rules_score` has **two phases, in strict order**. Do not merge them, and do
not start with the Bazel targets.

### Step 1 — Design the *targeted architecture* (PlantUML `static`) — collaborative

The static PlantUML diagram is the **design artifact** and the **first thing you produce**. It
captures the intended decomposition: which components and units exist, how they nest, and which
interfaces connect them. This is a *design decision*, not a transcription — use the criteria in
**Determining Components & Units** below to shape it.

**Collaborate with the user here — do NOT silently guess a decomposition.** Unit/component
boundaries are rarely unambiguous, so when uncertain:

- **Propose** one or two concrete decomposition options, each with the trade-offs (cohesion,
  interface count, requirement allocation, failure containment), and ask the user to choose.
- **Ask** clarifying questions about feature boundaries, ownership, which behaviour is public vs
  internal, and expected unit interactions.
- **Iterate** on the `static` diagram (and, if useful, `public_api` / `internal_api` / `dynamic`)
  until the user **explicitly agrees**. The agreed diagram is the **targeted architecture**.

> Step 1 is not done until the user has signed off on the decomposition. Treat an unclear
> component/unit split as a blocker to resolve *with the user*, not a detail to invent.

### Step 2 — Model the agreed architecture in Bazel — mechanical

Only *after* the targeted architecture is agreed, translate it **1:1** into Bazel targets. This
step is **mechanical**: every `<<SEooC>>` / `<<component>>` / `<<unit>>` in the diagram becomes a
`dependable_element` / `component` / `unit` target **with the same name and the same nesting**.
The `bazel_component` validator enforces that the Bazel model matches the diagram exactly, so
there are no design decisions left here — only faithful transcription.

> Never write the Bazel targets first and reverse-engineer a diagram to match. The diagram is the
> design; the Bazel model follows it.

---

## Modeled vs. Implemented Architecture

- **Modeled** — the PlantUML diagrams passed to `architectural_design` (`static`, `public_api`,
  `internal_api`, `dynamic`). What the architecture is *supposed* to look like.
- **Implemented** — the actual Bazel targets: `unit(implementation = [...])` wraps real source,
  `component(components = [...])` groups units, `dependable_element(components = [...])` assembles
  the SEooC. What the architecture *actually* is.

Because both views are authored independently they can drift. `rules_score` runs an **architecture
consistency check** in `bazel test //pkg:<dependable_element>`: every component/unit in
`dependable_element.components` must appear, under the same name, in the `static` PlantUML diagram
— and vice versa. A mismatch fails the test.

---

## Hierarchy

```
dependable_element   (SEooC — complete Safety Element out of Context)
└── component        (groups units; owns component requirements + integration tests)
    ├── unit         (smallest independently verifiable element: implementation + unit tests)
    └── component    (components can nest for deeper hierarchies)
        └── unit
```

Two rules:

- A `unit` must always be wrapped in a `component`. A unit directly under `dependable_element`
  (or a `<<unit>>` directly under `<<SEooC>>`) is an error.
- A `component` may nest: it can contain other components as well as units, to arbitrary depth.

---

## Determining Components & Units (authoring guidance)

The rules only check that the modeled and implemented structure *match* — not
that the decomposition is *good*. Deciding what becomes a `component` vs a `unit`
is a design activity governed by the S-CORE
[Architecture Design process area](https://eclipse-score.github.io/process_description/main/process_areas/architecture_design/index.html);
the authoritative distillation lives in
[Decomposition guide](https://eclipse-score.github.io/tooling/latest/user_guide/architecture/decomposition.html)
(*Determining Components and Units*). Decompose **top-down** from the SEooC's
public API and requirements until every leaf is a testable unit.

**A `unit` is the smallest independently verifiable element.** Model as a unit when ALL hold:

- Single responsibility — statable in one sentence with no "and".
- Independently unit-testable through a narrow interface, without the rest of the SEooC.
- Cohesive implementation — its source files change together and share data.
- One owner; backed by a `unit_design` validated against the code.

> Split a unit as soon as its class diagram grows unrelated class clusters or its
> tests split into groups that never share fixtures.

**A `component` groups collaborating units** that realise one feature or provide one
internal interface. Introduce a component when:

- Several units together deliver one feature / one internal API.
- There is behaviour that only emerges from unit *interaction* → owns **component
  integration tests** and **`CompReq`** records.
- You need a stable boundary to allocate requirements and reason about in safety analysis.

**Boundary heuristics** (high cohesion / low coupling applied to the element levels):

| Heuristic | Rule of thumb |
|-----------|---------------|
| Cohesion first | Group what changes together / shares data; split what changes for different reasons. |
| Minimise interfaces | Prefer the decomposition with the *fewest, narrowest* interfaces between elements. A chatty boundary is misplaced. |
| Follow requirement allocation | A `CompReq` belongs to exactly one component. A req that splits across groups marks a boundary; one that stays inside keeps the group together. |
| Failure containment | A boundary is also a safety-analysis boundary — draw it so a failure can be argued and a control measure placed at one element. |
| Isolation-testable | If a candidate unit can't be unit-tested alone, merge it or introduce an internal-API seam to substitute the dependency. |

**Public vs internal interface:** an interface is **public API** only when it is part
of the SEooC's contract with its environment (bound from `<<SEooC>>`, feeds
`FailureMode.interface`). Keep it minimal — every public method is an obligation and a
safety-analysis entry point. Everything else is **internal API**, modeled inside the
owning element's namespace. Promote internal → public only when an external requirement forces it.

**Anti-patterns:** folder-driven decomposition (component per directory), god unit
(unrelated responsibilities accreted into one unit), anaemic component (only forwards
calls, owns no tests/requirements), leaky public API (exposed for convenience, drags in
extra failure modes and AoUs).

---

## Static Architecture (PlantUML) — Step 1 (design)

This is the **design step**: produce and agree this diagram with the user *before* any Bazel
targets exist (see **Workflow**). Write a class/component diagram that names **every** `component`
and `unit` of the intended decomposition.
The validator identifies elements by their **stereotype**, not by the PlantUML keyword — both
`package` and `component` keywords are accepted at each level.

| Stereotype | Valid keywords | Meaning | Bazel rule |
|------------|----------------|---------|------------|
| `<<SEooC>>` | `package`, `component` | SEooC boundary | `dependable_element` |
| `<<component>>` | `component`, `package` | Architectural component | `component` |
| `<<unit>>` | `component`, `package` | Leaf implementation unit | `unit` |

```text
@startuml static_design

package safety_software_seooc_example <<SEooC>> {
    component component_example <<component>> {
        component unit_1 <<unit>>
        component unit_2 <<unit>>
        component sub_component_example <<component>>

        interface InternalInterface
        unit_1 -l-( InternalInterface
        unit_2 -r- InternalInterface
    }
}

interface SampleLibraryAPI

safety_software_seooc_example -d- SampleLibraryAPI

@enduml
```

*(Verbatim from [`examples/seooc/design/static_design.puml`](../../../bazel/rules/rules_score/examples/seooc/design/static_design.puml). The three `<<component>>`/`<<unit>>`
names — `component_example`, `unit_1`, `unit_2`, `sub_component_example` — are exactly the Bazel
target names, and `safety_software_seooc_example` matches the `dependable_element` name.)*

### Interfaces & ports

Any component-type element (`<<SEooC>>` or `<<component>>`) can bind an interface with lollipop
syntax — `-(` for a **required** (incoming) binding and `-`, `--`, or `--()` for a **provided** (outgoing) one.
The `bazel_component` validator does not check interface bindings themselves, but the API and
sequence validators do (see below).

When you need an explicitly named, standalone binding point (e.g. to distinguish multiple provided
interfaces), declare a `portin` / `portout` inside the `<<SEooC>>` or `<<component>>` element
(from the `bazel_component` validator spec):

```text
package MySeooc <<SEooC>> {
    portin  p_in   ' required interface port
    portout p_out  ' provided interface port
}

interface IRequired
interface IProvided

p_in  -( IRequired : requires
p_out - IProvided : provides
```

- `portin` / `portout` must be declared **inside** the `<<SEooC>>` or `<<component>>` element.
- A plain `package` **without** a stereotype cannot carry interface bindings.
- Elements with other stereotypes (`actor`, `database`, …) are not valid on the left of a binding.

---

## Dynamic, Public API, Internal API

Every diagram kind is checked by one or more validators (see **Active validations** below) — none
of them is "documentation only". `static` is checked against the Bazel structure; the others are
cross-checked against each other and against the implementation.

| View | Attribute | Cross-checked against | Purpose |
|------|-----------|-----------------------|---------|
| **Static** | `static` | Bazel `dependable_element`/`component`/`unit` tree; internal API; public API; sequences | Structural component/unit tree — the anchor for all other checks |
| **Dynamic** (sequence) | `dynamic` | Static component diagram; internal API | Unit interactions — participant names and cross-unit calls |
| **Public API** | `public_api` | Static diagram (top-level interfaces bound from the SEooC) | Interfaces the SEooC exposes (class diagrams only); each public method becomes an `ApiMethod` TRLC record that `FailureMode.interface` references |
| **Internal API** | `internal_api` | Static component diagram; sequences | Interfaces between components/units inside the SEooC |

Real example diagrams (verbatim, from [`examples/seooc/design/`](../../../bazel/rules/rules_score/examples/seooc/design)):

```text
' dynamic_design.puml — sequence diagram
@startuml
participant unit_1 <<unit>>
participant unit_2 <<unit>>

unit_1 -> unit_2 : GetData()
return Data*
@enduml
```

```text
' public_api.puml — top-level interface exposed by the SEooC
@startuml
namespace safety_software_seooc_example {
    interface SampleLibraryAPI {
        + GetNumber(): int
    }
}
@enduml
```

```text
' internal_api.puml — interface modeled inside its owning component's namespace
@startuml
namespace safety_software_seooc_example {
  namespace component_example {
    interface InternalInterface <<interface>>{
      {abstract} GetData(BindingType binding): Data*
    }
  }
}
@enduml
```

- **Public API** interfaces must be top-level in the static diagram and bound from the `<<SEooC>>`
  (e.g. `safety_software_seooc_example -d- SampleLibraryAPI`); interfaces nested inside
  components/units are treated as *internal* API.
- **Public API records**: only public methods (all overloads) and free functions yield `ApiMethod`
  records; attributes, enums, typedefs and non-public members yield none. `package` is required with
  `public_api`; reports show the generated `public_api.trlc` as item location, not the `.puml`.
- **Internal API** interfaces are modeled inside the owning element's `namespace` so their
  fully-qualified name reflects containment.


### Sequence diagrams

See the [sequence modelling examples](https://eclipse-score.github.io/tooling/latest/user_guide/unit_design/sequence_diagrams.html)
and the [sequence design specification](https://eclipse-score.github.io/tooling/latest/development/validator_specs/sequence_design.html).

| Write | Meaning | Checked against |
|-------|---------|-----------------|
| `participant unit_1 <<unit>>` | unit (or class in `unit_design`) | unit / class ids |
| `participant comp_a` | component or SEooC as one black box | component ids; does not cover its units |
| `actor User` | application using the SEooC | public API |
| `participant Platform <<external>>` | platform or other SEooC (letter case of the stereotype is ignored) | not checked |
| `[-> unit_1 : op()` | found gate: unspecified sender | method checked against the interfaces the element provides (internal or public API); counts for coverage |
| `unit_1 ->] : op()` | lost gate: unspecified receiver | not checked; does not count for coverage |

- `->` is a synchronous call, `->>` an asynchronous call (only `>>` / `<<` heads are async; `\` and `/`
  are drawing style); `-->` / `-->>` and `return` are replies and are never validated as calls. Only
  `A -> B ** : op()` is a create message (`!!` a delete message); a `create X` statement does not
  change the kind of the following messages.
- Actor to SEooC: the method shall be declared on a public API interface the element provides (`)-`).
  Callback (any call from an SEooC element to an actor): the label shall name a public API interface
  the element requires (`-(`), one of its methods, or a callback value name: a public API parameter
  of a `<<callback>>` interface type, or a value the actor registered earlier in the same diagram
  (`App -> unit : Register(cb)` then `unit ->> App : cb(a, b)`; same actor, required type, `operator()`
  argument count; `&cb`, `std::move(cb)`, `std::forward<T>(cb)` also register `cb`; a registered name
  wins over an interface or method of the same name; registrations stay within one diagram). Without
  component context the whole public API
  is searched by name. Checked whenever a public API is declared, even without internal API diagrams.
- A component or SEooC lifeline is a black box: it needs a shared interface with its partner (union of
  its units' interfaces), the method shall be declared on a shared interface, and it never covers the
  interface connection between two units inside it.
- `actor` / `<<external>>` declared in any sequence diagram applies to that uid in all of them. Such a
  uid shall not name a unit, component or SEooC.
- **Zoom**: a call `X -> C : op()` into a SEooC, component or unit is refined by a call from the same
  sender with the same method to a direct child of `C` in another diagram; the call shall be the first
  call of that diagram. No marker is needed. Every
  call `C` makes to an element outside it or to its environment shall appear in at least one refining diagram, which shall not use
  elements outside `C` beyond those partners, nor `C` itself. Close a synchronous zoomed call with
  `-->`, `return` (after `++` or `activate`) or `deactivate`; an asynchronous one (`->>`) needs no
  reply
  (validator specification: https://eclipse-score.github.io/tooling/latest/development/validator_specs/sequence_refinement.html). In the docs the call label links to
  the refining diagram.
- **Same-level detail**: an entry without calls from its receiver or descendants links to another
  diagram's first call with the same resolved sender, receiver, non-empty method and call kind if
  that detail has such a call. Both synchronous windows must close; asynchronous windows need
  `ref over Receiver : score-window-end` on every path (one-line markers are hidden in the docs).
  Entries in different cases of one `alt` do not overlap. Automatic matching, also across
  architectural designs, can link unrelated scenarios. The receiver stays visible; normal sequence/API validation still applies.
- **Arguments**: when both calls write arguments, zoom and same-level details need the same count and
  equal arguments (`Mode::kSet` equals `kSet`, `HandleType handle` equals `handle`, but `*p` differs
  from `p` and `1.5` from `5`); otherwise
  arguments are not compared. A detail with other arguments is not reported, it just does not refine.
- **Fragment refinement**: `ref over P1, P2 : arch-ref <diagram>` is refined by the diagram with that
  `@startuml` name, e.g. one per `alt` case. The diagram (and the diagrams it refers to) shall exist
  once, stay inside the `ref over` participants and not lead back. If one `alt` case has an
  `arch-ref`, every case with calls needs one (not checked for an `alt` without `else`). Calls of the
  referenced diagram count as exits of a zoom window. The box text links to the diagram in the docs.

---

## Element Identifiers

Every element across the `static`, `unit_design` (class), and `dynamic` (sequence) diagrams is
resolved to a **canonical identifier**. Two elements are the same architecture element exactly
when their identifiers match — that is how the validators link a `static` component to its
`unit_design` class and to a `dynamic` sequence participant. You never write an identifier
yourself; it is assembled from two inputs joined with `.`:

| # | Input | Comes from | Example |
|---|-------|-----------|---------|
| 1 | Internal scope | The `package`/`component`/`namespace` nesting the element is written in | `logging.Recorder` |
| 2 | Name | The name written in the declaration | `Backend` |

joined: `logging.Recorder.Backend`. `::` and `.` are equivalent separators; a
dotted/`::`-qualified reference (an interface binding, a class relationship, …) is read relative
to the enclosing scope.

**The name is the identity.** It must be an identifier path (segments of letters, digits and `_`
separated by `.` or `::`). Prose such as `component "Unit 1" as unit_1` is an error; put prose
into a note, a stereotype or a relation description. An `as` alias is only a local reference key:
relations, messages, `activate`, `destroy`, `create` and `ref over` refer to an aliased element
by its alias, never by its name.

| What you write | Identifier comes from |
|-----------------|-----------------------|
| `participant "logging::Recorder::Backend" as Backend` | the name (`logging.Recorder.Backend`); `Backend` is the local key |
| `participant Backend` | the name (`Backend`) |
| `component unit_1 <<unit>>` | the name (`unit_1`) |
| `participant "Unit 1" as unit_1` | error: free-text name |

If a participant represents a nested unit, write the full qualified name — `"Component::Unit"` —
so the identifier matches the `static` diagram. A name that does not resolve to the same identifier
as the component diagram is a **cross-diagram validation mismatch** (see **Active validations**,
`component_sequence.md`).

**Best practices**:
- Name every architecture-relevant element with the Bazel target / C++ name; skip the alias unless
  the name is long or qualified.
- Mirror the nesting between the `static` and `unit_design` diagrams; scope segments must be
  identical on both sides.
- In sequence diagrams, write the full qualified name (`"Component::Unit"`) once nesting is
  involved; use the bare name only when the unit is top-level.
- Declare out-of-scope parties as `actor` or `participant X <<external>>` (see **Sequence diagrams**).
- Treat identifiers as derived, not authored — to change one, change the nesting or the name, not
  the identifier itself.

> Full rule set (qualified-reference resolution, uniqueness errors):
> `plantuml/parser/docs/element-identifiers.md` (this repo) — the resolver's authoring guide.

---

## Bazel Rules — Step 2 (mechanical)

Do this **only after the targeted architecture is agreed with the user** (see **Workflow**). Each
`<<SEooC>>` / `<<component>>` / `<<unit>>` in the agreed `static` diagram maps to exactly one
target below, **same name, same nesting** — a faithful transcription, not a new design.

Load from the aggregator:

```starlark
load(
    "@score_tooling//bazel/rules/rules_score:rules_score.bzl",
    "architectural_design",
    "unit",
    "unit_design",
    "component",
    "dependable_element",
)
```

### `architectural_design`

One target bundles every diagram kind (from [`examples/seooc/design/BUILD`](../../../bazel/rules/rules_score/examples/seooc/design/BUILD)):

```starlark
architectural_design(
    name         = "sample_seooc_design",
    package      = "sample_seooc_api",   # required with public_api; TRLC package of public_api.trlc
    static       = ["static_design.puml", "overview_design.puml", "index.md"],
    dynamic      = ["dynamic_design.puml"],
    public_api   = ["public_api.puml", "public_api.rst"],
    internal_api = ["internal_api.puml"],
    visibility   = ["//visibility:public"],
    # maturity = "development",  # report findings as warnings in bazel test
)
```

`static` accepts more than one `.puml` file, all of them component/package diagrams; class
diagrams belong in the elaborating unit's own `unit_design(static=[...])` instead. All files are
resolved *together* in one pass (`ComponentResolver::resolve_group`), then merged by entity id (the
full parent-name dot-path) into a single architecture: re-declaring the same entity (same id) in
more than one file is allowed and merges its relations, as long as `stereotype`/element type agree
everywhere it's declared. A top-level element *with a body* in one file that has the same name,
element type and stereotype as a *nested* declaration in exactly one other file is implicitly
reparented onto that declaration's parent chain instead of becoming a new top-level entity (matching
is by name, so the files may use different aliases). This is how `static_design.puml` can declare
only `component_example`'s children with **no SEooC wrapper**, while `overview_design.puml` nests
`component_example` under the SEooC boundary. A bodyless re-declaration and a rooted name (`::X`)
stay separate top-level entities. Reparenting is transitive (a cycle is an `ImplicitParentCycle`
error); matching nested declarations under more than one distinct parent is an
`AmbiguousImplicitParent` error rather than a guess. A parent whose children are split across files
with no single file containing all of them is an error. Re-nesting an entity under a different
parent across files is *not* caught here (different parent => different id => a different entity);
that class of mistake surfaces as a Bazel <-> diagram mismatch (extra/missing entity) in the
`bazel_component` check below.

A relation's *source* must be declared (or reparented) in the file that writes it; only its
*target* may resolve to another file in the same `static` group (falling back to the group only
when unresolved locally, erroring `AmbiguousReference` if more than one other file resolves it).
Referencing a source that isn't local is a `CrossFileRelationSource` error — *unless* the relation
is undirected (no arrowhead, no dependency-style decoration), in which case the two sides are
swapped instead of erroring (the locally-declared endpoint becomes the source).

The same multi-file split applies to every other view, resolved as **one group per view** (ids are
never shared across views; `unit_design` has one group for `static` and one for `dynamic`). Files
are bucketed by diagram kind, detected per file in the order component, activity, class, sequence:

- **Class** (`public_api`, `internal_api`, `unit_design` `static`): overview nests `class X`
  without a body, the detail file declares `class X { ... }` with no wrapper (same reparenting as
  components; a bodyless declaration is a reference). Two bodies for one id =
  `class "<id>" is defined more than once`; different type/stereotype = conflict. Always write the
  `class` keyword — `package p { interface I }` is detected as a *component* diagram.
- **Sequence** (`dynamic`, `unit_design` `dynamic`): one cast file declares `participant
  "pkg::Comp::Unit" as Alias`; scenario files use only the alias and need `activate` (a bare
  message-only file is detected as a component diagram). Message endpoints and `create` resolve
  against other files' explicit participants (local wins; distinct uids =
  `AmbiguousParticipantReference`); lifecycle and `ref over` stay file-local.
- **Activity**: no names, nothing to share.

Full rules and examples: `plantuml/parser/docs/element-identifiers.md` (section 4).

`static`/`dynamic` accept `.puml`, `.iuml`, `.png`, `.svg`, `.rst`, `.md`. To share statements
between diagrams, `!include` a fragment (a `.iuml` file without `@startuml`) and list it in any
view. The directive's path is relative to the including file's directory. Fragments are source
files; in the target's repository they, like that repository's diagrams of the view, must be in
the package of the target or below. A `.iuml` file is never a diagram (no output, no wrapper
page; any view's diagrams may include it; not in `unit_design`). Views may list files of other
repositories (a SEooC may span repositories). They stage below `<view>/_repos/<module>/` at their
repository-relative path (`_repos/` is reserved), and a diagram may `!include` fragments of its
own repository only. To combine a
diagram with prose, add both the RST/Markdown wrapper *and* the referenced `.puml` to the same
list (as `public_api.puml` + `public_api.rst` above, which overrides `public_api.puml`'s
generated wrapper page); the wrapper embeds the diagram with `.. uml:: file.puml`. `index.md`
above is a directory-level `index` page instead, so it *composes* with (rather than overrides)
the static view's generated navigation — see the next paragraph.

Each view builds a navigation tree mirroring the on-disk directory layout of its diagrams:
every `.puml` gets an auto-generated wrapper page, and every directory gets a generated
`index.rst` listing its diagrams and sub-directories. Authored pages slot into that tree
**by name**:

- **`<stem>.rst`/`<stem>.md` next to `<stem>.puml` overrides** that diagram's generated
  wrapper page — this is exactly the wrapper pattern above. The `.puml` is still staged
  beside it so `.. uml:: <stem>.puml` resolves.
- **`index.rst`/`index.md` in a directory composes** with that directory's generated
  navigation: the authored body renders first, the generated toctree follows. It never
  replaces it, because a missing toctree entry means an orphaned page. **Give an
  `index.rst` body a section title** — it becomes the page title, and without one Sphinx
  warns that a toctree entry has no title. An `index.md` body sits below the generated
  title.

Build-time errors (each naming the offending files): a diagram named `index.puml` (that stem
is reserved for the navigation page); two files in one view resolving to the same staged path;
a stem having both `.rst` and `.md`. For a page you want fully outside this scheme, leave the
`.puml` out of the view
attribute and reference it via your own `.. uml::` elsewhere in the docs tree.

### `unit_design`

```starlark
# examples/seooc/unit_1/docs/BUILD — globs the class-diagram .puml + its RST wrapper
unit_design(
    name = "unit_design",
    static = glob(["*.puml", "*.rst"]),
    visibility = ["//visibility:public"],
)
```

The unit-design class diagram is validated against the C++ implementation (see **Active
validations**). Real class diagram from [`unit_1/docs/unit_1_class_diagram.puml`](../../../bazel/rules/rules_score/examples/seooc/unit_1/docs/unit_1_class_diagram.puml):

```text
@startuml unit_1_class_diagram
namespace unit_1 {
    class Foo {
        + GetNumber() : uint8_t
        + SetNumber(value : uint8_t) : void
    }
}
@enduml
```

**RST heading convention**: unit-design RST fragments are `.. include::`-d into the generated unit
page, which already uses `=` and `-` headings. Any title inside the fragment **must** use a
not-yet-used character such as `^` so it becomes a sub-subsection.

### `unit`

From [`examples/seooc/unit_1/BUILD`](../../../bazel/rules/rules_score/examples/seooc/unit_1/BUILD):

```starlark
unit(
    name           = "unit_1",
    unit_design    = ["//unit_1/docs:unit_design"],
    implementation = [":unit_1_lib"],            # cc_library/cc_binary/rust_library/...
    tests          = [":unit_1_test"],
    visibility     = ["//visibility:public"],
)

cc_library(
    name = "unit_1_lib",
    srcs = ["foo.cpp"],
    hdrs = ["foo.h"],
    deps = ["@some_other_library"],
)

cc_test(
    name = "unit_1_test",
    srcs = ["foo_test.cpp"],
    deps = [":unit_1_lib", "@googletest//:gtest_main"],
)
```

`implementation` targets are certified implicitly. Declare other targets in their transitive closure with
`additional_scope_targets = ["//pkg:lib"]` (exact targets, resolved as deps) or `additional_scope_packages = ["//pkg/..."]`
(`//pkg` = one package, `//pkg/...` = package tree, optional `@repo` prefix). `scope` is deprecated and will be removed in 4.0.0.

### `component`

From [`examples/seooc/BUILD`](../../../bazel/rules/rules_score/examples/seooc/BUILD) — a component can
contain both units and nested components:

```starlark
component(
    name = "component_example",
    components = [
        "//unit_1:unit_1",
        "//unit_2:unit_2",
        ":sub_component_example",   # nested component
    ],
    requirements = ["//docs/requirements:component_requirements"],  # component_requirements targets
    test_case_coverage_lock = "test_case_coverage.lock.yaml",       # see score-testing
    tests = [],
)

component(
    name = "sub_component_example",
    requirements = ["//docs/requirements:component_requirements_sub"],
    tests = [],
)
```

### `dependable_element` (SEooC)

From [`examples/seooc/BUILD`](../../../bazel/rules/rules_score/examples/seooc/BUILD):

```starlark
dependable_element(
    name                   = "safety_software_seooc_example",
    architectural_design   = ["//design:sample_seooc_design"],
    requirements           = ["//docs/requirements:feature_requirements"],   # FeatReq targets
    dependability_analysis = [":sample_dependability_analysis"],
    components             = [":component_example"],
    tests                  = [],
    integrity_level        = "B",              # A/B/C/D, hierarchy D > C > B > A
    glossary               = ["//docs:glossary"],
    maturity               = "development",    # scope/integrity violations become warnings
    aou_forwarding         = "aou_forwarding.yaml",
    deps                   = ["@some_other_library//:other_seooc"],
    visibility             = ["//visibility:public"],
)
```

> `integrity_level` uses `A`/`B`/`C`/`D` for the element hierarchy. Requirement records
> themselves use the `ScoreReq.Asil` enum, which only has `QM`/`B`/`D` (see **score-requirements**).

For the smallest possible SEooC wired end-to-end in a single BUILD file, see
[`examples/minimal/BUILD`](../../../bazel/rules/rules_score/examples/minimal/BUILD).

---

## Active Validations

`rules_score` runs a set of consistency validators at `bazel build`/`bazel test` time.
**Bazel ↔ component** runs when building the `dependable_element`. The diagram-to-diagram checks
run at `bazel test //pkg:<architectural_design>` time, and **Class design ↔ implementation** at
`bazel test //pkg:<unit>` time (both fail in `release`, warn in `development`). With `public_api`,
the same architectural-design test also runs `trlc --verify` on the generated `public_api.trlc`;
TRLC errors fail in both maturities. Their
normative behaviour is specified in
[`validator specifications`](https://eclipse-score.github.io/tooling/latest/development/validator_specs.html) — **this is
the source of truth for what is checked and which notation is valid**.

| Validator | Spec | Compares | Case |
|-----------|------|----------|------|
| **Bazel ↔ component** | `bazel_component.md` | `dependable_element`/`component`/`unit` targets ↔ `static` PlantUML | insensitive |
| **Component ↔ public API** | `component_public_api.md` | top-level interfaces in `static` ↔ `public_api` class diagram; must be bound from the SEooC | sensitive |
| **Component ↔ internal API** | `component_internal_api.md` | interfaces in `static` ↔ `internal_api` diagram | sensitive |
| **Component ↔ sequence** | `component_sequence.md` | unit ids + interface connections in `static` ↔ `dynamic` sequence diagrams | sensitive |
| **Sequence ↔ internal API** | `sequence_internal_api.md` | sequence method calls ↔ `internal_api` interfaces (method name, consumer/provider role, interface coverage, gate messages) | sensitive |
| **Sequence ↔ public API** | `sequence_public_api.md` | actor calls and callbacks in sequence diagrams ↔ `public_api` class diagram | sensitive |
| **Class design ↔ implementation** | `class_design_implementation.md` | `unit_design` class diagram ↔ C++ implementation (entities, methods, variables, enums, relationships, templates) | sensitive + type normalization |

Additional element-level checks (see [Concepts and checks](https://eclipse-score.github.io/tooling/latest/getting_started/general.html)):

| Check | Rule | Effect |
|-------|------|--------|
| **Certified scope** | every target reached via `unit.implementation` must be covered by a certified target, package or package subtree | uncertified deps fail the dependable-element verdict test |
| **Integrity level** | a `dependable_element` must not `deps` on one with a lower `integrity_level` (D > C > B > A) | violation fails the dependable-element verdict test |

> **Only `bazel_component` is case-insensitive** — every other validator matches names
> case-sensitively. Keep diagram names identical to the code/target names. Two `<<SEooC>>`/
> `<<component>>`/`<<unit>>` ids must not differ only in case, nor two ids of any other kind;
> ids of different kinds may (unit `runtime` next to interface `Runtime` is fine).
>
> `maturity = "development"` turns findings into warnings for that target only; rejected diagrams
> render as error SVGs and produce SARIF findings instead of failing the docs build. Set maturity per
> `architectural_design`, `unit`, `component`, `safety_analysis` and `dependable_element`. A `release`
> `dependable_element` rejects `development` units, architectural designs, unit designs and safety analyses. Switch back
> to `"release"` before certification.

---

## Requirement Allocation

- **`CompReq`** → `component(requirements = [...])` (one component per file).
- **`FeatReq`** → `dependable_element(requirements = [...])`.

Traceability from a feature requirement down to implementing components runs through the
`FeatReq → CompReq → component` chain. See **score-requirements** for details.

---

## Conventions

- Diagram names must **match the Bazel target name** — `bazel_component` compares
  case-insensitively, but every other validator is case-sensitive, so keep them identical.
- Model down to the `unit` level in the static diagram; every implemented unit must appear (and no
  extra ones — missing *and* extra elements both fail).
- Sequence diagrams are validated: unit participant names must equal the component-diagram unit
  names (actors and `<<external>>` participants are exempt), and every call between two elements must correspond to an interface connection (and be declared in
  the internal API). Keep them at the unit-interaction level.
- Unit-design class diagrams are validated against the C++ implementation — the design is the
  contract (implementation-only members are allowed, design-only members are not).
- Prefer `.svg` over `.png` for diagrams checked into git (text-based, diffs cleanly).

---

## References

- [`examples/seooc/`](../../../bazel/rules/rules_score/examples/seooc) — complete working SEooC (`BUILD`, `design/`, `unit_1/`)
- [`examples/minimal/`](../../../bazel/rules/rules_score/examples/minimal) — smallest end-to-end SEooC in one BUILD file
- [Validator specifications](https://eclipse-score.github.io/tooling/latest/development/validator_specs.html) — normative rules
- [Architecture guide](https://eclipse-score.github.io/tooling/latest/user_guide/architectural_design.html)
- [Getting started](https://eclipse-score.github.io/tooling/latest/getting_started/general.html)
- [PlantUML](https://plantuml.com/) — diagram notation
