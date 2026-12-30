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

_UNIX_DOMAIN_OS_DEPS = [
    "@score_baselibs//score/os:socket",
    "@score_baselibs//score/os:sys_poll",
    "@score_baselibs//score/os:unistd",
    "@score_baselibs//score/os/utils:signal",
]

_QNX_DISPATCH_OS_DEPS = [
    "@score_baselibs//score/os:fcntl",
    "@score_baselibs//score/os:sys_uio",
    "@score_baselibs//score/os:unistd",
    "@score_baselibs//score/os/qnx:channel",
    "@score_baselibs//score/os/qnx:dispatch",
    "@score_baselibs//score/os/qnx:iofunc",
    "@score_baselibs//score/os/qnx:timer",
    "@score_baselibs//score/os/utils:signal",
]

test_suite(
    name = "unit_tests",
    tests = [
        ":blocking_call_limiter_test",
        ":client_connection_lifetime_test",
        ":client_connection_test",
        ":client_send_queue_test",
        # Enable once the dependable_element can deal with QNX only unit tests
        #":qnx_dispatch_test",
        ":qnx_resource_path_test",
        ":timed_command_queue_test",
        ":unix_domain_test",
        "@score_communication//score/message_passing/log:log_test",
        "@score_communication//score/message_passing/non_allocating_future:non_allocating_future_test",
    ],
    visibility = [
        "//score/message_passing:__pkg__",
        "//score/message_passing/dependability:__pkg__",
    ],
)

cc_library(
    name = "message_passing",
    srcs = ["message_passing.cpp"],
    hdrs = [
        "client_factory.h",
        "engine.h",
        "server_factory.h",
    ],
    tags = ["FFI"],
    visibility = ["//visibility:public"],
    deps = select({
        "@platforms//os:qnx": [":message_passing_qnx_dispatch"],
        "//conditions:default": [":message_passing_unix_domain"],
    }),
)

cc_library(
    name = "common_headers",
    srcs = [
        "common_headers.cpp",
    ],
    hdrs = [
        "blocking_call_limiter.h",
        "client_server_communication.h",
        "i_client_connection.h",
        "i_client_factory.h",
        "i_connection_handler.h",
        "i_server.h",
        "i_server_connection.h",
        "i_server_factory.h",
        "i_shared_resource_engine.h",
        "server_types.h",
        "service_protocol_config.h",
        "timed_command_queue_entry.h",
    ],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl:__subpackages__",
        "//score/someip/sd_client:__pkg__",
    ],
    deps = [
        "@score_baselibs//score/containers:intrusivelist",
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/os:errno",
        "@score_communication//score/message_passing/log",
    ],
)

cc_library(
    name = "message_passing_client_connection",
    srcs = [
        "client_connection.cpp",
        "client_connection_lifetime.cpp",
        "client_send_queue.cpp",
    ],
    hdrs = [
        "client_connection.h",
        "client_connection_lifetime.h",
        "client_send_queue.h",
    ],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl:__subpackages__",
    ],
    deps = [
        ":common_headers",
        "@score_communication//score/message_passing/non_allocating_future",
    ],
)

cc_library(
    name = "message_passing_timed_command_queue",
    srcs = ["timed_command_queue.cpp"],
    hdrs = [
        "timed_command_queue.h",
        "timed_command_queue_driver.h",
    ],
    tags = ["FFI"],
    visibility = ["//score/mw/com/impl:__subpackages__"],
    deps = [
        ":common_headers",
        "@score_communication//score/message_passing/non_allocating_future",
    ],
)

# Linux-only until unit() can be built on QNX, at which point the QNX branch takes effect.
unit(
    name = "client_connection",
    maturity = "development",
    scope = [
        "//score/message_passing:__subpackages__",
    ],
    target_compatible_with = ["@platforms//os:linux"],
    tests = [
        "//score/message_passing:client_connection_test_linux",
    ],
    unit_design = ["//score/message_passing/dependability/software_unit_design:client_connection_unit_design"],
    visibility = ["//score/message_passing/dependability:__pkg__"],
    implementation = [
        "//score/message_passing:message_passing_client_connection",
    ],
)

