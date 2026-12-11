# *******************************************************************************
# Copyright (c) 2025 Contributors to the Eclipse Foundation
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

load("@score_tooling//bazel/rules/rules_score:rules_score.bzl", "component", "unit")

component(
    name = "sd_control",
    components = [":sd_control_protocol"],
    design_name = "SDControl",
    requirements = [],
    target_compatible_with = ["@platforms//os:linux"],
    tests = [],
    visibility = ["//score/someip/dependability:__pkg__"],
)

unit(
    name = "sd_control_protocol",
    design_name = "SDControlProtocol",
    maturity = "development",
    scope = [],
    test_specs = [],
    tests = [],
    unit_design = [],
    visibility = ["//score/someip/dependability:__subpackages__"],
    implementation = [],
)

cc_library(
    name = "someip",
    visibility = ["//visibility:public"],
    deps = [
        "//score/someip/routing_control_protocol",
        "//score/someip/routing_module:platform_routing_module",
        "//score/someip/sd_daemon:someip_sd_daemon",
    ],
)
