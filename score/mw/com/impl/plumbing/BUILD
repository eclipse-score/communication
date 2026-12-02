# *******************************************************************************
# Copyright (c) 2025 Contributors to the Eclipse Foundation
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
load("@score_tooling//bazel/rules/rules_score:rules_score.bzl", "unit")
load("//quality/unit_testing:unit_testing.bzl", "cc_unit_test")
load("//score/mw/com/flags:flags.bzl", "SOMEIP_ENABLED_ONLY", "if_e2e_enabled", "if_someip_enabled")

unit(
    name = "mw_com_binding_factories",
    scope = [],
    tests = [],
    unit_design = [
        "//score/mw/com/impl/plumbing/dependability:unit_design",
    ],
    visibility = ["//score/mw/com/dependability:__pkg__"],
    implementation = [],
)

cc_library(
    name = "plumbing",
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl:__subpackages__",
    ],
    deps = [
        ":binding_runtime_factory",
        ":proxy_binding_factory",
        ":sample_allocatee_ptr",
        ":sample_ptr",
        ":skeleton_binding_factory",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "binding_factory_error",
    srcs = ["binding_factory_error.cpp"],
    hdrs = ["binding_factory_error.h"],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl/plumbing:__subpackages__",
    ],
    deps = [
        "@score_baselibs//score/result",
    ],
)

cc_library(
    name = "skeleton_method_binding_factory",
    srcs = ["skeleton_method_binding_factory.cpp"],
    hdrs = ["skeleton_method_binding_factory.h"],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl:__subpackages__",
    ],
    deps = [
        "skeleton_method_binding_factory_impl",
        ":i_skeleton_method_binding_factory",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "i_skeleton_method_binding_factory",
    srcs = ["i_skeleton_method_binding_factory.cpp"],
    hdrs = ["i_skeleton_method_binding_factory.h"],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl/plumbing:__subpackages__",
    ],
    deps = [
        "//score/mw/com/impl:instance_identifier",
        "//score/mw/com/impl:skeleton_base",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "skeleton_method_binding_factory_impl",
    srcs = ["skeleton_method_binding_factory_impl.cpp"],
    hdrs = ["skeleton_method_binding_factory_impl.h"],
    implementation_deps = [
        "//score/mw/com/impl/bindings/lola",
    ] + if_someip_enabled(["//score/mw/com/impl/bindings/someip"]),
    tags = ["FFI"],
    deps = [
        ":i_skeleton_method_binding_factory",
        ":skeleton_service_element_binding_factory_impl",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "skeleton_method_binding_factory_mock",
    testonly = True,
    srcs = ["skeleton_method_binding_factory_mock.cpp"],
    hdrs = ["skeleton_method_binding_factory_mock.h"],
    visibility = [
        "//score/mw/com/impl:__subpackages__",
    ],
    deps = [
        ":i_skeleton_method_binding_factory",
        "@googletest//:gtest",
    ],
)

cc_unit_test(
    name = "skeleton_method_binding_factory_test",
    srcs = [
        "skeleton_method_binding_factory_test.cpp",
    ],
    features = [
        # These tests catch exceptions instead of using gtest EXPECT_DEATH so we disable aborts_upon_exception.
        "-aborts_upon_exception",
    ],
    deps = [
        ":skeleton_method_binding_factory",
        "//score/mw/com/impl/bindings/lola/test:skeleton_test_resources",
        "//score/mw/com/impl/bindings/mock_binding",
        "//score/mw/com/impl/configuration/test:configuration_store",
        "//score/mw/com/impl/test:dummy_instance_identifier_builder",
        "@score_baselibs//score/language/futurecpp:futurecpp_test_support",
    ],
)

cc_library(
    name = "binding_runtime_factory",
    srcs = ["binding_runtime_factory.cpp"],
    hdrs = ["binding_runtime_factory.h"],
    implementation_deps = [
        "@score_baselibs//score/language/futurecpp",
    ],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl/plumbing:__subpackages__",
    ],
    deps = [
        "//score/mw/com/impl:instance_identifier",
        "//score/mw/com/impl/bindings/lola",
        "//score/mw/com/impl/configuration",
        "@score_baselibs//score/concurrency:executor",
    ] + if_someip_enabled(["//score/mw/com/impl/bindings/someip"]),
)

