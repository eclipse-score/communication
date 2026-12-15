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
    name = "i_message_loop",
    hdrs = ["i_message_loop.h"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    visibility = ["//score/someip/sd_daemon:__subpackages__"],
)

cc_library(
    name = "i_routing_command_sender",
    hdrs = ["i_routing_command_sender.h"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    visibility = ["//score/someip/sd_daemon:__subpackages__"],
    deps = ["//score/someip/routing_control_protocol"],
)

cc_library(
    name = "routing_command_sender_mock",
    testonly = True,
    hdrs = ["routing_command_sender_mock.h"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    visibility = ["//score/someip/sd_daemon:__subpackages__"],
    deps = [
        ":i_routing_command_sender",
        "@googletest//:gtest",
    ],
)

cc_library(
    name = "routing_control_client",
    srcs = ["routing_control_client.cpp"],
    hdrs = ["routing_control_client.h"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    visibility = ["//score/someip/sd_daemon:__subpackages__"],
    deps = [
        ":i_routing_command_sender",
        "//score/message_passing",
        "//score/someip/routing_control_protocol",
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/mw/log",
    ],
)

cc_library(
    name = "sd_only_router",
    srcs = [
        "reboot_detector.cpp",
        "sd_only_router.cpp",
    ],
    hdrs = [
        "reboot_detector.h",
        "sd_only_router.h",
    ],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    visibility = ["//score/someip/sd_daemon:__subpackages__"],
    deps = [
        ":i_message_loop",
        ":i_routing_command_sender",
        "//score/someip/routing_control_protocol",
        "//score/someip/sd_daemon/service_manager:lg_someip",
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/mw/log",
    ],
)

cc_unit_test(
    name = "sd_only_router_test",
    srcs = ["sd_only_router_test.cpp"],
    data = [
        "//score/someip/sd_daemon/testing:sd_daemon_test_config.json",
        "//score/someip/sd_daemon/testing:sd_daemon_test_config_ipv6.json",
        "//score/someip/sd_daemon/testing:sd_daemon_test_config_many_events.json",
        "//score/someip/sd_daemon/testing:sd_daemon_test_config_unknown_address.json",
    ],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    visibility = ["//score/someip/sd_daemon:__subpackages__"],
    deps = [
        ":routing_command_sender_mock",
        ":sd_only_router",
    ],
)

cc_unit_test(
    name = "reboot_detector_test",
    srcs = ["reboot_detector_test.cpp"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    visibility = ["//score/someip/sd_daemon:__subpackages__"],
    deps = [":sd_only_router"],
)

cc_unit_test(
    name = "routing_control_client_test",
    srcs = ["routing_control_client_test.cpp"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    visibility = ["//score/someip/sd_daemon:__subpackages__"],
    deps = [
        ":routing_control_client",
        "//score/message_passing:mock",
    ],
)

unit(
    name = "sd_only_router_unit",
    design_name = "SDOnlyRouter",
    maturity = "development",
    scope = ["//score/someip/sd_daemon/sd_only_router:__subpackages__"],
    target_compatible_with = ["@platforms//os:linux"],
    test_specs = [],
    tests = [
        ":reboot_detector_test_linux",
        ":routing_control_client_test_linux",
        ":sd_only_router_test_linux",
    ],
    unit_design = ["//score/someip/sd_daemon/sd_only_router/dependability:sd_only_router_unit_design"],
    visibility = ["//score/someip/sd_daemon:__pkg__"],
    implementation = [
        ":routing_control_client",
        ":sd_only_router",
    ],
)
