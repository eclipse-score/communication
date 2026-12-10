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
load("@rules_pkg//pkg:mappings.bzl", "pkg_files")
load("//quality/integration_testing:integration_testing.bzl", "integration_test")
load("//score/mw/com/test:pkg_application.bzl", "pkg_application")

cc_binary(
    name = "routing_probe",
    srcs = ["routing_probe.cpp"],
    linkopts = select({
        "@platforms//os:qnx": [
            "-lsocket",
            "-lfsnotify",
        ],
        "//conditions:default": [],
    }),
    deps = [
        "//score/message_passing",
        "//score/mw/com",
        "//score/someip/routing_control_protocol",
        "//score/someip/routing_module/lola_mapping",
        "@score_baselibs//score/filesystem",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_binary(
    name = "sd_daemon_probe",
    srcs = ["sd_daemon_probe.cpp"],
    target_compatible_with = ["@platforms//os:linux"],
    deps = [
        "//score/message_passing",
        "//score/mw/com",
        "//score/someip/routing_module/lola_mapping",
        "//score/someip/sd_control_protocol",
        "@score_baselibs//score/filesystem",
        "@score_baselibs//score/language/futurecpp",
    ],
)

pkg_files(
    name = "logging_config",
    srcs = select({
        "@platforms//os:linux": ["linux_logging.json"],
        "@platforms//os:qnx": ["qnx_logging.json"],
    }),
    renames = select({
        "@platforms//os:linux": {
            "linux_logging.json": "logging.json",
        },
        "@platforms//os:qnx": {
            "qnx_logging.json": "logging.json",
        },
    }),
)

pkg_application(
    name = "routing_test_app",
    app_name = "someip_routing",
    bin = [
        ":routing_probe",
        "//score/someip/routing_module:platform_routing_module",
    ],
    etc = ["mw_com_config.json"],
    etc_deps = [":logging_config"],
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
        target_compatible_with = ["@platforms//os:" + platform],
        visibility = ["//score/someip/routing_module:__pkg__"] if name.startswith("tx_") else [],
    )
    for platform in SUPPORTED_PLATFORMS
    for name, test_case in RX_SCENARIOS + TX_SCENARIOS
]

[
    test_suite(
        name = platform + "_rx_test",
        tests = [":" + platform + "_" + name for name, _ in RX_SCENARIOS],
    )
    for platform in SUPPORTED_PLATFORMS
]

[
    test_suite(
        name = platform + "_tx_test",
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
        "mw_com_config.json",
        "sd_daemon_config.json",
    ],
    etc_deps = [":logging_config"],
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
        target_compatible_with = ["@platforms//os:linux"],
        visibility = ["//score/someip/sd_daemon:__pkg__"],
    )
    for name, test_case in SD_DAEMON_SCENARIOS
]

test_suite(
    name = "linux_sd_daemon_test",
    tests = [":linux_" + name for name, _ in SD_DAEMON_SCENARIOS],
)