cc_library(
    name = "generic_proxy_event_binding_factory_mock",
    testonly = True,
    srcs = ["generic_proxy_event_binding_factory_mock.cpp"],
    hdrs = ["generic_proxy_event_binding_factory_mock.h"],
    visibility = [
        "//score/mw/com/impl:__subpackages__",
    ],
    deps = [
        ":i_generic_proxy_event_binding_factory",
        "@googletest//:gtest",
    ],
)

cc_library(
    name = "generic_proxy_event_binding_factory",
    srcs = ["generic_proxy_event_binding_factory.cpp"],
    hdrs = ["generic_proxy_event_binding_factory.h"],
    implementation_deps = [":proxy_event_binding_factory_impl"],
    tags = ["FFI"],
    deps = [
        ":i_generic_proxy_event_binding_factory",
        "//score/mw/com/impl:generic_proxy_event_binding",
        "//score/mw/com/impl:handle_type",
        "//score/mw/com/impl:proxy_binding",
        "//score/mw/com/impl:service_element_type",
    ],
)

cc_library(
    name = "i_generic_proxy_event_binding_factory",
    srcs = ["i_generic_proxy_event_binding_factory.cpp"],
    hdrs = ["i_generic_proxy_event_binding_factory.h"],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl/plumbing:__subpackages__",
    ],
    deps = [
        "//score/mw/com/impl:generic_proxy_event_binding",
        "//score/mw/com/impl:handle_type",
        "//score/mw/com/impl:proxy_binding",
        "//score/mw/com/impl:service_element_type",
        "@score_baselibs//score/result",
    ],
)

cc_library(
    name = "i_proxy_binding_factory",
    srcs = ["i_proxy_binding_factory.cpp"],
    hdrs = ["i_proxy_binding_factory.h"],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl/plumbing:__subpackages__",
    ],
    deps = [
        "//score/mw/com/impl:handle_type",
        "//score/mw/com/impl:instance_identifier",
        "//score/mw/com/impl:proxy_binding",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "i_proxy_event_binding_factory",
    srcs = ["i_proxy_event_binding_factory.cpp"],
    hdrs = ["i_proxy_event_binding_factory.h"],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl/plumbing:__subpackages__",
    ],
    deps = [
        "//score/mw/com/impl:handle_type",
        "//score/mw/com/impl:proxy_binding",
        "//score/mw/com/impl:proxy_event_binding",
        "@score_baselibs//score/memory:data_type_size_info",
        "@score_baselibs//score/result",
    ],
)

