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
load("@score_tooling//bazel/rules/rules_score:rules_score.bzl", "architectural_design")

architectural_design(
    name = "software_architectural_design",
    dynamic = [
        # "//score/mw/com/dependability/architectural_design/dynamic_design",
    ],
    internal_api = [
        # "//score/mw/com/dependability/architectural_design/static_design/interfaces/internal_interfaces",
    ],
    # maturity = "development",
    package = "mw_com_api",
    public_api = ["static_design/public_api.puml"],
    static = [
        "static_design/overall.puml",
        "static_design/binding_independent.puml",
        "static_design/lola_binding.puml",
        "static_design/mock_binding.puml",
        # "//score/mw/com/dependability/architectural_design/static_design/interfaces/component_interactions",
    ],
    visibility = ["//score/mw/com/dependability:__subpackages__"],
)
