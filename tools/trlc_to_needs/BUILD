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

load("@rules_python//python:defs.bzl", "py_binary", "py_test")

exports_files(["metamodel.yaml"], visibility = ["//visibility:public"])

py_binary(
    name = "native_needs",
    srcs = ["native_needs.py"],
    main = "native_needs.py",
    visibility = ["//visibility:public"],
)

py_test(
    name = "native_needs_test",
    size = "small",
    srcs = ["native_needs.py", "native_needs_test.py"],
    imports = ["."],
    main = "native_needs_test.py",
)

py_binary(
    name = "trlc_to_needs",
    srcs = ["trlc_to_needs.py"],
    main = "trlc_to_needs.py",
    visibility = ["//visibility:public"],
    deps = [
        "@trlc//tools/trlc_rst:trlc_rst_lib",
        "@trlc//trlc",
    ],
)

py_test(
    name = "trlc_to_needs_test",
    size = "small",
    srcs = [
        "trlc_to_needs.py",
        "trlc_to_needs_test.py",
    ],
    imports = ["."],
    main = "trlc_to_needs_test.py",
    deps = [
        "@trlc//tools/trlc_rst:trlc_rst_lib",
        "@trlc//trlc",
    ],
)
