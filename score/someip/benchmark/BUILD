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

# CPU load benchmark of the routing module's TX path in io-sock: zero-copy LoLa attachment versus payload copy.

load("@rules_cc//cc:defs.bzl", "cc_binary", "cc_library")
load("@rules_pkg//pkg:tar.bzl", "pkg_tar")
load("//quality/integration_testing:integration_testing.bzl", "integration_test")
load("//score/mw/com/test:pkg_application.bzl", "pkg_application")
load("//score/someip/flags:flags.bzl", "SOMEIP_DAEMON_ENABLED_ONLY")
load(":module_variant.bzl", "module_variant")

_QNX_SOMEIP_ONLY = ["@platforms//os:qnx"] + SOMEIP_DAEMON_ENABLED_ONLY

_MODULE = "//score/someip/routing_module/routing_bridge:mods_someip_routing"

module_variant(
    name = "module_tx_copy",
    out = "mods-someip-routing-tx-copy.so",
    copy_payload = True,
    module = _MODULE,
    target_compatible_with = _QNX_SOMEIP_ONLY,
)

module_variant(
    name = "module_large_tx_window",
    out = "mods-someip-routing-large-tx-window.so",
    module = _MODULE,
    target_compatible_with = _QNX_SOMEIP_ONLY,
    tx_max_sample_count = 255,
)

module_variant(
    name = "module_tx_copy_large_tx_window",
    out = "mods-someip-routing-tx-copy-large-tx-window.so",
    copy_payload = True,
    module = _MODULE,
    target_compatible_with = _QNX_SOMEIP_ONLY,
    tx_max_sample_count = 255,
)

cc_library(
    name = "cpu_sampler",
    srcs = ["cpu_sampler.cpp"],
    hdrs = ["cpu_sampler.h"],
    target_compatible_with = _QNX_SOMEIP_ONLY,
)

cc_binary(
    name = "someip_tx_benchmark",
    srcs = ["tx_benchmark.cpp"],
    linkopts = [
        "-lsocket",
        "-lfsnotify",
    ],
    target_compatible_with = _QNX_SOMEIP_ONLY,
    deps = [
        ":cpu_sampler",
        "//score/message_passing",
        "//score/mw/com",
        "//score/someip/routing_control_protocol",
        "//score/someip/routing_module/lola_mapping",
        "@score_baselibs//score/filesystem",
        "@score_baselibs//score/language/futurecpp",
    ],
)

pkg_application(
    name = "tx_benchmark_app",
    app_name = "someip_tx_benchmark",
    bin = [
        ":someip_tx_benchmark",
        ":module_large_tx_window",
        ":module_tx_copy",
        ":module_tx_copy_large_tx_window",
        _MODULE,
    ],
    etc = [
        "logging.json",
        "mw_com_config.json",
    ],
    target_compatible_with = _QNX_SOMEIP_ONLY,
)

# Bundle for a QNX target, see README.md.
pkg_tar(
    name = "tx_benchmark_archive",
    srcs = [":tx_benchmark_app"],
    target_compatible_with = _QNX_SOMEIP_ONLY,
)

[
    integration_test(
        name = "qnx_tx_benchmark_" + variant + "_test",
        timeout = "moderate",
        srcs = ["qnx_tx_benchmark_test.py"],
        args = [
            "-k",
            test_filter,
        ],
        filesystem = ":tx_benchmark_app",
        tags = [
            "exclusive",
            "manual",
        ],
        target_compatible_with = _QNX_SOMEIP_ONLY,
    )
    for variant, test_filter in {
        "copy": "test_copy and not window",
        "copy_large_tx_window": "test_copy_large_tx_window",
        "zero_copy": "test_zero_copy and not window",
        "zero_copy_large_tx_window": "test_zero_copy_large_tx_window",
    }.items()
]

test_suite(
    name = "qnx_tx_benchmark",
    tags = ["manual"],
    tests = [
        ":qnx_tx_benchmark_copy_test",
        ":qnx_tx_benchmark_zero_copy_test",
    ],
)

# Zero-copy and copy with the same 255-sample TX window, LoLa's maximum per subscription.
test_suite(
    name = "qnx_tx_benchmark_large_tx_window",
    tags = ["manual"],
    tests = [
        ":qnx_tx_benchmark_copy_large_tx_window_test",
        ":qnx_tx_benchmark_zero_copy_large_tx_window_test",
    ],
)
