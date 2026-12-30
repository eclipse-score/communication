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

load("@rules_cc//cc:defs.bzl", "cc_binary", "cc_library")
load("//bazel/tools:json_schema_validator.bzl", "validate_json_schema_test")
load("//score/mw/com/test:pkg_application.bzl", "pkg_application")

validate_json_schema_test(
    name = "validate_config_schema",
    json = "config/mw_com_config.json",
    schema = "//score/mw/com:config_schema",
    tags = ["lint"],
)

cc_library(
    name = "test_event_datatype",
    hdrs = ["test_event_datatype.h"],
    deps = [
        "//score/mw/com",
    ],
)

cc_library(
    name = "test_parameters",
    hdrs = ["test_parameters.h"],
)

# Checks that none of the file descriptors opened by the mw::com runtime is inherited by a child process created with
# fork() + execve(), i.e. that every one of them has FD_CLOEXEC set.
# See https://github.com/eclipse-score/communication/issues/1064.
cc_binary(
    name = "close_on_exec_test",
    srcs = ["close_on_exec_test.cpp"],
    features = [
        "aborts_upon_exception",
    ],
    # Relies on the Linux /proc/self/fd and /proc/self/exe entries.
    target_compatible_with = ["@platforms//os:linux"],
    visibility = ["//score/mw/com/test/close_on_exec:__pkg__"],
    deps = [
        ":test_event_datatype",
        ":test_parameters",
        "//score/mw/com",
    ],
)

pkg_application(
    name = "close-on-exec-test-pkg",
    app_name = "CloseOnExecTestApp",
    bin = [":close_on_exec_test"],
    etc = ["config/mw_com_config.json"],
    visibility = [
        "//score/mw/com/test/close_on_exec:__subpackages__",
    ],
)
