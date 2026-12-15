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
    name = "someip_datagram_parser",
    srcs = ["someip_datagram_parser.cpp"],
    hdrs = ["someip_datagram_parser.h"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    visibility = ["//score/someip/routing_module/rx_handler:__pkg__"],
    deps = [
        "//score/someip/routing_module/someip_header:someip_message_header",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_unit_test(
    name = "someip_datagram_parser_test",
    srcs = ["someip_datagram_parser_test.cpp"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    deps = [
        ":someip_datagram_parser",
        "//score/someip/routing_module/someip_header:someip_message_header",
    ],
)

cc_library(
    name = "rx_handler",
    srcs = ["rx_handler.cpp"],
    hdrs = ["rx_handler.h"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    visibility = ["//score/someip/routing_module:__subpackages__"],
    deps = [
        ":someip_datagram_parser",
        "//score/mw/com",
        "//score/someip/routing_control_protocol",
        "//score/someip/routing_module/lola_mapping",
        "//score/someip/routing_module/routing_manager:i_routing_command_handler",
        "//score/someip/routing_module/someip_header:someip_message_header",
        "//score/someip/routing_module/udp_transport:log",
        "//score/someip/routing_module/udp_transport:udp_packet_reader",
        "//score/someip/routing_module/udp_transport:udp_transport_api",
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/mw/log",
    ],
)

cc_unit_test(
    name = "rx_handler_test",
    srcs = ["rx_handler_test.cpp"],
    tags = ["exclusive"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    deps = [
        ":rx_handler",
        "//score/mw/com",
        "//score/someip/routing_module/lola_mapping",
        "//score/someip/routing_module/udp_transport:udp_packet_reader",
        "//score/someip/routing_module/udp_transport:udp_transport_api",
        "@score_baselibs//score/filesystem",
        "@score_baselibs//score/mw/log:recorder_mock",
    ],
)

unit(
    name = "rx_handler_unit",
    design_name = "RxHandler",
    maturity = "development",
    scope = ["//score/someip/routing_module/rx_handler:__subpackages__"],
    test_specs = [],
    tests = [
        ":rx_handler_test_linux",
        ":someip_datagram_parser_test_linux",
    ],
    unit_design = ["//score/someip/routing_module/rx_handler/dependability:rx_handler_unit_design"],
    visibility = [
        "//score/someip/dependability:__subpackages__",
        "//score/someip/routing_module:__pkg__",
    ],
    implementation = [
        ":rx_handler",
        ":someip_datagram_parser",
    ],
)
