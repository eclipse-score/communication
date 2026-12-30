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
load("@score_tooling//bazel/rules/rules_score:rules_score.bzl", "unit")
load("//quality/unit_testing:unit_testing.bzl", "cc_unit_test")

unit(
    name = "message_passing_service_unit",
    design_name = "message_passing_service",
    scope = [],
    tests = [],
    unit_design = [
        "//score/mw/com/impl/bindings/lola/messaging/dependability:unit_design",
    ],
    visibility = ["//score/mw/com/impl/bindings/lola:__pkg__"],
    implementation = [],
)

cc_library(
    name = "asil_specific_cfg",
    srcs = ["asil_specific_cfg.cpp"],
    hdrs = ["asil_specific_cfg.h"],
    tags = ["FFI"],
)

cc_library(
    name = "client_quality_type",
    srcs = ["client_quality_type.cpp"],
    hdrs = ["client_quality_type.h"],
    tags = ["FFI"],
)

cc_library(
    name = "i_message_passing_service",
    srcs = [
        "i_message_passing_service.cpp",
        "method_call_registration_guard.cpp",
        "method_subscription_registration_guard.cpp",
        "method_unsubscription_registration_guard.cpp",
    ],
    hdrs = [
        "i_message_passing_service.h",
        "method_call_registration_guard.h",
        "method_subscription_registration_guard.h",
        "method_unsubscription_registration_guard.h",
    ],
    implementation_deps = [
        "@score_baselibs//score/mw/log",
    ],
    tags = ["FFI"],
    visibility = ["//score/mw/com/impl/bindings/lola:__pkg__"],
    deps = [
        "//score/mw/com/impl:scoped_event_receive_handler",
        "//score/mw/com/impl/bindings/lola:element_fq_id",
        "//score/mw/com/impl/bindings/lola:proxy_instance_identifier",
        "//score/mw/com/impl/bindings/lola:skeleton_instance_identifier",
        "//score/mw/com/impl/bindings/lola/methods:proxy_method_instance_identifier",
        "//score/mw/com/impl/configuration:quality_type",
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/language/safecpp/scoped_function:copyable_scoped_function",
        "@score_baselibs//score/result",
        "@score_baselibs//score/scope_exit",
    ],
)

cc_library(
    name = "message_passing_service",
    srcs = ["message_passing_service.cpp"],
    hdrs = ["message_passing_service.h"],
    tags = ["FFI"],
    deps = [
        ":i_message_passing_service",
        ":message_passing_service_instance_factory",
        ":mw_log_logger",
    ],
)

cc_library(
    name = "i_message_passing_service_instance",
    srcs = ["i_message_passing_service_instance.cpp"],
    hdrs = ["i_message_passing_service_instance.h"],
    tags = ["FFI"],
    deps = [
        ":asil_specific_cfg",
        ":client_quality_type",
        ":i_message_passing_service",
    ],
)

cc_library(
    name = "message_passing_service_instance",
    srcs = ["message_passing_service_instance.cpp"],
    hdrs = ["message_passing_service_instance.h"],
    implementation_deps = ["@score_baselibs//score/language/safecpp/safe_math"],
    tags = ["FFI"],
    deps = [
        ":asil_specific_cfg",
        ":client_quality_type",
        ":i_message_passing_service_instance",
        ":message_passing_client_cache",
        ":thread_abstraction",
        "//score/mw/com/impl:error",
        "//score/mw/com/impl:error_serializer",
        "//score/mw/com/impl/bindings/lola/methods:method_error",
        "@score_baselibs//score/concurrency:thread_pool",
        "@score_baselibs//score/os:errno_logging",
        "@score_communication//score/message_passing",
    ],
)

cc_library(
    name = "message_passing_service_instance_mock",
    testonly = True,
    srcs = ["message_passing_service_instance_mock.cpp"],
    hdrs = ["message_passing_service_instance_mock.h"],
    deps = [
        ":i_message_passing_service_instance",
        "@googletest//:gtest",
    ],
)

cc_library(
    name = "i_message_passing_service_instance_factory",
    srcs = ["i_message_passing_service_instance_factory.cpp"],
    hdrs = ["i_message_passing_service_instance_factory.h"],
    tags = ["FFI"],
    deps = [
        ":asil_specific_cfg",
        ":client_quality_type",
        ":i_message_passing_service_instance",
        "@score_baselibs//score/concurrency:executor",
        "@score_communication//score/message_passing",
    ],
)

