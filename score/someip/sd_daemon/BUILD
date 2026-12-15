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

load("@rules_cc//cc:defs.bzl", "cc_binary")
load("@score_tooling//bazel/rules/rules_score:rules_score.bzl", "component")
load("//score/someip/flags:flags.bzl", "SOMEIP_DAEMON_ENABLED_ONLY")

# SOME/IP service discovery daemon: lg-someip's ServiceManager with the SD only router, serving local clients
# via the SD control protocol and controlling the routing module via the routing control protocol.
cc_binary(
    name = "someip_sd_daemon",
    srcs = ["main.cpp"],
    target_compatible_with = select({
        "@platforms//os:linux": [],
        "@platforms//os:qnx": [],
        "//conditions:default": ["@platforms//:incompatible"],
    }) + SOMEIP_DAEMON_ENABLED_ONLY,
    visibility = [
        "//score/someip:__pkg__",
        "//score/someip/test:__pkg__",
    ],
    deps = [
        "//score/message_passing",
        "//score/someip/sd_daemon/sd_facade",
        "//score/someip/sd_daemon/sd_only_router",
        "//score/someip/sd_daemon/sd_only_router:routing_control_client",
        "//score/someip/sd_daemon/service_manager:service_manager_adapter",
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/mw/log",
    ],
)

component(
    name = "sd_daemon",
    components = [
        "//score/someip/sd_daemon/sd_facade:sd_facade_unit",
        "//score/someip/sd_daemon/sd_only_router:sd_only_router_unit",
        "//score/someip/sd_daemon/service_manager:service_manager_unit",
    ],
    design_name = "SDDaemon",
    requirements = [
        "//score/someip/sd_daemon/requirements/component_requirements:component_requirements",
        "//score/someip/dependability/requirements/feature_requirements:feature_requirements_sd_daemon",
    ],
    tags = ["manual"],
    target_compatible_with = ["@platforms//os:linux"],
    test_case_coverage_lock = "test_case_coverage.lock.yaml",
    tests = [
        "//score/someip/test:linux_sd_daemon_remote_offer_test",
        "//score/someip/test:linux_sd_daemon_subscription_test",
        "//score/someip/test:linux_sd_daemon_two_subscribers_test",
    ],
    visibility = ["//score/someip/dependability:__pkg__"],
)
