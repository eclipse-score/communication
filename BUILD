# *******************************************************************************
# Copyright (c) 2024 Contributors to the Eclipse Foundation
#
# See the NOTICE file(s) distributed with this work for additional
# information regarding copyright ownership.
#
# This program and the accompanying materials are made available under the
# terms of the Apache License Version 2.0 which is available at
# https://www.apache.org/licenses/LICENSE-2.0
#
# SPDX-License-Identifier: Apache-2.0
# *******************************************************************************

load("@aspect_rules_lint//format:defs.bzl", "format_multirun", "format_test")
load("@rules_python//python:pip.bzl", "compile_pip_requirements")
load("@rules_python//sphinxdocs:sphinx_docs_library.bzl", "sphinx_docs_library")
load("@rules_shell//shell:sh_binary.bzl", "sh_binary")
load("@score_tooling//cr_checker:cr_checker.bzl", "copyright_checker")
load("@score_tooling//skills_sync:sync_skills.bzl", "sync_skills")
load("//tools/lint:linters.bzl", "use_clang_tidy_targets", "use_ruff_targets")

exports_files(["MODULE.bazel"])

sync_skills()

# Kept in the root package (rather than a .github/BUILD file) so that this
# package doesn't become its own Bazel package: a BUILD file under .github
# would create a package boundary there, causing the sync_skills.check
# glob(".github/skills/score-*/**") above to silently stop matching any
# files and always report the score_tooling skills as missing.
filegroup(
    name = "review_checklists_config",
    srcs = [".github/review_checklists.yml"],
    visibility = ["//tools/review-checklists:__subpackages__"],
)

sphinx_docs_library(
    name = "contributing_md",
    srcs = ["CONTRIBUTING.md"],
    visibility = ["//docs/sphinx:__pkg__"],
)

compile_pip_requirements(
    name = "pip_requirements",
    src = "requirements.in",
    data = [
        "//quality/integration_testing:pip_requirements",
    ],
    exec_compatible_with = ["@platforms//os:linux"],
    requirements_txt = "requirements_lock.txt",
    target_compatible_with = ["@platforms//os:linux"],
)

copyright_checker(
    name = "copyright",
    srcs = [
        ".github",
        "BUILD",
        "MODULE.bazel",
        "quality",
        "score",
        "third_party",
        "tools",
    ],
    config = "@score_tooling//cr_checker/resources:config",
    template = "@score_tooling//cr_checker/resources:templates",
    visibility = ["//:__pkg__"],
)

exports_files([
    ".bazelrc",
    ".clang-tidy",
    ".ruff.toml",
])

format_multirun(
    name = "format",
    cc = "@clang_format//:executable",
    python = "@aspect_rules_lint//lint:ruff_bin",
    rust = "//tools/lint:rustfmt_with_config",
    starlark = "@buildifier_prebuilt//:buildifier",
    target_compatible_with = ["@platforms//os:linux"],
    yaml = "@multitool//tools/yamlfmt",
)

format_test(
    name = "format_test",
    cc = "@clang_format//:executable",
    no_sandbox = True,
    python = "@aspect_rules_lint//lint:ruff_bin",
    rust = "//tools/lint:rustfmt_with_config",
    starlark = "@buildifier_prebuilt//:buildifier",
    tags = ["no-flaky-test-detection"],
    target_compatible_with = ["@platforms//os:linux"],
    workspace = "//:LICENSE",
    yaml = "@multitool//tools/yamlfmt",
)

use_clang_tidy_targets()

use_ruff_targets()

sh_binary(
    name = "clang-tidy.fix",
    srcs = [":clang-tidy.fix_script"],
    target_compatible_with = ["@platforms//os:linux"],
)

sh_binary(
    name = "clang-tidy.check",
    srcs = [":clang-tidy.check_script"],
    target_compatible_with = ["@platforms//os:linux"],
)

sh_binary(
    name = "ruff.fix",
    srcs = [":ruff.fix_script"],
    target_compatible_with = ["@platforms//os:linux"],
)

