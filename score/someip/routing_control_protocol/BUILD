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
    name = "wire_format",
    hdrs = ["wire_format.h"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    visibility = ["//visibility:private"],
)

cc_library(
    name = "routing_control_protocol",
    srcs = ["routing_control_protocol.cpp"],
    hdrs = ["routing_control_protocol.h"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    visibility = [
        "//score/someip:__pkg__",
        "//score/someip:__subpackages__",
    ],
    deps = [
        ":wire_format",
        "//score/someip/little_endian",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_unit_test(
    name = "routing_control_protocol_test",
    srcs = ["routing_control_protocol_test.cpp"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    visibility = ["//score/someip:__subpackages__"],
    deps = [
        ":routing_control_protocol",
        ":wire_format",
    ],
)

unit(
    name = "routing_control_codec",
    design_name = "RoutingControlCodec",
    maturity = "development",
    scope = ["//score/someip/routing_control_protocol:__subpackages__"],
    target_compatible_with = ["@platforms//os:linux"],
    test_specs = [],
    tests = [":routing_control_protocol_test_linux"],
    unit_design = ["//score/someip/routing_control_protocol/dependability:routing_control_codec_unit_design"],
    visibility = ["//score/someip/dependability:__subpackages__"],
    implementation = [":routing_control_protocol"],
)

component(
    name = "routing_control",
    components = [":routing_control_codec"],
    design_name = "RoutingControlProtocol",
    requirements = [
        "//score/someip/routing_control_protocol/requirements/component_requirements:component_requirements",
        "//score/someip/dependability/requirements/feature_requirements:feature_requirements_routing_module",
    ],
    tags = ["manual"],
    target_compatible_with = ["@platforms//os:linux"],
    test_case_coverage_lock = "test_case_coverage.lock.yaml",
    tests = [],
    visibility = ["//score/someip/dependability:__pkg__"],
)