cc_library(
    name = "message_passing_unix_domain_engine",
    srcs = ["unix_domain/unix_domain_engine.cpp"],
    hdrs = [
        "unix_domain/unix_domain_engine.h",
        "unix_domain/unix_domain_socket_address.h",
    ],
    target_compatible_with = ["@platforms//os:linux"],
    visibility = ["//score/mw/com/impl:__subpackages__"],
    deps = [
        ":common_headers",
        ":message_passing_timed_command_queue",
    ] + _UNIX_DOMAIN_OS_DEPS,
)

cc_library(
    name = "message_passing_unix_domain_client_factory",
    srcs = ["unix_domain/unix_domain_client_factory.cpp"],
    hdrs = ["unix_domain/unix_domain_client_factory.h"],
    target_compatible_with = ["@platforms//os:linux"],
    visibility = ["//score/mw/com/impl:__subpackages__"],
    deps = [
        ":message_passing_client_connection",
        ":message_passing_unix_domain_engine",
    ],
)

# The server and its factory include each other's headers, so they share one library.
cc_library(
    name = "message_passing_unix_domain_server",
    srcs = [
        "unix_domain/unix_domain_server.cpp",
        "unix_domain/unix_domain_server_factory.cpp",
    ],
    hdrs = [
        "unix_domain/unix_domain_server.h",
        "unix_domain/unix_domain_server_factory.h",
    ],
    target_compatible_with = ["@platforms//os:linux"],
    visibility = ["//score/mw/com/impl:__subpackages__"],
    deps = [
        ":common_headers",
        ":message_passing_unix_domain_engine",
    ],
)

cc_library(
    name = "message_passing_unix_domain",
    target_compatible_with = ["@platforms//os:linux"],
    visibility = ["//score/mw/com/impl:__subpackages__"],
    deps = [
        ":message_passing_unix_domain_client_factory",
        ":message_passing_unix_domain_engine",
        ":message_passing_unix_domain_server",
    ],
)

unit(
    name = "unix_domain_engine",
    scope = [
        "//score/message_passing:__subpackages__",
    ],
    tests = [],
    unit_design = ["//score/message_passing/dependability/software_unit_design:unix_domain_engine_unit_design"],
    visibility = ["//score/message_passing/dependability:__pkg__"],
    implementation = [
        ":message_passing_timed_command_queue",
        ":message_passing_unix_domain_engine",
    ],
)

unit(
    name = "unix_domain_client_factory",
    scope = [
        "//score/message_passing:__subpackages__",
    ],
    tests = [],
    unit_design = ["//score/message_passing/dependability/software_unit_design:unix_domain_client_factory_unit_design"],
    visibility = ["//score/message_passing/dependability:__pkg__"],
    implementation = [
        ":message_passing_unix_domain_client_factory",
    ],
)

unit(
    name = "unix_domain_server",
    scope = [
        "//score/message_passing:__subpackages__",
    ],
    tests = [
        ":unix_domain_test_linux",
    ],
    unit_design = ["//score/message_passing/dependability/software_unit_design:unix_domain_server_unit_design"],
    visibility = ["//score/message_passing/dependability:__pkg__"],
    implementation = [
        ":message_passing_unix_domain_server",
    ],
)

unit(
    name = "unix_domain_server_factory",
    scope = [
        "//score/message_passing:__subpackages__",
    ],
    tests = [],
    unit_design = ["//score/message_passing/dependability/software_unit_design:unix_domain_server_factory_unit_design"],
    visibility = ["//score/message_passing/dependability:__pkg__"],
    implementation = [
        ":message_passing_unix_domain_server",
    ],
)

