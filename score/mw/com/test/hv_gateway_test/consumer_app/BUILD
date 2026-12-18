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

load("@rules_pkg//pkg:mappings.bzl", "pkg_files")
load("@score_baselibs//score/language/safecpp:toolchain_features.bzl", "COMPILER_WARNING_FEATURES")
load("//score/mw/com/test:pkg_application.bzl", "pkg_application")

cc_binary(
    name = "consumer_app",
    srcs = ["consumer_app.cpp"],
    features = COMPILER_WARNING_FEATURES + [
        "aborts_upon_exception",
    ],
    visibility = [
        "//ecu/xpad/xpad-shared/config/ipnext/isoc/os:__subpackages__",
    ],
    deps = [
        "//score/memory/shared",
        "//score/mw/com:runtime",
        "//score/mw/com/gateway/transport_layer/qemu/ivshmem:ivshmem_bar_discovery",
        "//score/mw/com/gateway/transport_layer/qemu/ivshmem:ivshmem_typed_memory_provider",
        "//score/mw/com/test/common_test_resources:bigdata_type",
        "//score/mw/com/test/common_test_resources:stop_token_sig_term_handler",
        "//score/mw/com/test/hv_gateway_test/common:service_interface",
        "@score_baselibs//score/string_manipulation/arguments",
    ],
)

pkg_files(
    name = "etc_files",
    srcs = [
        "configs/logging.json",
        "configs/mw_com_config.json",
        "configs/mw_com_config_asil_b.json",
    ],
    strip_prefix = "configs",
)

pkg_application(
    name = "consumer_app-pkg",
    app_name = "consumer_app",
    bin = [":consumer_app"],
    etc_deps = [":etc_files"],
    visibility = [
        "//score/mw/com/test/hv_gateway_test:__subpackages__",
    ],
)
