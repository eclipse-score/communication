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

load("@rules_cc//cc:defs.bzl", "cc_test")
load("@rules_python//python:defs.bzl", "py_binary", "py_test")
load("@score_baselibs//score/generators/cpp_datatypes:generator.bzl", "score_cpp_datatype_library")
load("//score/mw/com/impl/bindings/someip/serialization/generators:generator.bzl", "score_someip_cpp_serializer_library")
load(":test_artifacts.bzl", "score_someip_cpp_test_artifacts_gen")
load(":visitor_test_artifacts.bzl", "visitor_test_artifacts")

py_binary(
    name = "create_test_model",
    testonly = True,
    srcs = ["create_test_model.py"],
    legacy_create_init = False,
    deps = [
        "//score/mw/com/impl/bindings/someip/serialization/generators/src/serializers:serializer_generator",
        "@score_baselibs//score/generators/cpp_datatypes/datatypes:datatype_utils",
        "@score_baselibs//score/generators/cpp_datatypes/test/datatypes/integration:test_model_lib",
        "@score_inc_ecu_model//score/ecu_model",
        "@score_inc_ecu_model//score/ecu_model/communication",
        "@score_inc_ecu_model//score/ecu_model/data_types",
    ],
)

genrule(
    name = "serializer_test_model",
    testonly = True,
    outs = ["serializer_test_model.pkl"],
    cmd = "$(location :create_test_model) --with-services --output $@",
    tools = [":create_test_model"],
)

py_test(
    name = "datatype_visitor_unit_test",
    size = "small",
    srcs = ["datatype_visitor_test.py"],
    legacy_create_init = False,
    main = "datatype_visitor_test.py",
    deps = [
        "//score/mw/com/impl/bindings/someip/serialization/generators/src/serializers:serializer_generator",
        "@score_baselibs//score/generators/cpp_datatypes/datatypes:datatype_utils",
        "@score_inc_ecu_model//score/ecu_model",
        "@score_inc_ecu_model//score/ecu_model/data_types",
    ],
)

py_test(
    name = "serializer_generator_unit_test",
    size = "small",
    srcs = ["serializer_generator_test.py"],
    legacy_create_init = False,
    main = "serializer_generator_test.py",
    deps = [
        "//score/mw/com/impl/bindings/someip/serialization/generators/src/layout:element_layout",
        "//score/mw/com/impl/bindings/someip/serialization/generators/src/layout:layout_calculator",
        "//score/mw/com/impl/bindings/someip/serialization/generators/src/layout:layout_json_renderer",
        "//score/mw/com/impl/bindings/someip/serialization/generators/src/serializers:serializer_collector",
        "//score/mw/com/impl/bindings/someip/serialization/generators/src/serializers:serializer_generator",
        "@score_baselibs//score/generators/cpp_datatypes/common:common_utils",
        "@score_baselibs//score/generators/cpp_datatypes/datatypes:datatype_utils",
        "@score_inc_ecu_model//score/ecu_model",
        "@score_inc_ecu_model//score/ecu_model/communication",
        "@score_inc_ecu_model//score/ecu_model/data_types",
    ],
)

visitor_test_artifacts(
    name = "visitor_artifacts",
    testonly = True,
)

score_cpp_datatype_library(
    name = "visitor_headers",
    testonly = True,
    artifacts = ":visitor_artifacts",
    deps = ["@score_baselibs//score/static_reflection_with_serialization/visitor"],
)

cc_test(
    name = "visitor_generated_header_test",
    size = "small",
    srcs = ["visitor_generated_header_test.cpp"],
    copts = ["-std=c++17"],
    deps = [":visitor_headers"],
)

