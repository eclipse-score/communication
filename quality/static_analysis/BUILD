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

load("@score_tools//codeql:defs.bzl", "codeql_analysis")

codeql_analysis(
    name = "codeql_lint",
    build_configs = ["codeql"],
    codescanning_config = ":config",
    coding_standards_config = "quality/static_analysis/coding-standards.yaml",
    # Build target patterns as given, including testonly targets, just as a
    # normal bazel build does. Explicit CI targets remain unchanged.
    include_testonly = True,
    # Targets are supplied by the caller so local invocations can analyze a
    # specific package, while CI selects its two production entry points.
    targets = [],
)

filegroup(
    name = "config",
    srcs = ["config.yaml"],
)
