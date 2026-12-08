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

load("@rules_python//python:defs.bzl", "py_library")

py_library(
    name = "visitor_renderer",
    srcs = ["visitor_renderer.py"],
    data = [
        "templates/datatype_visitor.h.j2",
        "templates/license_header.j2",
    ],
    visibility = ["//score/mw/com/impl/bindings/someip/serialization/generators:__subpackages__"],
    deps = [
        "@score_baselibs//score/generators/cpp_datatypes/common:common_utils",
        "@score_baselibs//score/generators/cpp_datatypes/common:template_renderer",
        "@score_baselibs//score/generators/cpp_datatypes/datatypes:cpp_model",
    ],
)

py_library(
    name = "cpp_model",
    srcs = ["cpp_model.py"],
    visibility = ["//score/mw/com/impl/bindings/someip/serialization/generators:__subpackages__"],
    deps = [
        "//score/mw/com/impl/bindings/someip/serialization/generators/src/layout:element_layout",
        "@score_baselibs//score/generators/cpp_datatypes/datatypes:cpp_type_registry",
    ],
)

py_library(
    name = "header_renderer",
    srcs = ["header_renderer.py"],
    data = [
        "templates/license_header.j2",
        "templates/runtime_layout.h.j2",
        "templates/runtime_layout_nodes.j2",
        "templates/serializer.cpp.j2",
        "templates/serializer.h.j2",
        "templates/serializer_abi.cpp.j2",
        "templates/serializer_exports.lds.j2",
    ],
    visibility = ["//score/mw/com/impl/bindings/someip/serialization/generators:__subpackages__"],
    deps = [
        ":cpp_model",
        "@score_baselibs//score/generators/cpp_datatypes/common:common_utils",
        "@score_baselibs//score/generators/cpp_datatypes/common:template_renderer",
    ],
)

py_library(
    name = "serializer_collector",
    srcs = ["serializer_collector.py"],
    visibility = ["//score/mw/com/impl/bindings/someip/serialization/generators:__subpackages__"],
    deps = [
        "@score_inc_ecu_model//score/ecu_model",
        "@score_inc_ecu_model//score/ecu_model/communication",
    ],
)

py_library(
    name = "serializer_generator",
    srcs = ["serializer_generator.py"],
    visibility = ["//score/mw/com/impl/bindings/someip/serialization/generators:__subpackages__"],
    deps = [
        ":cpp_model",
        ":header_renderer",
        ":serializer_collector",
        ":visitor_renderer",
        "//score/mw/com/impl/bindings/someip/serialization/generators/src/layout:element_layout",
        "//score/mw/com/impl/bindings/someip/serialization/generators/src/layout:header_renderer",
        "//score/mw/com/impl/bindings/someip/serialization/generators/src/layout:layout_calculator",
        "//score/mw/com/impl/bindings/someip/serialization/generators/src/layout:layout_json_renderer",
        "@score_baselibs//score/generators/cpp_datatypes/common:common_utils",
        "@score_baselibs//score/generators/cpp_datatypes/common:output_writer",
        "@score_baselibs//score/generators/cpp_datatypes/datatypes:cpp_model",
        "@score_baselibs//score/generators/cpp_datatypes/datatypes:cpp_type_registry",
        "@score_baselibs//score/generators/cpp_datatypes/datatypes:datatype_utils",
        "@score_baselibs//score/generators/cpp_datatypes/datatypes:header_renderer",
        "@score_inc_ecu_model//score/ecu_model",
        "@score_inc_ecu_model//score/ecu_model/communication",
        "@score_inc_ecu_model//score/ecu_model/data_types",
    ],
)
