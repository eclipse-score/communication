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

load("@rules_cc//cc:defs.bzl", "cc_library")
load("@rules_rust//rust:defs.bzl", "rust_library")
load("//score/mw/com/flags:flags.bzl", "if_e2e_enabled", "if_someip_enabled")

cc_library(
    name = "test_helper_size_provider",
    srcs = ["test_helper_size_provider.cpp"],
    hdrs = ["test_helper_size_provider.h"],
    deps = [
        "//score/mw/com/impl/plumbing:sample_allocatee_ptr",
        "//score/mw/com/impl/plumbing:sample_ptr",
    ],
)

rust_library(
    name = "test_utils_rs",
    srcs = ["test_utils.rs"],
    visibility = [
        "//score/mw/com/impl/plumbing/rust:__pkg__",
    ],
)

rust_library(
    name = "test_helper_size_ffi_rs",
    srcs = ["test_helper_size_ffi.rs"],
    crate_features = if_e2e_enabled(["e2e_protection"]) + if_someip_enabled(["someip_binding"]),
    features = ["link_std_cpp_lib"],
    visibility = [
        "//score/mw/com/impl/plumbing/rust:__pkg__",
    ],
    deps = [
        ":test_helper_size_provider",
        ":test_utils_rs",
    ],
)
