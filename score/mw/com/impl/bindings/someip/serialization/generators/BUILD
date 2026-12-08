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

load("@rules_python//python:defs.bzl", "py_binary")

exports_files(
    ["generator.bzl"],
    visibility = ["//visibility:public"],
)

py_binary(
    name = "generator_runner",
    srcs = [],
    legacy_create_init = False,
    main_module = "score.mw.com.impl.bindings.someip.serialization.generators.src.generator_runner",
    python_version = "3.12",
    visibility = ["//score/mw/com/impl/bindings/someip/serialization/generators:__subpackages__"],
    deps = [
        "//score/mw/com/impl/bindings/someip/serialization/generators/src:generator_runner_lib",
        "@score_inc_ecu_model//score/ecu_model:parsed_file_graph",
        "@score_inc_ecu_model//score/ecu_model/architecture",
        "@score_inc_ecu_model//score/ecu_model/communication",
        "@score_inc_ecu_model//score/ecu_model/data_types",
        "@score_inc_ecu_model//score/parsers/franca_parser/model",
    ],
)