cc_library(
    name = "i_proxy_field_binding_factory",
    srcs = ["i_proxy_field_binding_factory.cpp"],
    hdrs = ["i_proxy_field_binding_factory.h"],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl/plumbing:__subpackages__",
    ],
    deps = [
        "//score/mw/com/impl:instance_identifier",
        "//score/mw/com/impl:proxy_base",
        "//score/mw/com/impl/methods:proxy_method_binding",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "i_proxy_method_binding_factory",
    srcs = ["i_proxy_method_binding_factory.cpp"],
    hdrs = ["i_proxy_method_binding_factory.h"],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl/plumbing:__subpackages__",
    ],
    deps = [
        "//score/mw/com/impl:instance_identifier",
        "//score/mw/com/impl:proxy_base",
        "//score/mw/com/impl/methods:proxy_method_binding",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "i_skeleton_binding_factory",
    srcs = ["i_skeleton_binding_factory.cpp"],
    hdrs = ["i_skeleton_binding_factory.h"],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl/plumbing:__subpackages__",
    ],
    deps = [
        "//score/mw/com/impl:instance_identifier",
        "//score/mw/com/impl:skeleton_binding",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "i_skeleton_event_binding_factory",
    srcs = ["i_skeleton_event_binding_factory.cpp"],
    hdrs = ["i_skeleton_event_binding_factory.h"],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl/plumbing:__subpackages__",
    ],
    deps = [
        "//score/mw/com/impl:instance_identifier",
        "//score/mw/com/impl:skeleton_base",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "i_skeleton_field_binding_factory",
    srcs = ["i_skeleton_field_binding_factory.cpp"],
    hdrs = ["i_skeleton_field_binding_factory.h"],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl/plumbing:__subpackages__",
    ],
    deps = [
        "//score/mw/com/impl:field_tags_store",
        "//score/mw/com/impl:instance_identifier",
        "//score/mw/com/impl:skeleton_base",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "proxy_binding_factory_impl",
    srcs = ["proxy_binding_factory_impl.cpp"],
    hdrs = ["proxy_binding_factory_impl.h"],
    implementation_deps = [
        "//score/mw/com/impl/bindings/lola",
    ] + if_someip_enabled(["//score/mw/com/impl/bindings/someip"]),
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl/plumbing:__subpackages__",
    ],
    deps = [
        ":binding_factory_error",
        ":i_proxy_binding_factory",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "lola_proxy_element_building_blocks",
    srcs = ["lola_proxy_element_building_blocks.cpp"],
    hdrs = ["lola_proxy_element_building_blocks.h"],
    implementation_deps = [
        "@score_baselibs//score/language/futurecpp",
    ],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl/plumbing:__subpackages__",
    ],
    deps = [
        ":binding_factory_error",
        "//score/mw/com/impl:handle_type",
        "//score/mw/com/impl:proxy_binding",
        "//score/mw/com/impl:service_element_type",
        "//score/mw/com/impl/bindings/lola",
        "//score/mw/com/impl/configuration",
        "@score_baselibs//score/mw/log",
        "@score_baselibs//score/result",
    ],
)

cc_library(
    name = "someip_proxy_element_building_blocks",
    srcs = ["someip_proxy_element_building_blocks.cpp"],
    hdrs = ["someip_proxy_element_building_blocks.h"],
    implementation_deps = [
        "@score_baselibs//score/language/futurecpp",
    ],
    tags = ["FFI"],
    target_compatible_with = SOMEIP_ENABLED_ONLY,
    visibility = [
        "//score/mw/com/impl/plumbing:__subpackages__",
    ],
    deps = [
        "//score/mw/com/impl:handle_type",
        "//score/mw/com/impl:service_element_type",
        "//score/mw/com/impl/bindings/someip:element_fq_id",
        "//score/mw/com/impl/configuration",
        "@score_baselibs//score/result",
    ],
)

cc_library(
    name = "proxy_event_binding_factory_impl",
    srcs = ["proxy_event_binding_factory_impl.cpp"],
    hdrs = ["proxy_event_binding_factory_impl.h"],
    implementation_deps = [
        "//score/mw/com/impl/bindings/lola",
    ] + if_someip_enabled(["//score/mw/com/impl/bindings/someip"]),
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl/plumbing:__subpackages__",
    ],
    deps = [
        ":binding_factory_error",
        ":i_generic_proxy_event_binding_factory",
        ":i_proxy_event_binding_factory",
        ":lola_proxy_element_building_blocks",
        "@score_baselibs//score/language/futurecpp",
    ] + if_someip_enabled([":someip_proxy_element_building_blocks"]),
)

