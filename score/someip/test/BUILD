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

# Build time: SOME/IP deployment (stand-in for the ECU model output) -> mw::com configuration of the routing module.
genrule(
    name = "module_mw_com_config",
    srcs = ["someip_deployment.json"],
    outs = ["mw_com_config.json"],
    cmd = "$(execpath //score/someip/routing_module/lola_configuration:module_config_generator) $< $@",
    tools = ["//score/someip/routing_module/lola_configuration:module_config_generator"],
)

cc_binary(
    name = "sd_config_stub",
    srcs = ["sd_config_stub.cpp"],
    deps = [
        "//score/message_passing",
        "//score/someip/routing_module/lola_configuration:deployment",
    ],
)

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
        "//score/someip/routing_module/lola_configuration",
        "//score/someip/routing_module/lola_configuration:deployment",
        "//score/someip/routing_module/lola_mapping",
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
        ":sd_config_stub",
        "//score/someip/routing_module:platform_routing_module",
    ],
    etc = [
        "app_base_config.json",
        "someip_deployment.json",
        ":module_mw_com_config",
    ],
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
    ("app_config_test", "test_application_requests_its_configuration"),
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
