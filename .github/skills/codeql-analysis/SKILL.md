---
name: codeql-analysis
description: Run, reproduce, and debug the repository's CodeQL/MISRA static analysis. Explains the hermetic pipeline, how to reproduce CI locally, how to diagnose finding-count divergence, and how to analyze against an out-of-tree (mainline/dev) codeql-coding-standards checkout without re-extracting.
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

# CodeQL / MISRA Analysis Skill

## Purpose
Everything needed to work on `//quality/static_analysis:codeql_lint` without re-discovering
the pitfalls. Use it when:
- local and CI finding counts disagree ("hermeticity leak?"),
- you need to reproduce CI numbers locally,
- you want to test query changes from an out-of-tree `codeql-coding-standards`
  checkout (e.g. verifying upstream false-positive fixes before they are released),
- you are bumping the CodeQL bundle or the coding-standards pack version.

## The pipeline in one picture
`bazel run //quality/static_analysis:codeql_lint -- --target //score/message_passing //score/mw/com`

The shared `score_tools` analyzer does two phases (see `--phase create-database|analyze-database|all`):

1. **create-database** — `codeql database init --begin-tracing`, then a **traced**
   `bazel build --config=codeql --stamp --action_env=CODEQL_SEED_FORCE_RECOMPILE=<timestamp>`,
   then `codeql database finalize`. The seed is a fresh timestamp each run and lands in every
   `CppCompile` action's environment, so `--nouse_action_cache` + the seed force a full
   recompile-and-trace every time (no TU is skipped).
2. **analyze-database** — runs the **vendored pre-compiled** MISRA pack
   (`@score_tools` pins the pack, referenced as `<name>@<version>:codeql-suites/misra-cpp-default.qls`
   via `--search-path`). `--query-spec` overrides this to run a single query from the
   vendored **source** pack.

CI (`.github/workflows/_codeql.yml`, invoked by `nightly_quality.yml`, cron `0 0 * * *`) runs
this command for the **Linux** config, and — automatically, whenever the `SCORE_QNX_LICENSE`
secret is provided — a second time for the **QNX** config (`--build-config qnx`), then
deduplicates on SARIF into a single union (Recipe C). For a single-config run the command is
**identical** to the local one, so any local-vs-CI difference in the Linux number is NOT in
the command.

## Pins and extraction
`MODULE.bazel` pins `score_tools` to a commit on its `main` branch. That
commit pins the CodeQL bundle and the coding-standards sources and
precompiled packs together. Update the shared tool pin to update them.

The pinned CodeQL CLI (2.25.6) is newer than the 2.23.9 that coding-standards
2.63.0 lists as supported: `score_tools` needs it to extract current Clang system
headers. The database integrity report therefore states "unsupported CodeQL
version"; finding counts can change with a CLI update alone.

The analyzer checks the extracted compilations against Bazel build events and
fails if a successful C/C++ compile is missing or its extraction aborted.
Check `<output-dir>/analysis_reports/<analysis-name>.extraction.json` for the
compilers and any missing compilations, and the database integrity report for
extraction errors. It checks files, not each different compilation of a file.

The temporary database is placed in Bazel's output base. To reuse a database,
pass `--database /var/tmp/codeql_databases/<name>`; the analyzer makes it
writable inside the sandbox. Do not place the database under `/tmp`, which Bazel
can mount separately in the sandbox.

### Reuse the database; it is independent of the query pack
Extraction (the 5–6 min traced build) does not depend on which queries you run. Build the DB
**once**, then analyze it many times with different packs. `--phase all` builds the DB in a
`TemporaryDirectory` and deletes it — use `--phase create-database --database ...` to keep it.

### Diagnosing local-vs-CI divergence: check the published number's provenance FIRST
CI publishes its results to GitHub Pages (no auth needed):
`https://eclipse-score.github.io/communication/latest/quality/codeql_findings.sarif` (full SARIF) and
`.../latest/quality/index.html` (dashboard KPI + "Generated: <UTC>").
The published number comes from the **last successful nightly**, which built whatever commit was
HEAD at cron time — often **stale** relative to your working tree. Confirm with:
```bash
gh run list --workflow=nightly_quality.yml --limit 5           # unauth OK on public repo
gh run view <run_id> --json headSha,createdAt,event
git merge-base --is-ancestor <pipeline-fix-commit> <run_headSha> && echo present || echo STALE
```
A pipeline/bundle change merged **after** the last nightly means the dashboard reflects the OLD
pipeline. This is the usual explanation for "CI has 5000+, local has 2700" — not a hermeticity leak.

