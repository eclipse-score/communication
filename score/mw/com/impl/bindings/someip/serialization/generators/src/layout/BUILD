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
    name = "element_layout",
    srcs = ["element_layout.py"],
    visibility = ["//score/mw/com/impl/bindings/someip/serialization/generators:__subpackages__"],
)

py_library(
    name = "layout_calculator",
    srcs = ["layout_calculator.py"],
    visibility = ["//score/mw/com/impl/bindings/someip/serialization/generators:__subpackages__"],
    deps = [
        ":element_layout",
        "@score_baselibs//score/generators/cpp_datatypes/common:array_bounds",
        "@score_inc_ecu_model//score/ecu_model/communication",
        "@score_inc_ecu_model//score/ecu_model/data_types",
    ],
)

py_library(
    name = "header_renderer",
    srcs = ["header_renderer.py"],
    data = ["templates/layout_configs.h.j2"],
    visibility = ["//score/mw/com/impl/bindings/someip/serialization/generators:__subpackages__"],
    deps = [
        ":element_layout",
        "@score_baselibs//score/generators/cpp_datatypes/common:common_utils",
        "@score_baselibs//score/generators/cpp_datatypes/common:template_renderer",
    ],
)

py_library(
    name = "layout_json_renderer",
    srcs = ["layout_json_renderer.py"],
    visibility = ["//score/mw/com/impl/bindings/someip/serialization/generators:__subpackages__"],
    deps = [
        ":element_layout",
        "@score_baselibs//score/generators/cpp_datatypes/common:common_utils",
        "@score_inc_ecu_model//score/ecu_model/communication",
    ],
)
