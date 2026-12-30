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
    name = "tx_handler",
    srcs = ["tx_handler.cpp"],
    hdrs = ["tx_handler.h"],
    # Propagates to every user of tx_handler.h, which must see the same window.
    defines = ["SOMEIP_TX_MAX_SAMPLE_COUNT=$(SOMEIP_TX_MAX_SAMPLE_COUNT)U"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    toolchains = ["//score/someip/flags:tx_max_sample_count_variable"],
    visibility = ["//score/someip/routing_module:__subpackages__"],
    deps = [
        "//score/mw/com",
        "//score/someip/routing_module/lola_mapping",
        "//score/someip/routing_module/routing_manager:i_routing_command_handler",
        "//score/someip/routing_module/someip_header:someip_message_header",
        "//score/someip/routing_module/udp_transport:log",
        "//score/someip/routing_module/udp_transport:udp_transport_api",
        "@score_baselibs//score/mw/log",
    ],
)

cc_unit_test(
    name = "tx_handler_test",
    srcs = ["tx_handler_test.cpp"],
    tags = ["exclusive"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    deps = [
        ":tx_handler",
        "//score/mw/com",
        "//score/someip/routing_module/lola_mapping",
        "//score/someip/routing_module/someip_header:someip_message_header",
        "//score/someip/routing_module/udp_transport:fake_udp_transport",
        "//score/someip/routing_module/udp_transport:udp_transport_api",
        "@score_baselibs//score/filesystem",
    ],
)

unit(
    name = "tx_handler_unit",
    design_name = "TxHandler",
    maturity = "development",
    scope = ["//score/someip/routing_module/tx_handler:__subpackages__"],
    test_specs = [],
    tests = select({
        "@platforms//os:linux": [":tx_handler_test_linux"],
        "//conditions:default": [],
    }),
    unit_design = ["//score/someip/routing_module/tx_handler/dependability:tx_handler_unit_design"],
    visibility = [
        "//score/someip/dependability:__subpackages__",
        "//score/someip/routing_module:__pkg__",
    ],
    implementation = [":tx_handler"],
)
