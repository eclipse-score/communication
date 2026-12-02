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

cc_unit_test(
    name = "offset_ptr_test",
    srcs = [
        "assignment_test.cpp",
        "bool_ops_test.cpp",
        "compare_test.cpp",
        "construction_test.cpp",
        "index_dereference_test.cpp",
        "misc_test.cpp",
    ],
    deps = [
        "//score/memory/shared:offset_ptr",
        "//score/memory/shared/test:offset_ptr_test_resources",
    ],
)

cc_unit_test(
    name = "offset_ptr_precondition_violation_test",
    srcs = [
        "arithmetic_test.cpp",
        "bounds_check_test.cpp",
        "copying_offset_ptr_bounds_check_test.cpp",
    ],
    features = [
        # These tests catch exceptions instead of using gtest EXPECT_DEATH so we disable aborts_upon_exception.
        "-aborts_upon_exception",
    ],
    deps = [
        "//score/memory/shared:offset_ptr",
        "//score/memory/shared/test:bounds_check_memory_pool",
        "@score_baselibs//score/language/futurecpp:futurecpp_test_support",
    ],
)

test_suite(
    name = "cpp_tests",
    tags = ["cpp"],
    visibility = ["//:__pkg__"],
)