### Rule fingerprint tells you what kind of change happened
When comparing two result sets, split by rule ID (`grep -oE '(RULE|DIR)-[0-9]+-[0-9]+-[0-9]+'`):
- **Syntactic/AST rules identical, control-flow rules diverge** (RULE-0-0-1 unreachable
  statements, RULE-0-1-1, RULE-0-0-2, RULE-15-0-1) can point to a bundle or query-pack change.
- Compiler and toolchain changes can alter the code extracted and its findings.

## Recipe A — Reproduce CI locally / get a trustworthy count
```bash
cd <repo>
bazel run //quality/static_analysis:codeql_lint -- \
  --output-dir /tmp/codeql-results --analysis-name codeql-nightly \
  --target //score/message_passing //score/mw/com
# codeql_lint only produces SARIF. Dedupe (even for a single input) via the
# pinned Sarif.Multitool CLI directly (no custom wrapper script):
bazel run @sarif_multitool//:sarif_multitool_cli -- \
  merge /tmp/codeql-results/codeql-nightly.sarif --merge-empty-logs \
  --output-file /tmp/codeql-results/codeql-nightly-final.sarif
jq '[.runs[].results[]] | length' /tmp/codeql-results/codeql-nightly-final.sarif
```
Compare against the
**provenance-checked** CI SARIF from GitHub Pages, not a remembered figure.

## Recipe B — Test an out-of-tree codeql-coding-standards checkout (mainline / dev)
Use this to verify upstream query fixes (e.g. false-positive reductions) before they are pinned.
Assume the checkout is at `$CS` (e.g. `/home/jan/00_workspace/codeql-coding-standards`).

**B0. Compatibility:** check `$CS/supported_codeql_configs.json` `codeql_cli` against the CLI
version that `score_tools` pins (`codeql_bundle` in its `MODULE.bazel`). If they differ, pin a
`score_tools` commit with a matching CLI or check out a compatible `$CS` branch.

**B1. Build one database:**
```bash
bazel run //quality/static_analysis:codeql_lint -- \
  --phase create-database --database /var/tmp/codeql_databases/db_fresh \
  --target //score/message_passing //score/mw/com
```

**B2. CRITICAL — stop the cached release pack from shadowing your checkout.**
`~/.codeql/packages/codeql/misra-cpp-coding-standards/<ver>` (populated from a prior release-pack
run) has the SAME pack name as the checkout. `--additional-packs=$CS` does **not** override it, and
CodeQL prefers the stable cached version over the checkout's `x.y.z-dev` prerelease — so you
silently re-run the OLD queries and see NO difference. Hide it:
```bash
mv ~/.codeql/packages/codeql/misra-cpp-coding-standards/<ver>{,.hidden}
```
(Leave `advanced-security/qtil` in the cache — the checkout needs it. `codeql/cpp-all` comes from
the bundle, `common-cpp-coding-standards` from the checkout.)

**B3. Analyze against the checkout — always with `--rerun`** (bypasses cached query *results*,
which are keyed independently of which pack you pass):
```bash
# The real CLI binary is <output_base>/external/*codeql_bundle*/codeql/codeql :
CQ=$(find "$(bazel info output_base)/external" -maxdepth 3 -path '*codeql_bundle*/codeql/codeql' -type f | head -1)
"$CQ" database analyze -j=0 --rerun /var/tmp/codeql_databases/db_fresh \
  "$CS/cpp/misra/src/codeql-suites/misra-cpp-default.qls" \
  --additional-packs="$CS" \
  --format=csv --output=/tmp/mainline.csv
```
First run compiles the queries from source (~40 min, cached afterward in `~/.codeql/compile-cache`);
reruns are ~2 min.

**B4. Baseline on the SAME DB** and diff by rule:
```bash
bazel run //quality/static_analysis:codeql_lint -- \
  --phase analyze-database --database /var/tmp/codeql_databases/db_fresh \
  --output-dir /tmp/relpack --analysis-name rel \
  --target //score/message_passing //score/mw/com
# codeql_lint only emits SARIF; dedupe (even for a single input) via the pinned
# Sarif.Multitool CLI directly (no custom wrapper script), then compare rule
# counts on the SARIF documents directly with jq (no CSV involved):
bazel run @sarif_multitool//:sarif_multitool_cli -- \
  merge /tmp/relpack/rel.sarif --merge-empty-logs \
  --output-file /tmp/relpack/rel-merged.sarif
jq -r '.runs[].results[] | (.ruleId // .rule.id)' /tmp/relpack/rel-merged.sarif \
  | sort | uniq -c > /tmp/relpack/rel.rules
grep -oE '(RULE|DIR)-[0-9]+-[0-9]+-[0-9]+' /tmp/mainline.csv \
  | sort | uniq -c > /tmp/mainline.csv.rules
join -1 2 -2 2 -a1 -a2 -e0 -o '0,1.1,2.1' \
  <(sort -k2 /tmp/relpack/rel.rules) <(sort -k2 /tmp/mainline.csv.rules) \
  | awk '$2!=$3{printf "%-14s rel=%-5s mainline=%-5s (%+d)\n",$1,$2,$3,$3-$2}'
```

