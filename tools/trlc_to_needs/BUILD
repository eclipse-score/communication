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

py_binary(
    name = "trlc_to_needs",
    srcs = ["trlc_to_needs.py"],
    main = "trlc_to_needs.py",
    visibility = ["//visibility:public"],
    deps = ["@trlc//trlc"],
)

py_test(
    name = "trlc_to_needs_test",
    size = "small",
    srcs = [
        "trlc_to_needs.py",
        "trlc_to_needs_test.py",
    ],
    main = "trlc_to_needs_test.py",
    deps = ["@trlc//trlc"],
)
