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

# Loads only non-dev dependencies so that downstream modules can deploy the probe.
load("@rules_cc//cc:defs.bzl", "cc_binary")
load("//score/someip/flags:flags.bzl", "SOMEIP_DAEMON_ENABLED_ONLY")

cc_binary(
    name = "routing_probe",
    srcs = ["routing_probe.cpp"],
    linkopts = select({
        "@platforms//os:qnx": [
            "-lsocket",
            "-lfsnotify",
        ],
        "//conditions:default": [],
    }),
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    visibility = ["//score/someip/test:__subpackages__"],
    deps = [
        "//score/message_passing",
        "//score/mw/com",
        "//score/someip/routing_control_protocol",
        "//score/someip/routing_module/lola_mapping",
        "//score/someip/routing_module/routing_bridge:module_config_directory",
        "@score_baselibs//score/filesystem",
        "@score_baselibs//score/language/futurecpp",
    ],
)

filegroup(
    name = "routing_config",
    srcs = ["mw_com_config.json"] + select({
        "@platforms//os:linux": ["linux/logging.json"],
        "@platforms//os:qnx": ["qnx/logging.json"],
    }),
    visibility = ["//score/someip/test:__subpackages__"],
)