cc_library(
    name = "qnx_resource_path",
    srcs = [
        "qnx_dispatch/qnx_resource_path.cpp",
    ],
    hdrs = [
        "qnx_dispatch/qnx_resource_path.h",
    ],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl:__subpackages__",
    ],
    deps = [
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "message_passing_qnx_dispatch_engine",
    srcs = [
        "qnx_dispatch/dispatch_thread_runner.cpp",
        "qnx_dispatch/qnx_dispatch_engine.cpp",
    ],
    hdrs = [
        "qnx_dispatch/dispatch_thread_runner.h",
        "qnx_dispatch/qnx_dispatch_engine.h",
    ],
    tags = ["FFI"],
    visibility = ["//score/mw/com/impl:__subpackages__"],
    deps = [
        ":common_headers",
        ":message_passing_timed_command_queue",
        ":qnx_resource_path",
        "@score_communication//score/message_passing/non_allocating_future",
    ] + _QNX_DISPATCH_OS_DEPS,
)

cc_library(
    name = "message_passing_qnx_dispatch_client_factory",
    srcs = ["qnx_dispatch/qnx_dispatch_client_factory.cpp"],
    hdrs = ["qnx_dispatch/qnx_dispatch_client_factory.h"],
    tags = ["FFI"],
    visibility = ["//score/mw/com/impl:__subpackages__"],
    deps = [
        ":message_passing_client_connection",
        ":message_passing_qnx_dispatch_engine",
    ],
)

# The server and its factory include each other's headers, so they share one library.
cc_library(
    name = "message_passing_qnx_dispatch_server",
    srcs = [
        "qnx_dispatch/qnx_dispatch_server.cpp",
        "qnx_dispatch/qnx_dispatch_server_factory.cpp",
    ],
    hdrs = [
        "qnx_dispatch/qnx_dispatch_server.h",
        "qnx_dispatch/qnx_dispatch_server_factory.h",
    ],
    tags = ["FFI"],
    visibility = ["//score/mw/com/impl:__subpackages__"],
    deps = [
        ":common_headers",
        ":message_passing_qnx_dispatch_engine",
    ],
)

cc_library(
    name = "message_passing_qnx_dispatch",
    tags = ["FFI"],
    visibility = ["//score/mw/com/impl:__subpackages__"],
    deps = [
        ":message_passing_qnx_dispatch_client_factory",
        ":message_passing_qnx_dispatch_engine",
        ":message_passing_qnx_dispatch_server",
    ],
)

# The QNX implementations resolve to nothing on Linux, where the documentation is built.
# Linux-only until unit() can be built on QNX, at which point the QNX branch takes effect.
unit(
    name = "qnx_dispatch_engine",
    scope = [
        "//score/message_passing:__subpackages__",
    ],
    target_compatible_with = ["@platforms//os:linux"],
    tests = [],
    unit_design = ["//score/message_passing/dependability/software_unit_design:qnx_dispatch_engine_unit_design"],
    visibility = ["//score/message_passing/dependability:__pkg__"],
    implementation = select({
        "@platforms//os:qnx": [
            ":message_passing_qnx_dispatch_engine",
            ":message_passing_timed_command_queue",
        ],
        "//conditions:default": [],
    }),
)

unit(
    name = "qnx_dispatch_client_factory",
    scope = [
        "//score/message_passing:__subpackages__",
    ],
    target_compatible_with = ["@platforms//os:linux"],
    tests = [],
    unit_design = ["//score/message_passing/dependability/software_unit_design:qnx_dispatch_client_factory_unit_design"],
    visibility = ["//score/message_passing/dependability:__pkg__"],
    implementation = select({
        "@platforms//os:qnx": [":message_passing_qnx_dispatch_client_factory"],
        "//conditions:default": [],
    }),
)

unit(
    name = "qnx_dispatch_server",
    scope = [
        "//score/message_passing:__subpackages__",
    ],
    target_compatible_with = ["@platforms//os:linux"],
    tests = [],
    unit_design = ["//score/message_passing/dependability/software_unit_design:qnx_dispatch_server_unit_design"],
    visibility = ["//score/message_passing/dependability:__pkg__"],
    implementation = select({
        "@platforms//os:qnx": [":message_passing_qnx_dispatch_server"],
        "//conditions:default": [],
    }),
)

