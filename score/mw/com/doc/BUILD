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

load("@rules_python//python:defs.bzl", "py_test")
load("@rules_python//sphinxdocs:sphinx_docs_library.bzl", "sphinx_docs_library")

sphinx_docs_library(
    name = "architecture_overview_md",
    srcs = ["architecture_overview.md"],
    prefix = "score/mw/com/doc/",
    visibility = ["//docs/sphinx:__pkg__"],
)

# Sphinx linkcheck handles external URLs. This test separately validates every
# relative Markdown link against the checkout because source-code files are not
# staged into the Sphinx source tree.
py_test(
    name = "architecture_local_links_test",
    size = "small",
    srcs = ["check_architecture_links.py"],
    data = ["architecture_overview.md"],
)

py_test(
    name = "architecture_linkcheck_test",
    size = "medium",
    srcs = ["architecture_linkcheck_test.py"],
    data = [
        "architecture_overview.md",
        "//bazel/toolchains/sphinx:template/conf.template.py",
    ],
    target_compatible_with = ["@platforms//os:linux"],
    deps = [
        "@score_communication_pip//breathe:pkg",
        "@score_communication_pip//myst_parser:pkg",
        "@score_communication_pip//pydata_sphinx_theme:pkg",
        "@score_communication_pip//sphinx:pkg",
        "@score_communication_pip//sphinx_design:pkg",
        "@score_communication_pip//sphinx_needs:pkg",
        "@score_communication_pip//sphinxcontrib_plantuml:pkg",
        "@score_tooling//bazel/rules/rules_score:sphinx_conf_helpers",
        "@score_tooling//bazel/rules/rules_score:sphinx_module_ext",
        "@score_tooling//plantuml/sphinx/clickable_plantuml",
        "@trlc//tools/sphinx/extensions/trlc",
    ],
)