**B5. Restore the cache** when finished:
```bash
mv ~/.codeql/packages/codeql/misra-cpp-coding-standards/<ver>{.hidden,}
```

## Recipe C — Analyze the QNX build and deduplicate against Linux
The nightly runs the analysis for two Bazel configs: the default **Linux** build and
`--config=qnx` (QCC toolchain, QNX SDP headers, QNX platform). They compile the **same** TUs, so
most MISRA findings are identical; only platform-gated code (`#ifdef __QNX__`, QNX headers,
QCC-deduced types) differs. We report a single **deduplicated union** (no separate QNX-only delta
is published). In CI (`_codeql.yml`) Linux and QNX each run as their own job on their own runner in
parallel (both gated only on a tiny `determine-qnx` job that resolves secret availability); a final
`merge` job waits on both and does the SARIF merge step below.

**C0. Prerequisites** (same as any QNX build): a qnx.com account, an assigned QNX 8 license under
`/opt/score_qnx/license/licenses`, and `~/.netrc` credentials (see the QNX section in `//.bazelrc`).
The analyzer runs `bazel build` with the ambient environment, so the QNX credential helper
picks up `SCORE_QNX_USER` / `SCORE_QNX_PASSWORD` if exported (that is how CI passes them).

**C1. Build + analyze each config into a distinct output dir.** Each run
produces SARIF (no CSV):
```bash
# Linux (unchanged)
bazel run //quality/static_analysis:codeql_lint -- \
  --output-dir /tmp/codeql-results/linux --analysis-name codeql-nightly \
  --target //score/message_passing //score/mw/com
# QNX: layer --config=qnx onto the traced build via --build-config (repeatable)
bazel run //quality/static_analysis:codeql_lint -- \
  --build-config qnx \
  --output-dir /tmp/codeql-results/qnx --analysis-name codeql-nightly \
  --target //score/message_passing //score/mw/com
```
`--build-config qnx` ⇒ `bazel build --config=codeql --config=qnx`. The configs layer additively:
QCC matches the QNX platform, and the base `codeql` config's llvm-linux toolchain simply is not
selected for QNX-platform targets. If a real flag conflict ever appears, split the shared hermetic
flags in `static_analysis.bazelrc` into a `codeql_common` base and add a dedicated `codeql_qnx`.

**Check the QNX extraction report and database integrity report** before trusting counts.

**C2. Merge / deduplicate on SARIF — invoked directly** (no custom wrapper script):
```bash
bazel run @sarif_multitool//:sarif_multitool_cli -- \
  merge /tmp/codeql-results/linux/codeql-nightly.sarif \
        /tmp/codeql-results/qnx/codeql-nightly.sarif \
  --merge-empty-logs \
  --output-file /tmp/codeql-results/codeql-nightly.sarif
```
All deduplication happens on the two SARIF documents via `Sarif.Multitool merge` (the
same tool used by `merge_sarif_reports`/action.yml for rules_lint — no hand-rolled dedup key); the
binary is a pinned, sha256-verified Bazel dependency (`@sarif_multitool` in `MODULE.bazel`, fetched by
URL, not via `npx`/npm at runtime, so no network access is needed). The
resulting union SARIF is published as-is and consumed directly by the quality dashboard
(`quality/dashboard/generate_dashboard.py`), the same way clang-tidy/clippy SARIF already is —
no CSV is ever generated. Writes a single `codeql-nightly.sarif` — the deduplicated union
(linux ∪ qnx); every distinct finding across both configs exactly once. Invariant to
sanity-check: `union <= linux + qnx` (equality only if there is no overlap). CI uploads the
union under Code Scanning category `codeql-nightly`; the union SARIF feeds the dashboard KPI
(there is no QNX-only delta category, artifact, or dashboard column anymore).

## Gotcha checklist
- A failed extraction check lists missing or aborted compilations in the JSON report.
- Checkout query changes have no effect: check cached-pack shadowing and `--rerun` (§B2–B3).
- A CI count differs: check the published run's `headSha`, tool versions and platform.
