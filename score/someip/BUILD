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

load("@rules_cc//cc:cc_library.bzl", "cc_library")
load("//score/someip/flags:flags.bzl", "SOMEIP_DAEMON_ENABLED_ONLY")

cc_library(
    name = "someip",
    data = ["//score/someip/routing_module:platform_routing_module"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY + select({
        "@platforms//os:linux": ["@platforms//os:linux"],
        "@platforms//os:qnx": ["@platforms//os:qnx"],
        "//conditions:default": ["@platforms//:incompatible"],
    }),
    visibility = ["//visibility:public"],
    deps = [
        "//score/someip/routing_control_protocol",
        "//score/someip/sd_daemon:someip_sd_daemon",
    ],
)
