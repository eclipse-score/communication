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
    name = "generator_runner_lib",
    srcs = ["generator_runner.py"],
    visibility = ["//score/mw/com/impl/bindings/someip/serialization/generators:__subpackages__"],
    deps = [
        "//score/mw/com/impl/bindings/someip/serialization/generators/src/serializers:serializer_generator",
        "@score_baselibs//score/generators/cpp_datatypes/datatypes:datatype_generator",
    ],
)
