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

load(
    "@score_tooling//bazel/rules/rules_score:rules_score.bzl",
    "component_requirements",
    "dependability_analysis",
    "failure_modes",
    "fault_trees",
    "safety_analysis",
)

failure_modes(
    name = "message_passing_failure_modes",
    srcs = ["failure_modes.trlc"],
    target_compatible_with = ["@platforms//os:linux"],
    deps = [
        "//score/message_passing/dependability/software_architectural_design:message_passing_architectural_design",
    ],
)

fault_trees(
    name = "message_passing_fault_trees",
    srcs = [],
    fta_package = "message_passing_fta",
    target_compatible_with = ["@platforms//os:linux"],
    deps = [":message_passing_failure_modes"],
)

component_requirements(
    name = "message_passing_safety_measures",
    srcs = ["safetymeasures.trlc"],
    target_compatible_with = ["@platforms//os:linux"],
    visibility = ["//score/message_passing/dependability:__pkg__"],
    deps = ["//score/message_passing/dependability/requirements:feature_requirements"],
)

safety_analysis(
    name = "message_passing_safety_analysis",
    assessments = ["assessments.trlc"],
    failure_modes = [":message_passing_failure_modes"],
    fault_trees = ":message_passing_fault_trees",
    maturity = "development",
    safety_measures = [":message_passing_safety_measures"],
    visibility = ["//score/message_passing/dependability:__pkg__"],
)

dependability_analysis(
    name = "message_passing_dependability_analysis",
    arch_design = "//score/message_passing/dependability/software_architectural_design:message_passing_architectural_design",
    safety_analysis = ["//score/message_passing/dependability/safety_analysis:message_passing_safety_analysis"],
    tags = ["manual"],
    visibility = ["//score/message_passing/dependability:__pkg__"],
)
