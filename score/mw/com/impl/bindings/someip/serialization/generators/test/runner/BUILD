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

load("@rules_python//python:defs.bzl", "py_test")
load("//score/mw/com/impl/bindings/someip/serialization/generators:generator.bzl", "score_someip_cpp_artifacts_gen", "score_someip_cpp_serializer_library")

py_test(
    name = "generator_runner_unit_test",
    size = "small",
    srcs = ["generator_runner_test.py"],
    data = [
        ":deployment_only",
        ":design_only_automatic",
        ":design_only_explicit",
        ":regular_automatic",
        ":regular_datatypes",
        ":regular_interface_serializers",
        "//score/mw/com/impl/bindings/someip/serialization/generators:generator_runner",
    ],
    legacy_create_init = False,
    main = "generator_runner_test.py",
    deps = [
        "//score/mw/com/impl/bindings/someip/serialization/generators/src:generator_runner_lib",
        "@score_inc_ecu_model//score/ecu_model",
        "@score_inc_ecu_model//score/ecu_model/communication",
        "@score_inc_ecu_model//score/ecu_model/data_types",
    ],
)

score_someip_cpp_artifacts_gen(
    name = "design_only_automatic",
    testonly = True,
    franca_srcs = ["macro_test.fidl"],
    interface_design_only = True,
    visibility = ["//visibility:private"],
)

score_someip_cpp_artifacts_gen(
    name = "design_only_explicit",
    testonly = True,
    franca_srcs = ["macro_test.fidl"],
    interface_design_only = True,
    submodule = "datatypes",
    visibility = ["//visibility:private"],
)

score_someip_cpp_artifacts_gen(
    name = "regular_automatic",
    testonly = True,
    franca_srcs = [
        "macro_test.fidl",
        "macro_test.cdepl",
    ],
    visibility = ["//score/mw/com/impl/bindings/someip/serialization/generators/test/serializers:__pkg__"],
)

score_someip_cpp_artifacts_gen(
    name = "regular_datatypes",
    testonly = True,
    franca_srcs = [
        "macro_test.fidl",
        "macro_test.cdepl",
    ],
    submodule = "datatypes",
    visibility = ["//visibility:private"],
)

score_someip_cpp_artifacts_gen(
    name = "regular_interface_serializers",
    testonly = True,
    franca_srcs = [
        "macro_test.fidl",
        "macro_test.cdepl",
    ],
    submodule = "interface_serializers",
    visibility = ["//visibility:private"],
)

score_someip_cpp_artifacts_gen(
    name = "deployment_only",
    testonly = True,
    franca_srcs = ["macro_test.cdepl"],
    interface_depl_only = True,
    model_pickles = [":design_only_automatic_interface_definitions"],
    visibility = ["//visibility:private"],
)

score_someip_cpp_serializer_library(
    name = "libfranca_complete.so",
    testonly = True,
    artifacts = ":regular_automatic",
    visibility = ["//score/mw/com/impl/bindings/someip/serialization/generators/test/serializers:__pkg__"],
)

score_someip_cpp_serializer_library(
    name = "libfranca_deployment.so",
    testonly = True,
    artifacts = ":deployment_only",
    visibility = ["//score/mw/com/impl/bindings/someip/serialization/generators/test/serializers:__pkg__"],
)
