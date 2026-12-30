# S-CORE Communication CI Build Jobs and Pipelines Design

This document describes the design of all jobs running in the S-CORE Communication repository.
In places where the current implementation does not match the design, a ticket to change the implementation is attached.
There shall be no job running in the CI that is not stated in this document.

For each job running in the CI, it shall be possible for a developer to run it locally. It shall be possible to run it
fully or partially by providing specific targets. This ensures efficient use of resources because developers have an easy
way to test jobs in advance.
When a job fails, apart from the relevant logs, it shall clearly state how to reproduce it locally. All jobs must follow
the same mechanism to communicate that, a developer should not get that information in different ways depending on the job.
In all jobs, the command to reproduce should show the fastest way of reproduction. For example, if a target fails to build,
the command line should be such that only builds that target.

## Modifying this standing document

Any change to this document needs to be proposed via pull request, and approved by the codeowners
[by consensus](https://en.wikipedia.org/wiki/Consensus_decision-making).

It is requested to add the motiviation of the change in the pull request description and explain what goals the change is trying to fulfill.

If the change request has not been discussed in advance with any of the codeowners, we encourage to present the change on [Monday's communication sync](https://github.com/orgs/eclipse-score/discussions/112).

## Project goals

Our CI infrastructure is there to support us on fulfilling the project goals. Each CI job should support achieving at least
one of them. Here we list the goals, and we add a shortcut to them to be able to refer to them below. The number or the order
could be random. For the purpose of this design we consider all goals equal.

- SCOM-PG-01: Deliver high quality SW
- SCOM-PG-02: Deliver stable SW
- SCOM-PG-03: Deliver functionally safe SW
- SCOM-PG-04: Use resources efficiently
- SCOM-PG-05: Satisfy all functional requirements
- SCOM-PG-06: Satisfy all none-functional requirements
- SCOM-PG-07: Satisfy our processes and enhancement proposals

## Supported configurations

S-CORE Communication supports multiple architectures, compilers, and operating systems. Some of them are only supported for development and
some are supported for production.
In the CI we do not test all combinations in all pipelines, we try to find a combination that helps us to find most of the issues
without duplication. If we believe that most issues are dected with certain combinations, the rest of combinations might not run in the check and
merge pipeline but only in the nightly pipeline.

Below is the list of supported configurations:

|              | GCC 12.2 + libstdc++ | GCC 15 + libstdc++   | QCC (GCC 12.2) + libc++ | Clang 22 + libc++    |
|--------------|----------------------|----------------------|-------------------------|----------------------|
| x86-64 linux | Only for development | Only for development | NA*                     | Only for development |
| ARM64 linux  | Only for development | Only for development | NA*                     | Only for development |
| x86-64 QNX   | NA*                  | NA*                  | Yes                     | NA*                  |
| ARM64 QNX    | NA*                  | NA*                  | Yes                     | NA*                  |

Note: Configuration marked as "NA" are considered as not applicable because the architecture/compiler/operating system configuration is in general not supported.

And this is the list of bazel `--config=` for the supported configurations:

|              | GCC 12.2 + libstdc++ | GCC 15 + libstdc++                         | QCC (GCC 12.2) + libc++           | Clang 22 + libc++         |
|--------------|----------------------|--------------------------------------------|-----------------------------------|---------------------------|
| x86-64 linux | linux_x64_gcc_12     | (default) / linux_x64_gcc_15 / linux_x64   | NA                                | linux_x64_clang_22 /clang |
| ARM64 linux  | linux_arm64_gcc_12   | linux_arm64_gcc_15 / linux_arm64           | NA                                | linux_arm64_clang_22      |
| x86-64 QNX   | NA                   | NA                                         | qnx_x64_qcc_12 / qnx_x64          | NA                        |
| ARM64 QNX    | NA                   | NA                                         | qnx_arm64_qcc_12 / qnx_arm64 /qnx | NA                        |

Note: Not all configs exist right now, that will be fixed in https://github.com/eclipse-score/communication/issues/792.

## Feature flags

Some experimental features are guarded by Bazel build setting flags (feature flags), e.g. `//score/mw/com/flags:experimental_enable_flatbuffers_configuration`.
Code behind such a flag must be tested in the CI, otherwise it would be merged untested.
Testing every combination of flags would lead to a combinatorial explosion, so the CI only tests two configurations:

- the defaults (no flag set), i.e. all experimental features deactivated
- `--config=activate_all_experimental_features`, which activates all experimental features at once

Rules for feature flags:

- The `build_setting_default` of a feature flag must deactivate the experimental feature.
- Every feature flag must be added to `activate_all_experimental_features` in [`.bazelrc`](./.bazelrc) with the value that activates the feature.
- Every feature flag of [`//score/mw/com/flags`](./score/mw/com/flags/BUILD) and [`//score/someip/flags`](./score/someip/flags/BUILD) must be added to the `no_experimental_features_enabled` `config_setting` in its own package (with the value that deactivates the feature), which matches the defaults in `select()`s. It makes targets that are only valid without those features, e.g. the check of the public API, incompatible otherwise.
- When removing a flag, remove it from `activate_all_experimental_features` and `no_experimental_features_enabled` as well.

Note: The flags of [`//score/mw/com/flags`](./score/mw/com/flags/BUILD) and [`//score/someip/flags`](./score/someip/flags/BUILD) are checked by the respective tests
`//score/mw/com/flags:experimental_flags_test` and `//score/someip/flags:experimental_flags_test`, which run as part of the unit tests. They fail if an `experimental_enable_*` flag
defaults to a value that activates the feature, has no config in [`.bazelrc`](./.bazelrc), is missing in
`activate_all_experimental_features` or `no_experimental_features_enabled` or is still set there after it was removed. Feature flags defined in other
packages are only checked in code review.

The jobs [Build everything and run unit tests (x86-64 linux)](#build-everything-and-run-unit-tests-x86-64-linux) and
[Run C++ unit tests under address, UB, and leak sanitizers (x86-64 linux)](#run-c-unit-tests-under-address-ub-and-leak-sanitizers-x86-64-linux)
are run a second time with `--config=activate_all_experimental_features`, as a matrix entry named `(all experimental features)`.
Each matrix entry runs on its own runner (running both configurations one after the other on one runner exhausts its disk space)
and has its own Bazel disk cache (the name of the disk cache has the suffix `_experimental`). All other jobs only run with the defaults.

The [nightly cache recreation](./.github/workflows/nightly_cache_recreation.yml) fetches the dependencies of both configurations
in one job per workflow, sequentially, so that the repository cache is complete. The disk caches of the two configurations are separate,
so the builds of both configurations are heated concurrently.

A failure can be reproduced locally with e.g. `bazel test --config=activate_all_experimental_features //...`.

## Pipelines

### Check and merge queue

Check and merge are designed to ensure certain quality of the SW before a change request can be merged to the main branch.
Any job in check and merge queue must be robust against flakiness. That is crucial for the developers to gain confidence in the
CI. At the same time, we do not want to have unstable software, however, this is not the task of the check and merge.
Preventing flakiness is achieved with the periodic pipelines.

Additionally, check and merge jobs must be relatively fast, otherwise the feedback cycle becomes too long. For that reason,
no job running on check and merge should take longer than 20 minutes (daily average).

#### Check that PRs to be merged have no merge commits

When creating merge commits, conflicts might arise. If that is the case, and conflicts need to be resolved, it might be
hard to see in a pull request what was change. Because of that, to reduce the chance that unintentional changes are merged,
we forbid merge commits in pull requests.

The check is implemented in the [No merge commits workflow](./.github/workflows/no_merge_commits.yml).
Instead of merging the target branch into the pull request branch, rebase it.

#### Check for exactly one new line at the end of the file

Time and focus is lost in a PR review when files do not have exactly one new line at the end of the file. To save time from everyone
we want this to be enforced in checks and not rely on the reviewers.

Note: Not yet implemented for all file types, it will be done with https://github.com/eclipse-score/communication/issues/801.

#### Markdown formatter and linter

Ensure that the Markdown files are formatted following our decided style.
The goal is not to ensure a specific format but to have consistency in the project.
With a linter, we also want to reduce the possibility of errors and maximize compatibility across different Markdown viewers.

Note: Not yet implemented, it will be done with https://github.com/eclipse-score/communication/issues/786.

#### Formatting and linting of Bazel files

Ensure that all Bazel files (`BUILD`, `*.bzl`, `WORKSPACE`, etc.) are formatted in the same way.
Also, it lints the files to ensure the basic Bazel best practices.

#### Clang format

Ensure that the modified C++ files are formatted following our decided style.
The goal is not to ensure a specific format but to have consistency in the project.

#### Formatting of Python files

Ensure that the modified Python files are formatted following our decided style.
The goal is not to ensure a specific format but to have consistency in the project.

#### Formatting of Rust files

Ensure that the modified Rust files are formatted following our decided style.
The goal is not to ensure a specific format but to have consistency in the project.

#### Build everything and run unit tests (x86-64 linux)

Builds everything and runs all unit tests for all languages (C++, Rust, Python, etc.).

A Bazel unit test target should not take more than 10 seconds to execute. Short time ensures several things:

- that these are really unit tests
- that we do not have big targets with too many unit tests on it
- that the total time for running all unit test is not longer than necessary
- that we have a fast job that developers can run locally to test API breaking changes in common libraries
- that when we run test targets multiple times to detect flakiness, the running times will not explode

To ensure that the job is fast, the targets should be built with the right combination of flags that provides a fast enough
compilation but still keeping a fast enough execution. To ensure that the job is robust, a failing test
will be retried up to 3 times.

This job additionally runs as a separate matrix entry with [all experimental features activated](#feature-flags).

#### Run C++ unit tests under address, UB, and leak sanitizers (x86-64 linux)

Runs all C++ unit tests under address, undefined behavior (UB), and leak sanitizers.
This job additionally runs as a separate matrix entry with [all experimental features activated](#feature-flags).

Each unit test target also has a maximum run time [as the job for unit tests without sanitizers](./CI.md#build-everything-and-run-unit-tests-host)
and the same stability design where a test is rerun 3 times in case of failure.

This job cannot be combined with any of the other sanitizer jobs due to how sanitizers work.
If the tool used for sanitizers is ever changed, this decision could be revisited.

#### Run C++ unit tests under thread sanitizer (x86-64 linux)

Runs all C++ unit tests under thread sanitizer.

Each unit test target also has a maximum run time [as the job for unit tests without sanitizers](./CI.md#build-everything-and-run-unit-tests-host)
and the same stability design where a test is rerun 3 times in case of failure.

This job cannot be combined with any of the other sanitizer jobs due to how sanitizers work.
If the tool used for sanitizers is ever changed, this decision could be revisited.

#### Run integration tests (x86-64 linux)

#### Run integration tests (ARM64 QNX)

Note: Not yet implemented, it will be done with https://github.com/eclipse-score/communication/issues/863.

#### Run integration tests (x86-64 QNX)

Running integration tests on x86-64 QNX in addition to ARM64 QNX reduces the risk that the QNX only code that we have in our codebase, behaves different in an x86-64 architecture compared to an ARM64 architecture.

#### Run SOME/IP functional tests (x86-64 linux, x86-64 QNX)

Runs the SOME/IP functional tests over real UDP against an application that uses the mw::com SOME/IP binding. It supports SCOM-PG-05.
The tests are expected failures until the binding can offer a service, see the [README](./score/someip/test/functional/README.md), which also gives the commands to reproduce a failure.

The QNX job needs the QNX secrets, so it does not run for pull requests from forks.
The Linux tests also run in the unit test and sanitizer jobs with all experimental features, because it is part of `//...`.
The job is implemented in the [SOME/IP functional tests workflow](./.github/workflows/someip_functional_tests.yml).

#### Run all C++ tests with the hardned standard library (libstdc++) (x86-64 linux)

Note: Not yet implemented, it will be done with https://github.com/eclipse-score/communication/issues/788.

#### Run all C++ tests with the hardned standard library (libc++) (x86-64 linux)

Note: Not yet implemented, it will be done with https://github.com/eclipse-score/communication/issues/789.

#### Clang-tidy checks (x86-64 linux)

Runs the [clang-tidy checks](./.clang-tidy) for the host.

#### Clang-tidy checks (ARM64 QNX)

Runs the [clang-tidy checks](./.clang-tidy) for the target.

Note: Not yet implemented, it will be done with https://github.com/eclipse-score/communication/issues/790.

#### Linting for Rust (x86-64 linux)

Runs the [default clippy checks](https://rust-lang.github.io/rust-clippy/master/index.html) for the host.

#### Linting for Python (x86-64 linux)

There are many linters for Python with no clear recommendation.
We chose ruff because it is fast, and it has a good set of default checks.
Runs the [ruff checks](./.ruff.toml) for the host.

#### API checks

Make sure that the publicly visible targets are part of the public API specification.
Also makes sure that we do not break the API (source-code compatibility) accidentally.

#### Build score communication example

Makes sure that S-CORE Communication can be integrated as a module, and that it can work with different versions of Bazel and Bazel modules.

#### Safety sentinel checks

### Periodic 24h (at 00:00 UTC)

#### Job to check for deprecated warnings

Note: Not yet implemented, it will be done with https://github.com/eclipse-score/communication/issues/791.

#### CodeQL checks (x86-64 linux)

#### CodeQL checks (ARM64 QNX)

#### Code coverage (x86-64 linux)

#### Code coverage (x86-64 QNX)

#### Flaky detection by running unit tests

Ensures that our SW is stable by running each unit tests 20 times. If a test fails
at least one time, it is considered a bug and a ticket is created.

The setup of this job is exactly the same as [the one running in check and merge](#build-everything-and-run-unit-tests-x86-64-linux)
but with the addition of the flag `--runs_per_test=20`.

#### Flaky detection by running integration tests

Ensures that our SW is stable by running each unit tests 20 times. If a test fails
at least one time, it is considered a bug and a ticket is created.

The setup of this job is exactly the same as [the one running in check and merge](#run-integration-tests-x86-64-linux)
but with the addition of the flag `--runs_per_test=20`.

#### Generate and deploy documentation

#### Cache recreation

To be able to have fast feedback, all our CI job use Bazel cache. To avoid permanent cache poisoning and cache size exploding, the cache is recreated nightly.
More details can be found in the [cache strategy design document](./.github/cache-strategy.md).

#### Review checklists

Ensures that specific manual actions are performed by the reviewers of a pull request.
Reviewers must acknowledge that they have performed the actions in the checklist before a pull request can be merged.
During merge to the base branch, the acknowledgements are stored in the git history as evidence.
The checklists are defined in the [review checklist configuration document](./.github/review_checklists.yml).

#### PR state labelling

Gives an overview of whose action is required on each open pull request. Every non-draft PR carries exactly one label:

- `state:needs-author`: merge conflicts, failing required check, or changes requested without a later author action (DCO/ECA are required checks).
- `state:needs-maintainer`: awaiting a review or a reaction to new author activity.
- `state:ready-to-merge`: approved, required checks green, no conflicts, review checklists satisfied.

The label is updated on every PR-related event and by an hourly sweep that catches missed events such as check results.
It uses the same two-stage unprivileged trigger / privileged `workflow_run` pattern as the [review checklists](#review-checklists), so that PRs from forks are supported.
Maintainers and contributors use saved searches such as `is:pr is:open label:state:needs-maintainer` as work queues.
The labels are only written once the repository variable `PR_STATE_ENABLED` is `true`; before that, the workflows only log what they would change.
The implementation is in [`tools/pr-state`](./tools/pr-state/README.md).

#### Stale pull requests

Runs daily. PRs labelled `state:needs-author` (and unlabelled ones, e.g. drafts) are marked stale after 14 days without activity and closed 7 days later.
PRs labelled `state:needs-maintainer` are never closed automatically; after 7 days they are labelled `needs-maintainer-overdue` and highlighted in the digest.

#### PR overview digest

Runs on weekdays and updates a single pinned issue listing the `state:needs-maintainer` PRs by age and the `state:needs-author` PRs close to becoming stale.

## Post-mortem analysis and follow-up actions

It is acknowledged that this design is not perfect, and experience will teach us that this design will have to be adapted.
Most changes to this document should be triggered by new requirements or because of a follow-up action from a post-mortem
analysis.

Also remember that the decision of moving a job from a late pipeline to an earlier pipeline should not be made based on
singularities and without considering testing strategies of affected components. For example, some post-mortem might conclude
that an issue could a) have been prevented by moving a job from "nightly" to "check and merge" or b) by creating a unit test. In such
case the latter option shall alway be the preferred one.
