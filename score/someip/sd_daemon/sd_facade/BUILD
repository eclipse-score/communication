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
    name = "sd_facade",
    srcs = ["sd_facade.cpp"],
    hdrs = ["sd_facade.h"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    visibility = ["//score/someip/sd_daemon:__subpackages__"],
    deps = [
        "//score/message_passing",
        "//score/someip/sd_control_protocol",
        "//score/someip/sd_daemon/sd_only_router:i_message_loop",
        "//score/someip/sd_daemon/service_manager:i_service_manager",
        "//score/someip/sd_daemon/service_manager:lg_someip",
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/mw/log",
        "@score_baselibs//score/os:errno",
    ],
)

cc_unit_test(
    name = "sd_facade_test",
    srcs = ["sd_facade_test.cpp"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    visibility = ["//score/someip/sd_daemon:__subpackages__"],
    deps = [
        ":sd_facade",
        "//score/message_passing:mock",
        "//score/someip/sd_daemon/service_manager:service_manager_mock",
    ],
)

unit(
    name = "sd_facade_unit",
    design_name = "SDFacade",
    maturity = "development",
    scope = ["//score/someip/sd_daemon/sd_facade:__subpackages__"],
    target_compatible_with = ["@platforms//os:linux"],
    test_specs = [],
    tests = [":sd_facade_test_linux"],
    unit_design = ["//score/someip/sd_daemon/sd_facade/dependability:sd_facade_unit_design"],
    visibility = ["//score/someip/sd_daemon:__pkg__"],
    implementation = [":sd_facade"],
)
