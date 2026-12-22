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

load("@rules_python//python:defs.bzl", "py_binary", "py_test")

py_binary(
    name = "verify_integrated",
    srcs = ["verify_integrated.py"],
    main = "verify_integrated.py",
)

py_test(
    name = "verify_integrated_test",
    size = "small",
    srcs = [
        "verify_integrated.py",
        "verify_integrated_test.py",
    ],
    imports = ["."],
    main = "verify_integrated_test.py",
)

py_binary(
    name = "smoke_test",
    srcs = ["smoke_test.py"],
    data = [
        "index.rst",
        "//bazel/toolchains/sphinx:template/conf.template.py",
    ],
    main = "smoke_test.py",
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
