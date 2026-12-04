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
load("//score/mw/com/flags:flags.bzl", "E2E_ENABLED_ONLY")

cc_library(
    name = "e2e_result",
    srcs = ["e2e_result.cpp"],
    hdrs = ["e2e_result.h"],
    tags = ["FFI"],
    target_compatible_with = E2E_ENABLED_ONLY,
    visibility = ["//score/mw/com:__subpackages__"],
)

cc_library(
    name = "e2e_health_tracker_configuration",
    srcs = ["e2e_health_tracker_configuration.cpp"],
    hdrs = [
        "e2e_health_tracker_configuration.h",
    ],
    tags = ["FFI"],
    visibility = ["//score/mw/com:__subpackages__"],
    deps = [
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "e2e_health_tracker",
    srcs = ["e2e_health_tracker.cpp"],
    hdrs = ["e2e_health_tracker.h"],
    tags = ["FFI"],
    target_compatible_with = E2E_ENABLED_ONLY,
    visibility = ["//score/mw/com:__subpackages__"],
    deps = [
        ":e2e_health_tracker_configuration",
        ":e2e_result",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "e2e_summary",
    srcs = ["e2e_summary.cpp"],
    hdrs = ["e2e_summary.h"],
    tags = ["FFI"],
    target_compatible_with = E2E_ENABLED_ONLY,
    visibility = ["//score/mw/com:__subpackages__"],
    deps = [
        ":e2e_health_tracker",
        ":e2e_result",
    ],
)

cc_library(
    name = "e2e_profile_stub",
    srcs = ["e2e_profile_stub.cpp"],
    hdrs = ["e2e_profile_stub.h"],
    tags = ["FFI"],
    target_compatible_with = E2E_ENABLED_ONLY,
    visibility = ["//score/mw/com:__subpackages__"],
    deps = [
        ":e2e_result",
        "@score_baselibs//score/language/futurecpp",
    ],
)