sh_binary(
    name = "ruff.check",
    srcs = [":ruff.check_script"],
    target_compatible_with = ["@platforms//os:linux"],
)

# Public entry point for all C++ unit tests.
test_suite(
    name = "qualification_tests",
    tests = [
        "//score/memory/shared:cpp_tests",
        "//score/memory/shared/flock:cpp_tests",
        "//score/memory/shared/sealedshm/sealedshm_wrapper:cpp_tests",
        "//score/memory/shared/test/test_offset_ptr:cpp_tests",
        "//score/memory/shared/test/test_offset_ref:cpp_tests",
        "//score/memory/shared/typedshm/typedshm_wrapper:cpp_tests",
        "//score/message_passing:cpp_tests",
        "//score/message_passing/log:cpp_tests",
        "//score/message_passing/non_allocating_future:cpp_tests",
        "//score/mw/com:cpp_tests",
        "//score/mw/com/doc/tutorial/chapter_12:cpp_tests",
        "//score/mw/com/gateway/gateway_application:cpp_tests",
        "//score/mw/com/gateway/gateway_application/configuration:cpp_tests",
        "//score/mw/com/gateway/transport_layer:cpp_tests",
        "//score/mw/com/gateway/transport_layer/qemu:cpp_tests",
        "//score/mw/com/gateway/transport_layer/qemu/configuration:cpp_tests",
        "//score/mw/com/gateway/transport_layer/qemu/ivshmem:cpp_tests",
        "//score/mw/com/gateway/transport_layer/sample:cpp_tests",
        "//score/mw/com/gateway/transport_layer/sample/configuration:cpp_tests",
        "//score/mw/com/gateway/transport_layer/sample/messages:cpp_tests",
        "//score/mw/com/impl:cpp_tests",
        "//score/mw/com/impl/bindings/lola:cpp_tests",
        "//score/mw/com/impl/bindings/lola/messaging:cpp_tests",
        "//score/mw/com/impl/bindings/lola/methods:cpp_tests",
        "//score/mw/com/impl/bindings/lola/service_discovery:cpp_tests",
        "//score/mw/com/impl/bindings/lola/service_discovery/client:cpp_tests",
        "//score/mw/com/impl/bindings/lola/test:cpp_tests",
        "//score/mw/com/impl/bindings/lola/tracing:cpp_tests",
        "//score/mw/com/impl/bindings/someip/serialization/strategy:cpp_tests",
        "//score/mw/com/impl/bindings/someip/test:cpp_tests",
        "//score/mw/com/impl/configuration:cpp_tests",
        "//score/mw/com/impl/e2e/test:cpp_tests",
        "//score/mw/com/impl/methods:cpp_tests",
        "//score/mw/com/impl/mocking:cpp_tests",
        "//score/mw/com/impl/plumbing:cpp_tests",
        "//score/mw/com/impl/test/methods/semi_dynamic_methods:cpp_tests",
        "//score/mw/com/impl/tracing:cpp_tests",
        "//score/mw/com/impl/tracing/configuration:cpp_tests",
        "//score/mw/com/impl/tracing/test:cpp_tests",
        "//score/mw/com/impl/util/test:cpp_tests",
        "//score/mw/com/mocking:cpp_tests",
        "//score/mw/com/performance_benchmarks/macro_benchmark:cpp_tests",
        "//score/mw/com/test/api:cpp_tests",
        "//score/mw/com/test/common_test_resources:cpp_tests",
        "//score/mw/service:cpp_tests",
        "//score/mw/service/backend/common:cpp_tests",
        "//score/mw/service/backend/common/test:cpp_tests",
        "//score/mw/service/backend/mw_com:cpp_tests",
        "//score/mw/service/details:cpp_tests",
        "//score/mw/service/utils/shared_optional_proxy_holder:cpp_tests",
        "//score/someip/routing_control_protocol:cpp_tests",
        "//score/someip/routing_module/routing_manager:cpp_tests",
    ],
    visibility = ["//visibility:public"],
)
