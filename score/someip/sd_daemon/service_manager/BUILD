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

# lg-someip's ServiceManager and SD message types, see //third_party/lg_someip.
cc_library(
    name = "lg_someip",
    hdrs = ["lg_someip_system_headers.h"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    visibility = ["//score/someip/sd_daemon:__subpackages__"],
    deps = ["@lg_someip//:daemon_core"],
)

cc_library(
    name = "i_service_manager",
    hdrs = ["i_service_manager.h"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    visibility = ["//score/someip/sd_daemon:__subpackages__"],
    deps = [":lg_someip"],
)

cc_library(
    name = "service_manager_mock",
    testonly = True,
    hdrs = ["service_manager_mock.h"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    visibility = ["//score/someip/sd_daemon:__subpackages__"],
    deps = [
        ":i_service_manager",
        "@googletest//:gtest",
    ],
)

cc_library(
    name = "service_manager_adapter",
    srcs = ["service_manager_adapter.cpp"],
    hdrs = ["service_manager_adapter.h"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    visibility = ["//score/someip/sd_daemon:__subpackages__"],
    deps = [
        ":i_service_manager",
        ":lg_someip",
    ],
)

cc_unit_test(
    name = "service_manager_adapter_test",
    srcs = ["service_manager_adapter_test.cpp"],
    data = ["//score/someip/sd_daemon/testing:sd_daemon_test_config.json"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    visibility = ["//score/someip/sd_daemon:__subpackages__"],
    deps = [
        ":service_manager_adapter",
        "//score/someip/sd_daemon/testing:fake_service_router",
    ],
)

unit(
    name = "service_manager_unit",
    design_name = "ServiceManager",
    maturity = "development",
    # lg-someip's ServiceManager is the SOME/IP-SD state machine of this unit.
    scope = [
        "//score/someip/sd_daemon/service_manager:__subpackages__",
        "@lg_someip//:__pkg__",
    ],
    target_compatible_with = ["@platforms//os:linux"],
    test_specs = [],
    tests = [":service_manager_adapter_test_linux"],
    unit_design = ["//score/someip/sd_daemon/service_manager/dependability:service_manager_unit_design"],
    visibility = ["//score/someip/sd_daemon:__pkg__"],
    implementation = [":service_manager_adapter"],
)
