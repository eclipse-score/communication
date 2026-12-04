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

load("@rules_cc//cc:defs.bzl", "cc_library")
load("//quality/unit_testing:unit_testing.bzl", "cc_unit_test")

package(
    default_visibility = ["//score/mw/com:__subpackages__"],
)

cc_library(
    name = "serializer_errc",
    srcs = ["serializer_errc.cpp"],
    hdrs = ["serializer_errc.h"],
    deps = [
        "@score_baselibs//score/result",
    ],
)

# ABI-stable interface implemented by every generated serializer.
cc_library(
    name = "i_serializer",
    hdrs = ["i_serializer.h"],
    deps = [
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/result",
    ],
)

# Descriptor of the build environment a library was compiled in.
cc_library(
    name = "serializer_abi_info",
    hdrs = ["serializer_abi_info.h"],
    deps = [
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/result",
    ],
)

# Binary contract between mw::com and a generated serialization library. Both sides depend on it: the library
# to export its descriptor and entry points, mw::com to verify them.
cc_library(
    name = "serializer_abi",
    hdrs = ["serializer_abi.h"],
    deps = [
        ":i_serializer",
        "@score_baselibs//score/language/safecpp/string_view:zstring_view",
    ],
)

cc_library(
    name = "serializer_deleter",
    hdrs = ["serializer_deleter.h"],
    deps = [
        ":i_serializer",
        ":serializer_abi",
    ],
)

cc_library(
    name = "typed_serializer",
    srcs = ["typed_serializer.cpp"],
    hdrs = ["typed_serializer.h"],
    deps = [
        ":i_serializer",
        ":serializer_deleter",
        ":serializer_errc",
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/result",
    ],
)

cc_library(
    name = "serializer_library",
    srcs = ["serializer_library.cpp"],
    hdrs = ["serializer_library.h"],
    deps = [
        ":i_serializer",
        ":serializer_abi",
        ":serializer_abi_info",
        ":serializer_deleter",
        ":serializer_errc",
        ":typed_serializer",
        "@score_baselibs//score/language/safecpp/string_view:zstring_view",
        "@score_baselibs//score/result",
    ],
)

cc_unit_test(
    name = "serializer_abi_info_test",
    srcs = ["serializer_abi_info_test.cpp"],
    deps = [
        ":serializer_abi_info",
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/result",
    ],
)

cc_unit_test(
    name = "typed_serializer_test",
    srcs = ["typed_serializer_test.cpp"],
    deps = [
        ":serializer_errc",
        ":typed_serializer",
        "@score_baselibs//score/result",
    ],
)

cc_unit_test(
    name = "serializer_library_test",
    srcs = ["serializer_library_test.cpp"],
    deps = [
        ":serializer_errc",
        ":serializer_library",
        "@score_baselibs//score/result",
    ],
)
