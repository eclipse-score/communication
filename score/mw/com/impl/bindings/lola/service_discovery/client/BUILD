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
load("//quality/unit_testing:unit_testing.bzl", "cc_unit_test")

cc_library(
    name = "service_discovery_client",
    srcs = ["service_discovery_client.cpp"],
    hdrs = ["service_discovery_client.h"],
    tags = ["FFI"],
    visibility = ["//score/mw/com/impl/bindings/lola:__subpackages__"],
    deps = [
        ":lazy_inotify_instance",
        "//score/mw/com/impl:error",
        "//score/mw/com/impl:i_service_discovery_client",
        "//score/mw/com/impl/bindings/lola/service_discovery:flag_file",
        "//score/mw/com/impl/bindings/lola/service_discovery:flag_file_crawler",
        "//score/mw/com/impl/bindings/lola/service_discovery:known_instances_container",
        "//score/mw/com/impl/bindings/lola/service_discovery:lola_service_instance_identifier",
        "//score/mw/com/impl/bindings/lola/service_discovery:quality_aware_container",
        "@score_baselibs//score/concurrency:executor",
        "@score_baselibs//score/filesystem",
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/os/utils/inotify:inotify_instance",
        "@score_baselibs//score/os/utils/inotify:inotify_instance_impl",
    ],
)

cc_library(
    name = "lazy_inotify_instance",
    srcs = ["lazy_inotify_instance.cpp"],
    hdrs = ["lazy_inotify_instance.h"],
    tags = ["FFI"],
    visibility = ["//score/mw/com/impl/bindings/lola/service_discovery/client:__pkg__"],
    deps = [
        "@score_baselibs//score/os:errno",
        "@score_baselibs//score/os/utils/inotify:inotify_instance",
        "@score_baselibs//score/os/utils/inotify:inotify_instance_impl",
    ],
)

cc_unit_test(
    name = "lazy_inotify_instance_test",
    srcs = ["lazy_inotify_instance_test.cpp"],
    deps = [
        ":lazy_inotify_instance",
        "@score_baselibs//score/os/utils/inotify:inotify_instance_mock",
    ],
)

cc_unit_test(
    name = "service_discovery_client_test",
    srcs = [
        "service_discovery_client_find_service_test.cpp",
        "service_discovery_client_offer_service_test.cpp",
        "service_discovery_client_sequence_test.cpp",
        "service_discovery_client_start_find_service_test.cpp",
        "service_discovery_client_stop_find_service_test.cpp",
        "service_discovery_client_stop_offer_service_test.cpp",
        "service_discovery_client_worker_thread_test.cpp",
    ],
    target_compatible_with = ["@platforms//os:linux"],  # @todo: This should also work under QNX, convert to integration test
    visibility = [
        "//score/mw/com/impl/bindings/lola/service_discovery/client:__pkg__",
    ],
    deps = [
        "//score/mw/com/impl:handle_type",
        "//score/mw/com/impl:i_service_discovery",
        "//score/mw/com/impl/bindings/lola/service_discovery/client:service_discovery_client",
        "//score/mw/com/impl/bindings/lola/service_discovery/test:destructor_notifier",
        "//score/mw/com/impl/bindings/lola/service_discovery/test:file_system_guard",
        "//score/mw/com/impl/bindings/lola/service_discovery/test:service_discovery_client_test_fixtures",
        "//score/mw/com/impl/bindings/lola/service_discovery/test:service_discovery_client_test_resources",
        "//score/mw/com/impl/configuration/test:configuration_store",
        "@score_baselibs//score/os/utils/inotify:inotify_instance_mock",
    ],
)
