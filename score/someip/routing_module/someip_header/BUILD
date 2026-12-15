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
load("@score_tooling//bazel/rules/rules_score:rules_score.bzl", "unit")
load("//quality/unit_testing:unit_testing.bzl", "cc_unit_test")
load("//score/someip/flags:flags.bzl", "SOMEIP_DAEMON_ENABLED_ONLY")

cc_library(
    name = "someip_message_header",
    srcs = ["someip_message_header.cpp"],
    hdrs = ["someip_message_header.h"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    visibility = ["//score/someip/routing_module:__subpackages__"],
    deps = ["@score_baselibs//score/language/futurecpp"],
)

cc_unit_test(
    name = "someip_message_header_test",
    srcs = ["someip_message_header_test.cpp"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    deps = [":someip_message_header"],
)

unit(
    name = "someip_header_unit",
    design_name = "SomeipHeader",
    maturity = "development",
    scope = ["//score/someip/routing_module/someip_header:__subpackages__"],
    test_specs = [],
    tests = [":someip_message_header_test_linux"],
    unit_design = ["//score/someip/routing_module/someip_header/dependability:someip_header_unit_design"],
    visibility = [
        "//score/someip/dependability:__subpackages__",
        "//score/someip/routing_module:__pkg__",
    ],
    implementation = [":someip_message_header"],
)
