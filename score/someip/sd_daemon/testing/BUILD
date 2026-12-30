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
load("//score/someip/flags:flags.bzl", "SOMEIP_DAEMON_ENABLED_ONLY")

# Test doubles and test data shared by the unit tests of the SD daemon. sd_daemon_test_config.json also configures the
# SD daemon in its component integration test, see //score/someip/test:sd_daemon_tester.

exports_files(
    [
        "sd_daemon_test_config.json",
        "sd_daemon_test_config_ipv6.json",
        "sd_daemon_test_config_many_events.json",
        "sd_daemon_test_config_unknown_address.json",
    ],
    visibility = [
        "//score/someip/sd_daemon:__subpackages__",
        "//score/someip/test:__pkg__",
    ],
)

cc_library(
    name = "fake_service_router",
    testonly = True,
    srcs = ["fake_service_router.cpp"],
    hdrs = ["fake_service_router.h"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    visibility = ["//score/someip/sd_daemon:__subpackages__"],
    deps = ["//score/someip/sd_daemon/service_manager:lg_someip"],
)