cc_library(
    name = "message_passing_service_instance_factory",
    srcs = ["message_passing_service_instance_factory.cpp"],
    hdrs = ["message_passing_service_instance_factory.h"],
    tags = ["FFI"],
    deps = [
        ":asil_specific_cfg",
        ":client_quality_type",
        ":i_message_passing_service_instance_factory",
        ":message_passing_service_instance",
    ],
)

cc_library(
    name = "message_passing_service_instance_factory_mock",
    testonly = True,
    srcs = ["message_passing_service_instance_factory_mock.cpp"],
    hdrs = ["message_passing_service_instance_factory_mock.h"],
    deps = [
        ":i_message_passing_service_instance_factory",
        "@googletest//:gtest",
    ],
)

cc_library(
    name = "message_passing_client_cache",
    srcs = ["message_passing_client_cache.cpp"],
    hdrs = ["message_passing_client_cache.h"],
    tags = ["FFI"],
    deps = [
        ":asil_specific_cfg",
        ":client_quality_type",
        "//score/mw/com/impl/configuration",
        "@score_communication//score/message_passing",
    ],
)

cc_library(
    name = "node_identifier_copier",
    srcs = [
        "node_identifier_copier.cpp",
    ],
    hdrs = [
        "node_identifier_copier.h",
    ],
    tags = ["FFI"],
    deps = [
        "//score/mw/com/impl/bindings/lola:element_fq_id",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "thread_abstraction",
    srcs = [
        "thread_abstraction.cpp",
    ],
    hdrs = [
        "thread_abstraction.h",
    ],
    tags = ["FFI"],
)

cc_library(
    name = "mw_log_logger",
    srcs = [
        "mw_log_logger.cpp",
    ],
    hdrs = [
        "mw_log_logger.h",
    ],
    implementation_deps = [
        "//score/memory/shared:pointer_arithmetic_util",
        "@score_baselibs//score/mw/log",
    ],
    tags = ["FFI"],
    visibility = ["//score/mw/com/impl/bindings/lola:__pkg__"],
    deps = [
        "@score_communication//score/message_passing",
    ],
)

cc_library(
    name = "messaging",
    srcs = ["messaging.cpp"],
    hdrs = [
        "thread_abstraction.h",
    ],
    tags = ["FFI"],
    visibility = ["//score/mw/com/impl/bindings/lola:__pkg__"],
    deps = [
        ":message_passing_client_cache",
        ":message_passing_service",
        ":message_passing_service_instance_factory",
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/mw/log",
        "@score_communication//score/message_passing",
    ],
)

cc_library(
    name = "message_passing_service_mock",
    testonly = True,
    srcs = ["message_passing_service_mock.cpp"],
    hdrs = ["message_passing_service_mock.h"],
    visibility = ["//score/mw/com/impl:__subpackages__"],
    deps = [
        ":i_message_passing_service",
        "//score/mw/com/impl/bindings/lola:element_fq_id",
        "//score/mw/com/impl/configuration:quality_type",
        "@googletest//:gtest",
    ],
)

cc_library(
    name = "thread_abstraction_mock",
    testonly = True,
    srcs = ["thread_abstraction_mock.cpp"],
    hdrs = ["thread_abstraction_mock.h"],
    visibility = ["//score/mw/com/impl:__subpackages__"],
    deps = [
        ":thread_abstraction",
        "@googletest//:gtest",
    ],
)

cc_unit_test(
    name = "thread_abstraction_test",
    srcs = [
        "thread_abstraction_test.cpp",
    ],
    visibility = [
        "//score/mw/com/impl/bindings/lola/messaging:__pkg__",
    ],
    deps = [
        ":thread_abstraction",
        ":thread_abstraction_mock",
    ],
)

cc_unit_test(
    name = "message_passing_service_test",
    srcs = ["message_passing_service_test.cpp"],
    visibility = [
        "//score/mw/com/impl:__subpackages__",
    ],
    deps = [
        ":message_passing_service",
        ":message_passing_service_instance_factory_mock",
        ":message_passing_service_instance_mock",
        "@score_baselibs//score/concurrency:executor",
        "@score_baselibs//score/concurrency:notification",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_unit_test(
    name = "node_identifier_copier_test",
    srcs = ["node_identifier_copier_test.cpp"],
    visibility = [
        "//score/mw/com/impl:__subpackages__",
    ],
    deps = [":node_identifier_copier"],
)

cc_unit_test(
    name = "message_passing_client_cache_test",
    srcs = ["message_passing_client_cache_test.cpp"],
    visibility = [
        "//score/mw/com/impl/bindings/lola/messaging:__pkg__",
    ],
    deps = [
        ":messaging",
        "@score_baselibs//score/language/futurecpp",
        "@score_communication//score/message_passing:mock",
    ],
)

cc_unit_test(
    name = "message_passing_client_cache_callback_eviction_test",
    srcs = ["message_passing_client_cache_callback_eviction_test.cpp"],
    target_compatible_with = ["@platforms//os:linux"],
    deps = [
        ":message_passing_client_cache",
        "@score_baselibs//score/language/futurecpp",
        "@score_communication//score/message_passing:message_passing_unix_domain",
        "@score_communication//score/message_passing:message_passing_unix_domain_engine",
    ],
)

cc_unit_test(
    name = "message_passing_client_cache_sync_connect_test",
    srcs = ["message_passing_client_cache_sync_connect_test.cpp"],
    target_compatible_with = ["@platforms//os:linux"],
    deps = [
        ":message_passing_client_cache",
        "@score_baselibs//score/language/futurecpp",
        "@score_communication//score/message_passing:message_passing_unix_domain",
        "@score_communication//score/message_passing:message_passing_unix_domain_engine",
    ],
)

cc_unit_test(
    name = "message_passing_client_cache_qnx_test",
    srcs = ["message_passing_client_cache_qnx_test.cpp"],
    target_compatible_with = ["@platforms//os:qnx"],
    deps = [
        ":message_passing_client_cache",
        "@score_baselibs//score/language/futurecpp",
        "@score_communication//score/message_passing:message_passing_qnx_dispatch",
    ],
)

cc_unit_test(
    name = "message_passing_service_instance_first_notify_test",
    srcs = ["message_passing_service_instance_first_notify_test.cpp"],
    target_compatible_with = ["@platforms//os:linux"],
    deps = [
        ":message_passing_service_instance",
        "@score_baselibs//score/concurrency:executor_mock",
        "@score_baselibs//score/language/futurecpp",
        "@score_communication//score/message_passing:message_passing_unix_domain",
        "@score_communication//score/message_passing:message_passing_unix_domain_engine",
    ],
)

cc_unit_test(
    name = "message_passing_service_instance_test",
    srcs = ["message_passing_service_instance_test.cpp"],
    visibility = [
        "//score/mw/com/impl:__subpackages__",
    ],
    deps = [
        ":messaging",
        "@score_baselibs//score/concurrency:executor_mock",
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/os/mocklib:unistd_mock",
        "@score_communication//score/message_passing:mock",
    ],
)

cc_unit_test(
    name = "mw_log_logger_test",
    srcs = ["mw_log_logger_test.cpp"],
    visibility = [
        "//score/mw/com/impl:__subpackages__",
    ],
    deps = [
        ":mw_log_logger",
        "@score_baselibs//score/mw/log",
        "@score_baselibs//score/mw/log:recorder_mock",
    ],
)

cc_unit_test(
    name = "method_subscription_registration_guard_test",
    srcs = ["method_subscription_registration_guard_test.cpp"],
    visibility = [
        "//score/mw/com/impl:__subpackages__",
    ],
    deps = [
        ":i_message_passing_service",
        ":message_passing_service_mock",
        "@score_baselibs//score/mw/log:recorder_mock",
        "@score_baselibs//score/scope_exit",
    ],
)

cc_unit_test(
    name = "method_call_registration_guard_test",
    srcs = ["method_call_registration_guard_test.cpp"],
    visibility = [
        "//score/mw/com/impl:__subpackages__",
    ],
    deps = [
        ":i_message_passing_service",
        ":message_passing_service_mock",
        "@score_baselibs//score/mw/log:recorder_mock",
    ],
)

cc_unit_test(
    name = "message_passing_service_instance_methods_test",
    srcs = ["message_passing_service_instance_methods_test.cpp"],
    features = [
        # These tests catch exceptions instead of using gtest EXPECT_DEATH so we disable aborts_upon_exception.
        "-aborts_upon_exception",
    ],
    deps = [
        ":messaging",
        "@score_baselibs//score/concurrency:executor_mock",
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/language/futurecpp:futurecpp_test_support",
        "@score_baselibs//score/os/mocklib:unistd_mock",
        "@score_communication//score/message_passing:mock",
    ],
)
