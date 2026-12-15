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
load("@rules_pkg//pkg:tar.bzl", "pkg_tar")
load("//bazel/tools:json_schema_validator.bzl", "validate_json_schema_test")
load("//quality/integration_testing:integration_testing.bzl", "integration_test")
load("//score/mw/com/flags:flags.bzl", "SOMEIP_ENABLED_ONLY")
load("//score/mw/com/test:pkg_application.bzl", "pkg_application")
load("//score/someip/flags:flags.bzl", "SOMEIP_DAEMON_ENABLED_ONLY")

cc_binary(
    name = "sd_daemon_probe",
    srcs = ["sd_daemon_probe.cpp"],
    target_compatible_with = ["@platforms//os:linux"] + SOMEIP_DAEMON_ENABLED_ONLY,
    deps = [
        "//score/message_passing",
        "//score/mw/com",
        "//score/someip/routing_module/lola_mapping",
        "//score/someip/sd_control_protocol",
        "@score_baselibs//score/filesystem",
        "@score_baselibs//score/language/futurecpp",
    ],
)

pkg_application(
    name = "routing_test_app",
    app_name = "someip_routing",
    bin = [
        "//score/someip/routing_module:platform_routing_module",
        "//score/someip/test/probe:routing_probe",
    ],
    etc = ["//score/someip/test/probe:routing_config"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
)

pkg_tar(
    name = "routing_test_archive",
    srcs = [":routing_test_app"],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
)

RX_SCENARIOS = [
    ("startup_test", "test_startup"),
    ("basic_udp_notification_test", "test_basic_udp_notification"),
    ("unknown_event_test", "test_unknown_event_is_not_forwarded"),
    ("wrong_sender_port_test", "test_wrong_sender_port_is_not_forwarded"),
    ("wrong_local_port_test", "test_wrong_local_port_is_not_forwarded"),
    ("wrong_service_test", "test_wrong_service_is_not_forwarded"),
    ("non_notification_test", "test_non_notification_is_not_forwarded"),
    ("malformed_notification_test", "test_malformed_notification_is_not_forwarded"),
    ("oversized_notification_test", "test_oversized_notification_is_not_forwarded"),
    ("concatenated_notifications_test", "test_concatenated_notifications_are_delivered_in_order"),
    ("removed_subscription_test", "test_removed_subscription_stops_delivery"),
    ("removed_remote_service_test", "test_removed_remote_service_stops_delivery"),
    ("controller_disconnect_test", "test_controller_disconnect_removes_routing_state"),
    ("controller_reconnect_test", "test_service_removal_then_controller_reconnect"),
]

TX_SCENARIOS = [
    ("tx_basic_test", "test_local_event_is_forwarded_to_udp"),
    ("tx_field_test", "test_tx_field_replay_and_fanout"),
    ("tx_lifecycle_test", "test_tx_service_and_provider_restart"),
    ("tx_page_crossing_test", "test_tx_payload_crosses_page_boundary"),
    ("tx_rx_test", "test_simultaneous_rx_and_tx"),
]

SUPPORTED_PLATFORMS = [
    "linux",
    "qnx",
]

[
    integration_test(
        name = platform + "_" + name,
        timeout = "moderate",
        srcs = select({
            "@platforms//os:linux": ["linux_routing_module_startup_test.py"],
            "@platforms//os:qnx": ["qnx_routing_module_startup_test.py"],
            "//conditions:default": [],
        }),
        args = [
            "-k",
            test_case,
        ],
        data = ["routing_scenarios.py"],
        filesystem = ":routing_test_app",
        tags = ["exclusive"],
        target_compatible_with = ["@platforms//os:" + platform] + SOMEIP_DAEMON_ENABLED_ONLY,
        visibility = ["//score/someip/routing_module:__pkg__"] if name.startswith("tx_") else [],
    )
    for platform in SUPPORTED_PLATFORMS
    for name, test_case in RX_SCENARIOS + TX_SCENARIOS
]

[
    test_suite(
        name = platform + "_rx_test",
        target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
        tests = [":" + platform + "_" + name for name, _ in RX_SCENARIOS],
    )
    for platform in SUPPORTED_PLATFORMS
]

[
    test_suite(
        name = platform + "_tx_test",
        target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
        tests = [":" + platform + "_" + name for name, _ in TX_SCENARIOS],
    )
    for platform in SUPPORTED_PLATFORMS
]

# The SD daemon on top of the routing module: the SD daemon controls the routing module with the routing control
# protocol, a probe plays the remote SOME/IP-SD node and a local client of the SD daemon, and observes the routing
# module through LoLa.
pkg_application(
    name = "sd_daemon_test_app",
    app_name = "someip_routing",
    bin = [
        ":sd_daemon_probe",
        "//score/someip/routing_module:platform_routing_module",
        "//score/someip/sd_daemon:someip_sd_daemon",
    ],
    etc = [
        "sd_daemon_config.json",
        "//score/someip/test/probe:routing_config",
    ],
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
)

SD_DAEMON_SCENARIOS = [
    ("sd_daemon_remote_offer_test", "test_remote_offer_is_routed"),
    ("sd_daemon_subscription_test", "test_remote_subscription_delivers_notifications"),
    ("sd_daemon_two_subscribers_test", "test_route_is_kept_until_the_last_subscriber_unsubscribes"),
]

[
    integration_test(
        name = "linux_" + name,
        timeout = "moderate",
        srcs = ["linux_sd_daemon_test.py"],
        args = [
            "-k",
            test_case,
        ],
        filesystem = ":sd_daemon_test_app",
        tags = ["exclusive"],
        target_compatible_with = ["@platforms//os:linux"] + SOMEIP_DAEMON_ENABLED_ONLY,
        visibility = ["//score/someip/sd_daemon:__pkg__"],
    )
    for name, test_case in SD_DAEMON_SCENARIOS
]

test_suite(
    name = "linux_sd_daemon_test",
    target_compatible_with = SOMEIP_DAEMON_ENABLED_ONLY,
    tests = [":linux_" + name for name, _ in SD_DAEMON_SCENARIOS],
)

# End-to-end service discovery with mw::com: an application finds and offers service instances with the SOME/IP
# binding through the SD daemon, plays the remote SOME/IP-SD node over UDP and finds the LoLa service instances, which
# the routing module offers for discovered remote service instances.
validate_json_schema_test(
    name = "validate_sd_e2e_mw_com_config_schema",
    json = "sd_e2e/mw_com_config.json",
    schema = "//score/mw/com:config_schema",
    tags = ["lint"],
)

cc_binary(
    name = "sd_e2e_app",
    srcs = ["sd_e2e_app.cpp"],
    linkopts = select({
        "@platforms//os:qnx": ["-lsocket"],
        "//conditions:default": [],
    }),
    target_compatible_with = SOMEIP_ENABLED_ONLY,
    deps = [
        "//score/mw/com",
        "@score_baselibs//score/filesystem",
    ],
)

pkg_application(
    name = "sd_e2e_app_pkg",
    app_name = "someip_sd_e2e",
    bin = [":sd_e2e_app"],
    etc = [
        "sd_e2e/logging.json",
        "sd_e2e/mw_com_config.json",
    ],
)

pkg_application(
    name = "sd_e2e_routing_app",
    app_name = "someip_routing",
    bin = [
        "//score/someip/routing_module:platform_routing_module",
        "//score/someip/sd_daemon:someip_sd_daemon",
    ],
    etc = [
        "sd_daemon_config.json",
        "//score/someip/test/probe:routing_config",
    ],
)

pkg_filegroup(
    name = "sd_e2e_filesystem",
    srcs = [
        ":sd_e2e_app_pkg",
        ":sd_e2e_routing_app",
    ],
)

SD_E2E_SCENARIOS = [
    ("sd_e2e_search_then_remote_offer_test", "test_search_then_remote_offer"),
    ("sd_e2e_remote_offer_then_search_test", "test_remote_offer_then_search"),
    ("sd_e2e_remote_offer_ttl_expiry_test", "test_remote_offer_ttl_expiry"),
    ("sd_e2e_local_offer_test", "test_local_offer"),
    ("sd_e2e_local_provider_crash_test", "test_local_provider_crash"),
]

[
    integration_test(
        name = platform + "_" + name,
        timeout = "moderate",
        srcs = select({
            "@platforms//os:linux": ["linux_sd_e2e_test.py"],
            "@platforms//os:qnx": ["qnx_sd_e2e_test.py"],
            "//conditions:default": [],
        }),
        args = [
            "-k",
            test_case,
        ],
        data = ["sd_e2e_scenarios.py"],
        filesystem = ":sd_e2e_filesystem",
        tags = ["exclusive"],
        target_compatible_with = ["@platforms//os:" + platform],
        visibility = ["//score/someip/sd_daemon:__pkg__"] if platform == "linux" else [],
    )
    for platform in SUPPORTED_PLATFORMS
    for name, test_case in SD_E2E_SCENARIOS
]

[
    test_suite(
        name = platform + "_sd_e2e_test",
        tests = [":" + platform + "_" + name for name, _ in SD_E2E_SCENARIOS],
    )
    for platform in SUPPORTED_PLATFORMS
]
