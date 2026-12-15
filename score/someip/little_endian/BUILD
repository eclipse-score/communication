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

cc_library(
    name = "little_endian",
    hdrs = ["little_endian.h"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    visibility = ["//score/someip:__subpackages__"],
    deps = ["@score_baselibs//score/language/futurecpp"],
)