unit(
    name = "qnx_dispatch_server_factory",
    scope = [
        "//score/message_passing:__subpackages__",
    ],
    target_compatible_with = ["@platforms//os:linux"],
    tests = [],
    unit_design = ["//score/message_passing/dependability/software_unit_design:qnx_dispatch_server_factory_unit_design"],
    visibility = ["//score/message_passing/dependability:__pkg__"],
    implementation = select({
        "@platforms//os:qnx": [":message_passing_qnx_dispatch_server"],
        "//conditions:default": [],
    }),
)

cc_library(
    name = "mock",
    testonly = True,
    srcs = [
        "mock/mocks.cpp",
    ],
    hdrs = [
        "mock/client_connection_mock.h",
        "mock/client_factory_mock.h",
        "mock/server_connection_mock.h",
        "mock/server_factory_mock.h",
        "mock/server_mock.h",
        "mock/shared_resource_engine_mock.h",
    ],
    visibility = ["//visibility:public"],
    deps = [
        ":common_headers",
        "@googletest//:gtest",
    ],
)

cc_unit_test(
    name = "blocking_call_limiter_test",
    srcs = [
        "blocking_call_limiter_test.cpp",
    ],
    deps = [
        ":common_headers",
    ],
)

cc_unit_test(
    name = "client_connection_test",
    srcs = [
        "client_connection_test.cpp",
    ],
    deps = [
        ":message_passing_client_connection",
        ":mock",
    ],
)

cc_unit_test(
    name = "client_connection_lifetime_test",
    srcs = ["client_connection_lifetime_test.cpp"],
    deps = [":message_passing_client_connection"],
)

cc_unit_test(
    name = "client_send_queue_test",
    srcs = ["client_send_queue_test.cpp"],
    deps = [":message_passing_client_connection"],
)

cc_unit_test(
    name = "unix_domain_test",
    srcs = [
        "unix_domain_server_test.cpp",
        "unix_domain_server_to_client_test.cpp",
    ],
    deps = [
        ":message_passing_unix_domain",
    ],
)

cc_unit_test(
    name = "qnx_dispatch_test",
    srcs = [
        "dispatch_thread_runner_test.cpp",
        "qnx_dispatch_blocking_call_test.cpp",
        "qnx_dispatch_engine_test.cpp",
        "qnx_dispatch_mocked_server_test.cpp",
        "qnx_dispatch_server_test.cpp",
        "qnx_dispatch_server_to_client_test.cpp",
        "resource_manager_fixture_base.h",
    ],
    target_compatible_with = ["@platforms//os:qnx"],
    visibility = ["//score/message_passing/dependability:__pkg__"],
    deps = [
        ":message_passing_qnx_dispatch",
        "@score_baselibs//score/concurrency",
        "@score_baselibs//score/os/mocklib:fcntl_mock",
        "@score_baselibs//score/os/mocklib:sys_uio_mock",
        "@score_baselibs//score/os/mocklib:unistd_mock",
        "@score_baselibs//score/os/mocklib/qnx:channel_mock",
        "@score_baselibs//score/os/mocklib/qnx:dispatch_mock",
        "@score_baselibs//score/os/mocklib/qnx:iofunc_mock",
        "@score_baselibs//score/os/mocklib/qnx:timer_mock",
        "@score_baselibs//score/os/utils/mocklib:signal_mock",
    ],
)

cc_unit_test(
    name = "qnx_resource_path_test",
    srcs = [
        "qnx_resource_path_test.cpp",
    ],
    deps = [
        ":qnx_resource_path",
    ],
)

cc_unit_test(
    name = "timed_command_queue_test",
    srcs = [
        "timed_command_queue_test.cpp",
    ],
    deps = [
        ":message_passing_timed_command_queue",
    ],
)