cc_test(
    name = "serializer_generated_header_test",
    size = "small",
    srcs = [
        "serializer_generated_header_test.cpp",
        ":franca_test_headers",
        ":serializer_test_suffixes",
    ],
    args = [
        "$(location :libmwcom_serializer_someip.so)",
        "$(location :libempty_serializers.so)",
        "$(location //score/mw/com/impl/bindings/someip/serialization/generators/test/runner:libfranca_complete.so)",
        "$(location //score/mw/com/impl/bindings/someip/serialization/generators/test/runner:libfranca_deployment.so)",
    ],
    copts = ["-std=c++17"],
    data = [
        ":libempty_serializers.so",
        ":libmwcom_serializer_someip.so",
        "//score/mw/com/impl/bindings/someip/serialization/generators/test/runner:libfranca_complete.so",
        "//score/mw/com/impl/bindings/someip/serialization/generators/test/runner:libfranca_deployment.so",
    ],
    linkopts = ["-ldl"],
    deps = [
        ":serializer_headers",
        ":string_serializer_headers",
        "//score/mw/com/impl/serialization:serializer_errc",
        "//score/mw/com/impl/serialization:serializer_library",
        "@score_baselibs//score/serialization",
    ],
)

score_someip_cpp_test_artifacts_gen(
    name = "serializer_artifacts",
    testonly = True,
    model = ":serializer_test_model",
    submodule = "interface_serializers",
)

score_cpp_datatype_library(
    name = "serializer_headers",
    testonly = True,
    artifacts = ":serializer_artifacts",
    deps = [
        "//score/mw/com/impl/bindings/someip/serialization/strategy:someip_strategy",
        "//score/mw/com/impl/serialization:i_serializer",
        "@score_baselibs//score/serialization",
        "@score_baselibs//score/static_reflection_with_serialization/visitor",
    ],
)

score_someip_cpp_serializer_library(
    name = "libmwcom_serializer_someip.so",
    testonly = True,
    artifacts = ":serializer_artifacts",
    visibility = ["//visibility:private"],
)

genrule(
    name = "serializer_test_suffixes",
    testonly = True,
    srcs = [":serializer_artifacts"],
    outs = ["serializer_test_suffixes.h"],
    cmd = "$(location :create_test_model) --bindings-json $(location :serializer_artifacts)/someip/serialization/member_layouts.json --output $@",
    tools = [":create_test_model"],
)

genrule(
    name = "franca_test_headers",
    testonly = True,
    srcs = ["//score/mw/com/impl/bindings/someip/serialization/generators/test/runner:regular_automatic"],
    outs = [
        "franca_payload.h",
        "franca_serializer_test_suffixes.h",
    ],
    cmd = "cp $(location //score/mw/com/impl/bindings/someip/serialization/generators/test/runner:regular_automatic)/datatype_headers/test/generators/Types/Payload.h $(location :franca_payload.h) && $(location :create_test_model) --bindings-json $(location //score/mw/com/impl/bindings/someip/serialization/generators/test/runner:regular_automatic)/someip/serialization/member_layouts.json --output $(location :franca_serializer_test_suffixes.h)",
    tools = [":create_test_model"],
)

genrule(
    name = "string_serializer_test_model",
    testonly = True,
    outs = ["string_serializer_test_model.pkl"],
    cmd = "$(location :create_test_model) --with-services --with-strings --output $@",
    tools = [":create_test_model"],
)

score_someip_cpp_test_artifacts_gen(
    name = "string_serializer_artifacts",
    testonly = True,
    model = ":string_serializer_test_model",
    submodule = "interface_serializers",
)

score_cpp_datatype_library(
    name = "string_serializer_headers",
    testonly = True,
    artifacts = ":string_serializer_artifacts",
    deps = [
        "//score/mw/com/impl/bindings/someip/serialization/strategy:someip_strategy",
        "//score/mw/com/impl/serialization:i_serializer",
        "@score_baselibs//score/serialization",
        "@score_baselibs//score/static_reflection_with_serialization/visitor",
    ],
)

score_someip_cpp_test_artifacts_gen(
    name = "empty_serializer_artifacts",
    testonly = True,
    model = "@score_baselibs//score/generators/cpp_datatypes/test/datatypes/integration:test_model",
)

score_someip_cpp_serializer_library(
    name = "libempty_serializers.so",
    testonly = True,
    artifacts = ":empty_serializer_artifacts",
    visibility = ["//visibility:private"],
)
