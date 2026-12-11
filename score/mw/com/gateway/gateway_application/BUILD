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
load("@rules_python//sphinxdocs:sphinx_docs_library.bzl", "sphinx_docs_library")
load("//quality/unit_testing:unit_testing.bzl", "cc_unit_test")

package(
    default_visibility = ["//score/mw/com/gateway:__subpackages__"],
)

cc_library(
    name = "gateway_application",
    srcs = ["gateway_application.cpp"],
    hdrs = ["gateway_application.h"],
    implementation_deps = [
        ":gateway_error",
        "//score/mw/com/gateway/transport_layer:transport_factory",
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/mw/log",
    ],
    visibility = [
        "//score/mw/com/gateway:__subpackages__",
    ],
    deps = [
        ":gateway_core",
        "//score/mw/com:types",
        "//score/mw/com/gateway/gateway_application/configuration:gateway_configuration",
        "//score/mw/com/gateway/transport_layer:transport",
        "@score_baselibs//score/language/safecpp/scoped_function:move_only_scoped_function",
        "@score_baselibs//score/language/safecpp/scoped_function:scope",
    ],
)

cc_library(
    name = "gateway_core",
    srcs = ["gateway_core.cpp"],
    hdrs = ["gateway_core.h"],
    visibility = [
        "//score/mw/com/gateway:__subpackages__",
    ],
    deps = [
        "//score/mw/com:types",
        "//score/mw/com/gateway/transport_layer:transport",
        "//score/mw/com/impl:service_element_type",
        "@score_baselibs//score/result",
    ],
)

cc_library(
    name = "gateway_error",
    srcs = ["gateway_error.cpp"],
    hdrs = ["gateway_error.h"],
    visibility = [
        "//score/mw/com/gateway:__subpackages__",
    ],
    deps = ["@score_baselibs//score/result"],
)

cc_unit_test(
    name = "gateway_error_test",
    srcs = ["gateway_error_test.cpp"],
    deps = [
        ":gateway_error",
        "@score_baselibs//score/result",
    ],
)

cc_unit_test(
    name = "gateway_application_test",
    srcs = ["gateway_application_test.cpp"],
    deps = [
        ":gateway_application",
        ":gateway_error",
        "//score/mw/com/gateway/gateway_application/configuration:gateway_configuration",
        "//score/mw/com/gateway/transport_layer:transport_mock",
        "//score/mw/com/impl:find_service_handle",
        "//score/mw/com/impl:find_service_handler",
        "//score/mw/com/impl:handle_type",
        "//score/mw/com/impl:instance_identifier",
        "//score/mw/com/impl:instance_specifier",
        "//score/mw/com/impl:runtime_mock",
        "//score/mw/com/impl:scoped_event_receive_handler",
        "//score/mw/com/impl:service_discovery_client_mock",
        "//score/mw/com/impl:service_discovery_mock",
        "//score/mw/com/impl:service_element_type",
        "//score/mw/com/impl:subscription_state",
        "//score/mw/com/impl/bindings/mock_binding",
        "//score/mw/com/impl/configuration:lola_service_instance_deployment",
        "//score/mw/com/impl/plumbing:skeleton_binding_factory_mock",
        "//score/mw/com/impl/test:binding_factory_resources",
        "//score/mw/com/impl/test:dummy_instance_identifier_builder",
        "//score/mw/com/impl/test:runtime_mock_guard",
        "@googletest//:gtest",
        "@score_baselibs//score/memory:data_type_size_info",
        "@score_baselibs//score/result",
    ],
)

cc_library(
    name = "gateway_core_mock",
    srcs = ["gateway_core_mock.cpp"],
    hdrs = ["gateway_core_mock.h"],
    visibility = [
        "//score/mw/com/gateway:__subpackages__",
    ],
    deps = [
        ":gateway_core",
        "@googletest//:gtest",
    ],
)

# Ready-to-use main loop of a gateway application: parses the gateway configuration, sets up and starts the
# GatewayApplication and blocks until a shutdown is requested. Public, so that integrators can build their own gateway
# binary (with their own main(), e.g. for lifecycle reporting) on top of it. Used by the tutorial's example gateway
# (//score/mw/com/doc/tutorial/chapter_14).
cc_library(
    name = "gateway_application_runner",
    srcs = ["gateway_application_runner.cpp"],
    hdrs = ["gateway_application_runner.h"],
    visibility = ["//visibility:public"],
    deps = [
        ":gateway_application",
        "//score/mw/com/gateway/gateway_application/configuration:gateway_config_parser",
        "@score_baselibs//score/mw/log",
    ],
)

# gateway_application_runner.cpp is literalincluded by the tutorial (chapter 14).
exports_files(
    ["gateway_application_runner.cpp"],
    visibility = ["//score/mw/com/doc/tutorial:__pkg__"],
)

sphinx_docs_library(
    name = "gateway_application_runner_cpp_doc",
    srcs = ["gateway_application_runner.cpp"],
    prefix = "score/mw/com/gateway/gateway_application/",
    visibility = ["//docs/sphinx:__pkg__"],
)
