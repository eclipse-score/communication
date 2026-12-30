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
    name = "sd_control_protocol",
    srcs = ["sd_control_protocol.cpp"],
    hdrs = ["sd_control_protocol.h"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    visibility = [
        "//score/mw/com/impl/bindings/someip/test:__pkg__",
        "//score/someip:__subpackages__",
    ],
    deps = [
        "//score/someip/little_endian",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_unit_test(
    name = "sd_control_protocol_test",
    srcs = ["sd_control_protocol_test.cpp"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    visibility = ["//score/someip:__subpackages__"],
    deps = [":sd_control_protocol"],
)

unit(
    name = "sd_control_codec",
    design_name = "SDControlCodec",
    maturity = "development",
    scope = ["//score/someip/sd_control_protocol:__subpackages__"],
    target_compatible_with = ["@platforms//os:linux"],
    test_specs = [],
    tests = [":sd_control_protocol_test_linux"],
    unit_design = ["//score/someip/sd_control_protocol/dependability:sd_control_codec_unit_design"],
    visibility = ["//score/someip/dependability:__subpackages__"],
    implementation = [":sd_control_protocol"],
)

component(
    name = "sd_control",
    components = [":sd_control_codec"],
    design_name = "SDControlProtocol",
    requirements = [
        "//score/someip/sd_control_protocol/requirements/component_requirements:component_requirements",
        "//score/someip/dependability/requirements/feature_requirements:feature_requirements_sd_client",
        "//score/someip/dependability/requirements/feature_requirements:feature_requirements_sd_daemon",
    ],
    tags = ["manual"],
    target_compatible_with = ["@platforms//os:linux"],
    test_case_coverage_lock = "test_case_coverage.lock.yaml",
    tests = [],
    visibility = ["//score/someip/dependability:__pkg__"],
)
