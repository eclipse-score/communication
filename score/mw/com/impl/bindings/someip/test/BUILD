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

load("//quality/unit_testing:unit_testing.bzl", "cc_unit_test")
load("//score/mw/com/flags:flags.bzl", "E2E_ENABLED_ONLY", "SOMEIP_ENABLED_ONLY")

cc_unit_test(
    name = "e2e_event_protection_test",
    srcs = ["e2e_event_protection_test.cpp"],
    target_compatible_with = SOMEIP_ENABLED_ONLY + E2E_ENABLED_ONLY,
    deps = [
        "//score/mw/com/impl/bindings/someip:e2e_event_protection",
        "//score/mw/com/impl/configuration",
    ],
)

cc_unit_test(
    name = "event_data_storage_test",
    srcs = ["event_data_storage_test.cpp"],
    target_compatible_with = SOMEIP_ENABLED_ONLY,
    deps = [
        "//score/mw/com/impl/bindings/someip:event_data_storage",
        "@score_baselibs//score/memory:data_type_size_info",
    ],
)

cc_unit_test(
    name = "slot_allocation_control_test",
    srcs = ["slot_allocation_control_test.cpp"],
    target_compatible_with = SOMEIP_ENABLED_ONLY,
    deps = ["//score/mw/com/impl/bindings/someip:slot_allocation_control"],
)

cc_unit_test(
    name = "skeleton_event_test",
    srcs = ["skeleton_event_stub_test.cpp"],
    target_compatible_with = SOMEIP_ENABLED_ONLY,
    deps = [
        "//score/mw/com/impl:instance_identifier",
        "//score/mw/com/impl/bindings/someip:sample_allocatee_ptr",
        "//score/mw/com/impl/bindings/someip:skeleton",
        "//score/mw/com/impl/bindings/someip:skeleton_event",
        "//score/mw/com/impl/configuration",
    ],
)

cc_unit_test(
    name = "service_discovery_client_test",
    srcs = [
        "service_discovery_client_async_test.cpp",
        "service_discovery_client_concurrency_test.cpp",
        "service_discovery_client_test.cpp",
    ],
    deps = [
        "//score/message_passing:common_headers",
        "//score/message_passing:mock",
        "//score/mw/com/impl:enriched_instance_identifier",
        "//score/mw/com/impl:error",
        "//score/mw/com/impl:find_service_handle",
        "//score/mw/com/impl:find_service_handler",
        "//score/mw/com/impl:handle_type",
        "//score/mw/com/impl:i_service_discovery",
        "//score/mw/com/impl:instance_identifier",
        "//score/mw/com/impl:instance_specifier",
        "//score/mw/com/impl/bindings/someip:runtime",
        "//score/mw/com/impl/configuration:quality_type",
        "//score/mw/com/impl/configuration:service_identifier_type",
        "//score/mw/com/impl/configuration:service_instance_deployment",
        "//score/mw/com/impl/configuration:service_instance_id",
        "//score/mw/com/impl/configuration:service_type_deployment",
        "//score/mw/com/impl/configuration:someip_service_id",
        "//score/mw/com/impl/configuration:someip_service_instance_deployment",
        "//score/mw/com/impl/configuration:someip_service_instance_id",
        "//score/mw/com/impl/configuration:someip_service_type_deployment",
        "//score/someip/sd_client",
        "//score/someip/sd_control_protocol",
        "@googletest//:gtest",
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/os:errno",
        "@score_baselibs//score/result",
    ],
)
