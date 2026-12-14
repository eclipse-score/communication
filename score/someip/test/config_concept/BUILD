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

load("@rules_cc//cc:defs.bzl", "cc_binary", "cc_library")
load("@rules_pkg//pkg:mappings.bzl", "pkg_files", "strip_prefix")
load("//quality/integration_testing:integration_testing.bzl", "integration_test")
load("//score/mw/com/test:pkg_application.bzl", "pkg_application")

# Configuration concept: App1 uses SOME/IP only, App2 uses IPC and SOME/IP. The SOME/IP LoLa configurations are
# written by hand from //score/someip/config:someip_config until a generator derives them from the ECU model.

cc_library(
    name = "app_common",
    srcs = ["app_common.cpp"],
    hdrs = ["app_common.h"],
    deps = [
        "//score/mw/com",
        "//score/someip/config:someip_config",
        "//score/someip/routing_module/lola_mapping",
    ],
)

cc_binary(
    name = "app1",
    srcs = [
        "app1/app1.cpp",
        "app1/someip_lola_config_json.h",
    ],
    deps = [
        ":app_common",
        "//score/mw/com",
        "//score/someip/routing_module/lola_mapping",
        "@score_baselibs//score/filesystem",
        "@score_baselibs//score/json",
    ],
)

cc_binary(
    name = "app2",
    srcs = [
        "app2/app2.cpp",
        "app2/someip_lola_config_json.h",
    ],
    deps = [
        ":app_common",
        "//score/mw/com",
        "@score_baselibs//score/filesystem",
        "@score_baselibs//score/json",
    ],
)

cc_binary(
    name = "sd_stand_in",
    srcs = ["sd_stand_in.cpp"],
    linkopts = select({
        "@platforms//os:qnx": ["-lsocket"],
        "//conditions:default": [],
    }),
    deps = [
        "//score/message_passing",
        "//score/someip/routing_control_protocol",
    ],
)

pkg_files(
    name = "routing_module_config",
    srcs = ["routing_module/mw_com_config.json"],
    strip_prefix = strip_prefix.from_pkg("routing_module"),
)

pkg_files(
    name = "app_configs",
    srcs = [
        "app1/someip_lola_config_json_base.json",
        "app2/mw_com_config.json",
    ],
    strip_prefix = strip_prefix.from_pkg(),
)

pkg_application(
    name = "config_concept_app",
    app_name = "someip_routing",
    bin = [
        ":app1",
        ":app2",
        ":sd_stand_in",
        "//score/someip/routing_module:platform_routing_module",
    ],
    etc_deps = [
        ":app_configs",
        ":routing_module_config",
        "//score/someip/test:logging_config",
    ],
)

integration_test(
    name = "qnx_config_concept_test",
    timeout = "moderate",
    srcs = ["qnx_config_concept_test.py"],
    filesystem = ":config_concept_app",
    tags = ["exclusive"],
    target_compatible_with = ["@platforms//os:qnx"],
)
