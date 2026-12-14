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

load("@rules_cc//cc:defs.bzl", "cc_binary", "cc_library")
load("//quality/unit_testing:unit_testing.bzl", "cc_unit_test")

# SOME/IP deployment model, its LoLa derivation and the application configuration protocol (no mw::com runtime).
cc_library(
    name = "deployment",
    srcs = [
        "app_configuration_protocol.cpp",
        "deployment_file.cpp",
        "lola_add_on.cpp",
        "service_deployment.cpp",
    ],
    hdrs = [
        "app_configuration_protocol.h",
        "deployment_file.h",
        "lola_add_on.h",
        "service_deployment.h",
    ],
    visibility = ["//score/someip:__subpackages__"],
    deps = [
        "//score/someip/routing_module/lola_mapping",
        "@score_baselibs//score/json",
        "@score_baselibs//score/language/futurecpp",
    ],
)

# Application side: guarded merge of LoLa add-ons into the mw::com runtime.
cc_library(
    name = "lola_configuration",
    srcs = ["lola_configuration.cpp"],
    hdrs = ["lola_configuration.h"],
    visibility = ["//score/someip:__subpackages__"],
    deps = [
        ":deployment",
        "//score/mw/com",
        "@score_baselibs//score/json",
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/mw/log",
    ],
)

cc_binary(
    name = "module_config_generator",
    srcs = ["module_config_generator.cpp"],
    visibility = ["//score/someip:__subpackages__"],
    deps = [":deployment"],
)

cc_unit_test(
    name = "lola_add_on_test",
    srcs = ["lola_add_on_test.cpp"],
    deps = [":deployment"],
)

cc_unit_test(
    name = "service_deployment_test",
    srcs = ["service_deployment_test.cpp"],
    deps = [":deployment"],
)

cc_unit_test(
    name = "app_configuration_protocol_test",
    srcs = ["app_configuration_protocol_test.cpp"],
    deps = [":deployment"],
)

cc_unit_test(
    name = "deployment_file_test",
    srcs = ["deployment_file_test.cpp"],
    deps = [":deployment"],
)

cc_unit_test(
    name = "lola_configuration_test",
    srcs = ["lola_configuration_test.cpp"],
    deps = [":lola_configuration"],
)

# One mw::com runtime per process: the application path and the module path need separate test binaries.
cc_unit_test(
    name = "lola_configuration_runtime_test",
    srcs = ["lola_configuration_runtime_test.cpp"],
    deps = [
        ":lola_configuration",
        "//score/mw/com",
        "//score/someip/routing_module/lola_mapping",
        "@score_baselibs//score/filesystem",
    ],
)

cc_unit_test(
    name = "module_configuration_runtime_test",
    srcs = ["module_configuration_runtime_test.cpp"],
    deps = [
        ":deployment",
        "//score/mw/com",
        "//score/someip/routing_module/lola_mapping",
        "@score_baselibs//score/filesystem",
    ],
)
