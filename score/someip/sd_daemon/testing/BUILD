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

# Test doubles and test data shared by the unit tests of the SD daemon.

exports_files(
    ["sd_daemon_test_config.json"],
    visibility = ["//score/someip/sd_daemon:__subpackages__"],
)

# Compiled without the aborts_upon_exception feature, so that it can throw like lg-someip code does.
cc_library(
    name = "fake_service_router",
    testonly = True,
    srcs = ["fake_service_router.cpp"],
    hdrs = ["fake_service_router.h"],
    visibility = ["//score/someip/sd_daemon:__subpackages__"],
    deps = ["//score/someip/sd_daemon/service_manager:lg_someip"],
)