cc_library(
    name = "proxy_field_binding_factory_impl",
    srcs = ["proxy_field_binding_factory_impl.cpp"],
    hdrs = ["proxy_field_binding_factory_impl.h"],
    implementation_deps = [
        "//score/mw/com/impl/bindings/lola",
    ] + if_someip_enabled(["//score/mw/com/impl/bindings/someip"]),
    tags = ["FFI"],
    deps = [
        ":i_proxy_field_binding_factory",
        ":lola_proxy_element_building_blocks",
        ":proxy_event_binding_factory",
        ":proxy_method_binding_factory",
        "//score/mw/com/impl:field_getter_setter_signatures",
        "//score/mw/com/impl:method_type",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "proxy_method_binding_factory_impl",
    srcs = ["proxy_method_binding_factory_impl.cpp"],
    hdrs = ["proxy_method_binding_factory_impl.h"],
    implementation_deps = [
        "//score/mw/com/impl/bindings/lola",
    ] + if_someip_enabled(["//score/mw/com/impl/bindings/someip"]),
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl/plumbing:__subpackages__",
    ],
    deps = [
        ":binding_factory_error",
        ":i_proxy_method_binding_factory",
        ":lola_proxy_element_building_blocks",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "skeleton_binding_factory_impl",
    srcs = ["skeleton_binding_factory_impl.cpp"],
    hdrs = ["skeleton_binding_factory_impl.h"],
    implementation_deps = [
        "//score/mw/com/impl/bindings/lola",
        "//score/mw/com/impl/bindings/lola:partial_restart_path_builder",
        "//score/mw/com/impl/bindings/lola:shm_path_builder",
        "@score_baselibs//score/mw/log",
    ] + if_someip_enabled(["//score/mw/com/impl/bindings/someip"]),
    tags = ["FFI"],
    deps = [
        ":i_skeleton_binding_factory",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "skeleton_service_element_binding_factory_impl",
    srcs = ["skeleton_service_element_binding_factory_impl.cpp"],
    hdrs = ["skeleton_service_element_binding_factory_impl.h"],
    tags = ["FFI"],
    deps = [
        "//score/mw/com/flags:someip_feature",
        "//score/mw/com/impl:field_tags_store",
        "//score/mw/com/impl:skeleton_base",
        "//score/mw/com/impl/bindings/lola",
        "//score/mw/com/impl/configuration",
        "@score_baselibs//score/language/futurecpp",
    ] + if_someip_enabled(["//score/mw/com/impl/bindings/someip"]),
)

cc_library(
    name = "skeleton_event_binding_factory_impl",
    srcs = ["skeleton_event_binding_factory_impl.cpp"],
    hdrs = ["skeleton_event_binding_factory_impl.h"],
    implementation_deps = [
        "//score/mw/com/impl/bindings/lola",
    ] + if_someip_enabled(["//score/mw/com/impl/bindings/someip"]),
    tags = ["FFI"],
    deps = [
        ":i_skeleton_event_binding_factory",
        ":skeleton_service_element_binding_factory_impl",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "skeleton_field_binding_factory_impl",
    srcs = ["skeleton_field_binding_factory_impl.cpp"],
    hdrs = ["skeleton_field_binding_factory_impl.h"],
    implementation_deps = [
        "//score/mw/com/impl/bindings/lola",
    ] + if_someip_enabled(["//score/mw/com/impl/bindings/someip"]),
    tags = ["FFI"],
    deps = [
        ":i_skeleton_field_binding_factory",
        ":skeleton_service_element_binding_factory_impl",
        "//score/mw/com/impl:field_tags",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "proxy_binding_factory",
    srcs = ["proxy_binding_factory.cpp"],
    hdrs = ["proxy_binding_factory.h"],
    implementation_deps = [
        "proxy_binding_factory_impl",
    ],
    tags = ["FFI"],
    deps = [
        ":i_proxy_binding_factory",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "proxy_event_binding_factory",
    srcs = ["proxy_event_binding_factory.cpp"],
    hdrs = ["proxy_event_binding_factory.h"],
    implementation_deps = [":proxy_event_binding_factory_impl"],
    tags = ["FFI"],
    deps = [
        ":i_proxy_event_binding_factory",
        "//score/mw/com/impl:handle_type",
        "//score/mw/com/impl:proxy_binding",
        "//score/mw/com/impl:service_element_type",
        "@score_baselibs//score/memory:data_type_size_info",
        "@score_baselibs//score/result",
    ],
)

cc_library(
    name = "proxy_field_binding_factory",
    srcs = ["proxy_field_binding_factory.cpp"],
    hdrs = ["proxy_field_binding_factory.h"],
    tags = ["FFI"],
    deps = [
        "proxy_field_binding_factory_impl",
        ":i_proxy_field_binding_factory",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "proxy_method_binding_factory",
    srcs = ["proxy_method_binding_factory.cpp"],
    hdrs = ["proxy_method_binding_factory.h"],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl:__subpackages__",
    ],
    deps = [
        ":i_proxy_method_binding_factory",
        ":proxy_method_binding_factory_impl",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "skeleton_binding_factory",
    srcs = ["skeleton_binding_factory.cpp"],
    hdrs = ["skeleton_binding_factory.h"],
    implementation_deps = [
        "skeleton_binding_factory_impl",
    ],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl:__subpackages__",
    ],
    deps = [
        ":i_skeleton_binding_factory",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "skeleton_event_binding_factory",
    srcs = ["skeleton_event_binding_factory.cpp"],
    hdrs = ["skeleton_event_binding_factory.h"],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl:__subpackages__",
    ],
    deps = [
        "skeleton_event_binding_factory_impl",
        ":i_skeleton_event_binding_factory",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "skeleton_field_binding_factory",
    srcs = ["skeleton_field_binding_factory.cpp"],
    hdrs = ["skeleton_field_binding_factory.h"],
    tags = ["FFI"],
    deps = [
        "skeleton_field_binding_factory_impl",
        ":i_skeleton_field_binding_factory",
        "//score/mw/com/impl:field_tags",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "proxy_binding_factory_mock",
    testonly = True,
    srcs = ["proxy_binding_factory_mock.cpp"],
    hdrs = ["proxy_binding_factory_mock.h"],
    visibility = [
        "//score/mw/com/impl:__subpackages__",
    ],
    deps = [
        ":i_proxy_binding_factory",
        "@googletest//:gtest",
    ],
)

cc_library(
    name = "proxy_event_binding_factory_mock",
    testonly = True,
    srcs = ["proxy_event_binding_factory_mock.cpp"],
    hdrs = ["proxy_event_binding_factory_mock.h"],
    visibility = [
        "//score/mw/com/impl:__subpackages__",
    ],
    deps = [
        ":i_proxy_event_binding_factory",
        "@googletest//:gtest",
    ],
)

cc_library(
    name = "proxy_field_binding_factory_mock",
    testonly = True,
    srcs = ["proxy_field_binding_factory_mock.cpp"],
    hdrs = ["proxy_field_binding_factory_mock.h"],
    visibility = [
        "//score/mw/com/impl:__subpackages__",
    ],
    deps = [
        ":i_proxy_field_binding_factory",
        "@googletest//:gtest",
    ],
)

cc_library(
    name = "proxy_method_binding_factory_mock",
    testonly = True,
    srcs = ["proxy_method_binding_factory_mock.cpp"],
    hdrs = ["proxy_method_binding_factory_mock.h"],
    visibility = [
        "//score/mw/com/impl:__subpackages__",
    ],
    deps = [
        ":i_proxy_method_binding_factory",
        "@googletest//:gtest",
    ],
)

cc_library(
    name = "skeleton_binding_factory_mock",
    testonly = True,
    srcs = ["skeleton_binding_factory_mock.cpp"],
    hdrs = ["skeleton_binding_factory_mock.h"],
    visibility = [
        "//score/mw/com/gateway:__subpackages__",
        "//score/mw/com/impl:__subpackages__",
    ],
    deps = [
        ":i_skeleton_binding_factory",
        "@googletest//:gtest",
    ],
)

cc_library(
    name = "skeleton_event_binding_factory_mock",
    testonly = True,
    srcs = ["skeleton_event_binding_factory_mock.cpp"],
    hdrs = ["skeleton_event_binding_factory_mock.h"],
    visibility = [
        "//score/mw/com/impl:__subpackages__",
    ],
    deps = [
        ":i_skeleton_event_binding_factory",
        "@googletest//:gtest",
    ],
)

cc_library(
    name = "skeleton_field_binding_factory_mock",
    testonly = True,
    srcs = ["skeleton_field_binding_factory_mock.cpp"],
    hdrs = ["skeleton_field_binding_factory_mock.h"],
    visibility = [
        "//score/mw/com/impl:__subpackages__",
    ],
    deps = [
        ":i_skeleton_field_binding_factory",
        "//score/mw/com/impl:field_tags",
        "@googletest//:gtest",
    ],
)

cc_library(
    name = "runtime",
    srcs = [
        "binding_runtime_factory.cpp",
    ],
    hdrs = [
        "binding_runtime_factory.h",
    ],
    implementation_deps = [
        "//score/mw/com/impl/bindings/lola/tracing:tracing_runtime",
    ],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl:__subpackages__",
    ],
    deps = [
        "//score/mw/com/impl:runtime_interfaces",
        "//score/mw/com/impl/bindings/lola:runtime",
        "//score/mw/com/impl/configuration",
        "//score/mw/com/impl/tracing/configuration:tracing_filter_config",
        "@score_baselibs//score/language/futurecpp",
    ] + if_someip_enabled(["//score/mw/com/impl/bindings/someip:runtime"]),
)

cc_library(
    name = "event",
    srcs = [
    ],
    hdrs = [
    ],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl:__subpackages__",
    ],
    deps = [
        ":generic_proxy_event_binding_factory",
        ":proxy_event_binding_factory",
        ":sample_allocatee_ptr",
        ":skeleton_event_binding_factory",
        "//score/mw/com/impl:instance_identifier",
        "//score/mw/com/impl:proxy_base",
        "//score/mw/com/impl:skeleton_base",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "field",
    srcs = [
    ],
    hdrs = [
    ],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl:__subpackages__",
    ],
    deps = [
        ":proxy_field_binding_factory",
        ":sample_allocatee_ptr",
        ":skeleton_field_binding_factory",
        "//score/mw/com/impl:instance_identifier",
        "//score/mw/com/impl:proxy_base",
        "//score/mw/com/impl:skeleton_base",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "sample_allocatee_ptr",
    srcs = [
        "sample_allocatee_ptr.cpp",
    ],
    hdrs = [
        "sample_allocatee_ptr.h",
    ],
    tags = ["FFI"],
    visibility = ["//score/mw/com/impl:__subpackages__"],
    deps = [
        "//score/mw/com/flags:someip_feature",
        "//score/mw/com/impl:sample_allocatee_tracker",
        "//score/mw/com/impl/bindings/lola:event",
        "//score/mw/com/impl/bindings/mock_binding:sample_allocatee_ptr",
    ] + if_someip_enabled(["//score/mw/com/impl/bindings/someip:sample_allocatee_ptr"]),
)

cc_library(
    name = "sample_ptr",
    srcs = [
        "sample_ptr.cpp",
    ],
    hdrs = [
        "sample_ptr.h",
    ],
    tags = ["FFI"],
    visibility = ["//score/mw/com/impl:__subpackages__"],
    deps = [
        ":sample_allocatee_ptr",
        "//score/mw/com/flags:e2e_feature",
        "//score/mw/com/impl:sample_reference_tracker",
        "//score/mw/com/impl/bindings/lola:event",
        "//score/mw/com/impl/bindings/mock_binding:sample_allocatee_ptr",
        "//score/mw/com/impl/bindings/mock_binding:sample_ptr",
        "@score_baselibs//score/language/futurecpp",
    ] + if_e2e_enabled(["//score/mw/com/impl/e2e:e2e_result"]),
)

cc_unit_test(
    name = "proxy_method_binding_factory_test",
    srcs = [
        "proxy_method_binding_factory_test.cpp",
    ],
    features = [
        # These tests catch exceptions instead of using gtest EXPECT_DEATH so we disable aborts_upon_exception.
        "-aborts_upon_exception",
    ],
    deps = [
        ":binding_factory_error",
        ":proxy_method_binding_factory",
        "//score/mw/com/impl/bindings/lola/test:proxy_event_test_resources",
        "//score/mw/com/impl/bindings/mock_binding",
        "//score/mw/com/impl/configuration/test:configuration_store",
        "//score/mw/com/impl/test:dummy_instance_identifier_builder",
        "//score/mw/com/impl/util:type_erased_storage",
        "@score_baselibs//score/language/futurecpp:futurecpp_test_support",
    ],
)

cc_unit_test(
    name = "proxy_event_field_binding_factory_test",
    srcs = [
        "proxy_event_field_binding_factory_test.cpp",
    ],
    deps = [
        ":proxy_event_binding_factory",
        ":proxy_field_binding_factory",
        "//score/mw/com/impl/bindings/lola/test:proxy_event_test_resources",
        "//score/mw/com/impl/bindings/mock_binding",
        "//score/mw/com/impl/configuration/test:configuration_store",
        "//score/mw/com/impl/test:dummy_instance_identifier_builder",
        "//score/mw/com/impl/util:type_erased_storage",
    ] + if_someip_enabled(["//score/mw/com/impl/bindings/someip"]),
)

cc_unit_test(
    name = "proxy_event_binding_factory_test",
    srcs = [
        "proxy_event_binding_factory_test.cpp",
    ],
    deps = [
        ":generic_proxy_event_binding_factory",
        ":proxy_event_binding_factory",
    ],
)

cc_unit_test(
    name = "proxy_field_binding_factory_test",
    srcs = [
        "proxy_field_binding_factory_test.cpp",
    ],
    deps = [
        ":proxy_field_binding_factory",
    ],
)

cc_unit_test(
    name = "skeleton_service_element_binding_factory_test",
    srcs = [
        "skeleton_service_element_binding_factory_test.cpp",
    ],
    deps = [
        ":skeleton_event_binding_factory",
        ":skeleton_field_binding_factory",
        "//score/mw/com/impl/bindings/lola/test:skeleton_test_resources",
        "//score/mw/com/impl/bindings/mock_binding",
        "//score/mw/com/impl/configuration/test:configuration_store",
        "//score/mw/com/impl/test:dummy_instance_identifier_builder",
    ],
)

cc_unit_test(
    name = "skeleton_event_binding_factory_test",
    srcs = [
        "skeleton_event_binding_factory_test.cpp",
    ],
    deps = [
        ":skeleton_event_binding_factory",
        "//score/mw/com/impl/bindings/lola/test:skeleton_test_resources",
        "//score/mw/com/impl/bindings/mock_binding",
        "//score/mw/com/impl/configuration/test:configuration_store",
        "//score/mw/com/impl/test:dummy_instance_identifier_builder",
    ],
)

cc_unit_test(
    name = "skeleton_field_binding_factory_test",
    srcs = [
        "skeleton_field_binding_factory_test.cpp",
    ],
    deps = [
        ":skeleton_field_binding_factory",
        "//score/mw/com/impl/bindings/lola/test:skeleton_test_resources",
        "//score/mw/com/impl/bindings/mock_binding",
        "//score/mw/com/impl/configuration/test:configuration_store",
        "//score/mw/com/impl/test:dummy_instance_identifier_builder",
    ],
)

cc_unit_test(
    name = "binding_runtime_factory_test",
    srcs = [
        "binding_runtime_factory_test.cpp",
    ],
    deps = [
        ":binding_runtime_factory",
        "//score/mw/com/impl/configuration/test:configuration_store",
        "//score/mw/com/impl/test:dummy_instance_identifier_builder",
    ],
)

cc_unit_test(
    name = "binding_factory_error_test",
    srcs = [
        "binding_factory_error_test.cpp",
    ],
    deps = [
        ":binding_factory_error",
    ],
)

cc_unit_test(
    name = "unit_test",
    srcs = [
        "proxy_binding_factory_test.cpp",
        "sample_allocatee_ptr_test.cpp",
        "sample_ptr_test.cpp",
        "skeleton_binding_factory_test.cpp",
    ],
    features = [
        "aborts_upon_exception",
    ],
    visibility = [
        "//score/mw/com/impl:__subpackages__",
    ],
    deps = [
        ":event",
        ":plumbing",
        ":proxy_binding_factory_mock",
        "//score/mw/com/impl:runtime_mock",
        "//score/mw/com/impl/bindings/lola:runtime_mock",
        "//score/mw/com/impl/bindings/lola/test:proxy_event_test_resources",
        "//score/mw/com/impl/bindings/lola/test_doubles",
        "//score/mw/com/impl/bindings/mock_binding",
        "//score/mw/com/impl/test:dummy_instance_identifier_builder",
        "//score/mw/com/impl/test:runtime_mock_guard",
        "@score_baselibs//score/mw/log",
        "@score_baselibs//score/os/mocklib:fcntl_mock",
    ],
)

test_suite(
    name = "cpp_tests",
    tags = ["cpp"],
    visibility = ["//:__pkg__"],
)
