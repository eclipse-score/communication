# *******************************************************************************
# Copyright (c) 2026 Contributors to the Eclipse Foundation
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

load("@rules_python//python:defs.bzl", "py_binary", "py_library", "py_test")

py_library(
    name = "dependable_targets",
    srcs = ["dependable_targets.py"],
)

py_binary(
    name = "codeql_lint",
    srcs = ["codeql_lint.py"],
    args = [
        "--codeql_path=$(rootpath @codeql_bundle//:codeql_cli)",
        "--config_path=$(rootpath :config)",
        "--analysis_report_path=$(rootpath @codeql_coding_standards//:analysis_report)",
        "--guideline_recategorize_path=$(rootpath @codeql_coding_standards//:guideline_recategorize)",
    ],
    data = [
        ":config",
        "@codeql_bundle//:codeql_cli",
        "@codeql_coding_standards//:analysis_report",
        "@codeql_coding_standards//:guideline_recategorize",
        "@codeql_coding_standards//:process_coding_standards_config",
        "@codeql_coding_standards_compiled//:pack",
    ],
    imports = ["."],
    main = "codeql_lint.py",
    tags = ["local"],
    target_compatible_with = ["@platforms//os:linux"],
    deps = [
        ":dependable_targets",
        "@rules_python//python/runfiles",
    ],
)

py_test(
    name = "dependable_targets_test",
    srcs = ["dependable_targets_test.py"],
    imports = ["."],
    main = "dependable_targets_test.py",
    deps = [":dependable_targets"],
)

filegroup(
    name = "config",
    srcs = ["config.yaml"],
)
