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

load("@rules_cc//cc:defs.bzl", "cc_library", "cc_shared_library")
load("//quality/unit_testing:unit_testing.bzl", "cc_unit_test")
load("//score/mw/com/flags:flags.bzl", "SOMEIP_ENABLED_ONLY")

package(
    default_visibility = ["//score/mw/com:__subpackages__"],
)

# The serialization is only used by the SOME/IP binding. The libraries below are skipped if SOME/IP support is
# disabled, and so are the test fixtures and unit tests that depend on them.

cc_library(
    name = "serializer_errc",
    srcs = ["serializer_errc.cpp"],
    hdrs = ["serializer_errc.h"],
    target_compatible_with = SOMEIP_ENABLED_ONLY,
    visibility = ["//visibility:public"],
    deps = [
        "@score_baselibs//score/result",
    ],
)

# ABI-stable interface implemented by every generated serializer.
cc_library(
    name = "i_serializer",
    hdrs = ["i_serializer.h"],
    target_compatible_with = SOMEIP_ENABLED_ONLY,
    visibility = ["//visibility:public"],
    deps = [
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/result",
    ],
)

# Descriptor of the build environment a library was compiled in.
cc_library(
    name = "serializer_abi_info",
    hdrs = ["serializer_abi_info.h"],
    target_compatible_with = SOMEIP_ENABLED_ONLY,
    visibility = ["//visibility:public"],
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
    target_compatible_with = SOMEIP_ENABLED_ONLY,
    visibility = ["//visibility:public"],
    deps = [
        ":i_serializer",
        "@score_baselibs//score/language/safecpp/string_view:zstring_view",
    ],
)

cc_library(
    name = "serializer_deleter",
    hdrs = ["serializer_deleter.h"],
    target_compatible_with = SOMEIP_ENABLED_ONLY,
    deps = [
        ":i_serializer",
        ":serializer_abi",
    ],
)

cc_library(
    name = "typed_serializer",
    srcs = ["typed_serializer.cpp"],
    hdrs = ["typed_serializer.h"],
    target_compatible_with = SOMEIP_ENABLED_ONLY,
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
    target_compatible_with = SOMEIP_ENABLED_ONLY,
    visibility = [
        "//score/generators/test/serializers:__pkg__",
        "//score/mw/com:__subpackages__",
    ],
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

# Test fixture: a valid serialization library for std::uint32_t, loaded by serializer_library_test.
cc_library(
    name = "test_serializer_library",
    testonly = True,
    srcs = ["test_serializer_library.cpp"],
    deps = [
        ":i_serializer",
        ":serializer_abi",
        ":serializer_abi_info",
        ":serializer_errc",
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/result",
    ],
    alwayslink = True,
)

# The version script restricts the exported symbols to the ones that SerializerLibrary resolves with dlsym.
cc_shared_library(
    name = "mwcom_serializer_test",
    testonly = True,
    additional_linker_inputs = ["test_serializer_exports.lds"],
    shared_lib_name = "libmwcom_serializer_test.so",
    user_link_flags = ["-Wl,--version-script=$(location :test_serializer_exports.lds)"],
    deps = [
        ":serializer_errc",
        ":test_serializer_library",
    ],
)

# The library as plain file. The runfiles of a cc_shared_library also contain its symlink in _solib, which collides
# with the library itself in the flat library directory of the QNX test runner.
filegroup(
    name = "loadable_test_libraries",
    testonly = True,
    srcs = [":mwcom_serializer_test"],
    output_group = "main_shared_library_output",
)

cc_unit_test(
    name = "serializer_library_test",
    srcs = ["serializer_library_test.cpp"],
    data = [":loadable_test_libraries"],
    deps = [
        ":serializer_errc",
        ":serializer_library",
        "@bazel_tools//tools/cpp/runfiles",
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/result",
    ],
)
