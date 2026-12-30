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

load("@rules_cc//cc:defs.bzl", "cc_binary")
load("@rules_pkg//pkg:mappings.bzl", "pkg_filegroup")
load("@rules_python//python:defs.bzl", "py_library")
load("@score_communication_pip//:requirements.bzl", "requirement")
load("//quality/integration_testing:integration_testing.bzl", "integration_test")
load("//score/mw/com/test:pkg_application.bzl", "pkg_application")
load("//score/someip/flags:flags.bzl", "SOMEIP_DAEMON_ENABLED_ONLY")

# A score::mw::com app that offers the Enhanced Testability Service (ETS) over the SOME/IP binding.
cc_binary(
    name = "ets_mw_com",
    srcs = [
        "apps/ets_mw_com/ets_mw_com_service.h",
        "apps/ets_mw_com/main.cpp",
    ],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    deps = ["//score/mw/com"],
)

# The SD daemon is in the same application, because it logs its start only with this logging.json.
pkg_application(
    name = "ets_app",
    app_name = "ets_mw_com",
    bin = [
        ":ets_mw_com",
        "//score/someip/sd_daemon:someip_sd_daemon",
    ],
    etc = [
        "apps/ets_mw_com/config/logging.json",
        "apps/ets_mw_com/config/mw_com_config.json",
        "apps/ets_mw_com/config/sd_daemon_config.json",
    ],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
)

pkg_application(
    name = "routing_app",
    app_name = "someip_routing",
    bin = ["//score/someip/routing_module:platform_routing_module"],
    etc = ["//score/someip/test/probe:routing_config"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
)

pkg_filegroup(
    name = "ets_filesystem",
    srcs = [
        ":ets_app",
        ":routing_app",
    ],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
)

py_library(
    name = "someip_itf",
    testonly = True,
    srcs = glob(["test_cases/someip_itf/**/*.py"]),
    imports = ["test_cases"],
    deps = [
        requirement("pytest"),
        requirement("pytest-asyncio"),
        requirement("scapy"),
    ],
)

# One target per suite: its cases share one target and one stack.
ETS_SUITES = [
    "availability",
    "echo",
    "events",
]

PLATFORMS = {
    "linux": [],
    # manual: needs the host device tap0, see README.md.
    # no-sandbox: the user namespace of the sandbox does not own tap0.
    "qnx": [
        "manual",
        "no-sandbox",
    ],
}

[
    integration_test(
        name = platform + "_ets_" + suite,
        timeout = "moderate",
        srcs = [
            "test_cases/conftest.py",
            "test_cases/test_ets_" + suite + ".py",
        ],
        args = ["--keep-target"],
        filesystem = ":ets_filesystem",
        # The default QEMU network forwards only SSH. The tests need UDP and multicast, so they use a tap device.
        qemu_config = "//quality/integration_testing/environments/qnx8_qemu:qemu_tap_config.json",
        tags = [
            "exclusive",
            "requires-network",
        ] + extra_tags,
        target_compatible_with = ["@platforms//os:" + platform] + SOMEIP_DAEMON_ENABLED_ONLY,
        deps = [":someip_itf"],
    )
    for platform, extra_tags in PLATFORMS.items()
    for suite in ETS_SUITES
]

[
    test_suite(
        name = platform + "_ets",
        tags = extra_tags,
        tests = [platform + "_ets_" + suite for suite in ETS_SUITES],
    )
    for platform, extra_tags in PLATFORMS.items()
]
