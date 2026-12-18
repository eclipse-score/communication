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

load("@rules_cc//cc:defs.bzl", "cc_library")
load("@score_tooling//bazel/rules/rules_score:rules_score.bzl", "component", "unit")
load("//quality/unit_testing:unit_testing.bzl", "cc_unit_test")
load("//score/someip/flags:flags.bzl", "SOMEIP_DAEMON_ENABLED_ONLY")

cc_library(
    name = "sd_client",
    srcs = ["sd_client.cpp"],
    hdrs = ["sd_client.h"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    visibility = [
        "//score/mw/com/impl/bindings/someip:__pkg__",
        "//score/mw/com/impl/bindings/someip/test:__pkg__",
    ],
    deps = [
        "//score/message_passing:common_headers",
        "//score/someip/sd_control_protocol",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_unit_test(
    name = "sd_client_test",
    srcs = ["sd_client_test.cpp"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    deps = [
        ":sd_client",
        "//score/message_passing:mock",
        "//score/someip/sd_control_protocol",
        "@googletest//:gtest",
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/os:errno",
    ],
)

unit(
    name = "sd_client_unit",
    design_name = "SdClient",
    maturity = "development",
    scope = ["//score/someip/sd_client:__subpackages__"],
    target_compatible_with = ["@platforms//os:linux"],
    test_specs = [],
    tests = [":sd_client_test_linux"],
    unit_design = [],
    visibility = ["//score/someip/dependability:__subpackages__"],
    implementation = [":sd_client"],
)

component(
    name = "sd_client_component",
    components = [":sd_client_unit"],
    design_name = "SDClient",
    requirements = [
        "//score/someip/sd_client/requirements/component_requirements:component_requirements",
        "//score/someip/dependability/requirements/feature_requirements:feature_requirements_sd_client",
    ],
    tags = ["manual"],
    target_compatible_with = ["@platforms//os:linux"],
    test_case_coverage_lock = "test_case_coverage.lock.yaml",
    tests = [],
    visibility = ["//score/someip/dependability:__pkg__"],
)
