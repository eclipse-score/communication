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
load("@rules_python//python:defs.bzl", "py_binary", "py_test")
load("@score_baselibs//score/flatbuffers/bazel:codegen.bzl", "generate_cpp")
load("@score_baselibs//score/flatbuffers/bazel:tools.bzl", "generate_json_schema")
load("@score_tooling//bazel/rules/rules_score:rules_score.bzl", "unit")
load("//bazel/rules:expand_template.bzl", "expand_template")
load("//bazel/tools:json_schema_validator.bzl", "validate_json_schema_test")
load("//quality/unit_testing:unit_testing.bzl", "cc_unit_test")
load(
    "//score/mw/com/flags:flags.bzl",
    "E2E_ENABLED_ONLY",
    "FLATBUFFERS_ENABLED_ONLY",
    "SOMEIP_ENABLED_ONLY",
    "if_e2e_enabled",
    "if_flatbuffers_enabled",
    "if_someip_enabled",
)
load("//score/mw/com/impl/configuration/converter:json_to_flatbuffer_rule.bzl", "json_to_flatbuffer")

unit(
    name = "mw_com_configuration",
    scope = [],
    tests = [],
    unit_design = [
        "//score/mw/com/impl/configuration/dependability:unit_design",
    ],
    visibility = ["//score/mw/com/dependability:__pkg__"],
    implementation = [],
)

exports_files(
    [
        "mw_com_config.fbs",
        "mw_com_config_schema.json",
    ],
    visibility = ["//score/mw/com:__subpackages__"],
)

# mw_com_config.fbs is the single source of truth for the configuration schema.
# The rich JSON schema (mw_com_config_schema.json) is generated from it; schema_drift_test
# guards that they never diverge.
#
# generate_cpp compiles the .fbs to a C++ header via baselibs' flatc rule.
generate_cpp(
    name = "mw_com_config_fbs",
    output = "mw_com_config_generated.h",
    schema = "mw_com_config.fbs",
    target_compatible_with = FLATBUFFERS_ENABLED_ONLY,
    visibility = ["//score/mw/com/impl/configuration:__subpackages__"],
)

# flatc's C++ generator hard-codes the bool verifier flag of every generated Verify() method as the
# template parameter `B` (see @flatbuffers//:flatc). AllowedConsumer/AllowedProvider each declare a
# scalar field literally named `B` (the ASIL-B branch of the allow-/deny-list), so the unqualified
# call `B()` inside their generated Verify() resolves to that template parameter instead of the
# accessor and fails to compile ("expression cannot be used as a function"). Qualifying with `this->`
# forces member lookup and fixes it without touching semantics. This hermetic expand_template action
# patches only that exact, narrow pattern in the generated header; consumers include this
# file's output instead of :mw_com_config_fbs's directly.
expand_template(
    name = "mw_com_config_generated_h",
    out = "mw_com_config_generated_patched.h",
    substitutions = {"VerifyVector(B())": "VerifyVector(this->B())"},
    target_compatible_with = FLATBUFFERS_ENABLED_ONLY,
    template = ":mw_com_config_fbs",
    visibility = ["//score/mw/com/impl/configuration:__subpackages__"],
)

# Post-processed (but not yet hyphen-restored) rich JSON schema: baselibs' generate_json_schema
# runs flatc --jsonschema and its schema_generator. generate_schema.py then only restores
# the fbs "_" -> "-" mapping on this output to produce the checked-in mw_com_config_schema.json.
generate_json_schema(
    name = "mw_com_config_postproc_schema",
    output = "mw_com_config.postproc.schema.json",
    schema = "mw_com_config.fbs",
    target_compatible_with = ["@platforms//os:linux"],
)

# Regenerates mw_com_config_schema.json from mw_com_config.fbs.
#   bazel run //score/mw/com/impl/configuration:generate_schema
py_binary(
    name = "generate_schema",
    srcs = ["generate_schema.py"],
    args = [
        "--in",
        "$(rootpath :mw_com_config_postproc_schema)",
        "--output",
        "$(rootpath mw_com_config_schema.json)",
    ],
    data = [
        "mw_com_config_schema.json",
        ":mw_com_config_postproc_schema",
    ],
    main = "generate_schema.py",
    target_compatible_with = ["@platforms//os:linux"],
)

# Drift guard: hyphen-restoring the post-processed schema reproduces the checked-in schema.
py_test(
    name = "schema_drift_test",
    srcs = [
        "generate_schema.py",
        "schema_drift_test.py",
    ],
    args = [
        "--in",
        "$(rootpath :mw_com_config_postproc_schema)",
    ],
    data = [
        "mw_com_config_schema.json",
        ":mw_com_config_postproc_schema",
    ],
    main = "schema_drift_test.py",
    target_compatible_with = ["@platforms//os:linux"],
)

validate_json_schema_test(
    name = "validate_mw_com_config_schema",
    json = "example/mw_com_config.json",
    schema = ":mw_com_config_schema",
    tags = ["lint"],
    target_compatible_with = ["@platforms//os:linux"],
)

# FlatBuffer binary fixture for configuration_flatbuffer_parsing_strategy_test's optional-scalar
# coverage: an instance without instanceId (must parse to std::nullopt) and one with instanceId: 0
# (a legal value, must parse to a present LolaServiceInstanceId{0}) -- the exact "absent" vs
# "defaulted" distinction mw_com_config.fbs's "= null" fields (see the .fbs authoring rules) exist
# for.
json_to_flatbuffer(
    name = "mw_com_config_optional_scalars",
    json = "example/mw_com_config_optional_scalars.json",
)

filegroup(
    name = "mw_com_config_schema",
    srcs = ["mw_com_config_schema.json"],
    visibility = [
        "//score/mw/com:__subpackages__",
        "//score/mw/com/impl/configuration/test:__subpackages__",
    ],
)

cc_library(
    name = "quality_type",
    srcs = ["quality_type.cpp"],
    hdrs = ["quality_type.h"],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl:__subpackages__",
    ],
)

# A common library for configuration validation and parsing. It shall be used by both strategies (JSON & Flatbuffers) parsers.
cc_library(
    name = "i_configuration_parsing_strategy",
    srcs = ["i_configuration_parsing_strategy.cpp"],
    hdrs = ["i_configuration_parsing_strategy.h"],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl/configuration:__subpackages__",
    ],
    deps = [
        ":configuration_local",
    ],
)

cc_library(
    name = "configuration_json_parsing_strategy",
    srcs = ["configuration_json_parsing_strategy.cpp"],
    hdrs = ["configuration_json_parsing_strategy.h"],
    implementation_deps = [
        ":config_validate",
        ":lola_service_instance_deployment",
        ":quality_type",
        ":service_type_deployment",
        "@score_baselibs//score/mw/log",
        "@score_baselibs//score/quality/compiler_warnings",
    ] + if_someip_enabled([":someip_service_instance_deployment"]),
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl/configuration:__subpackages__",
    ],
    deps = [
        ":configuration_local",
        ":i_configuration_parsing_strategy",
        "//score/mw/com/flags:someip_feature",
        "@score_baselibs//score/json",
        "@score_baselibs//score/language/futurecpp",
    ],
)

# ConfigurationFlatbufferParsingStrategy parses FlatBuffer-encoded (see mw_com_config.fbs) configuration files.
# It is only buildable when the (experimental) FlatBuffers configuration flag is enabled; without the flag the
# target is incompatible and skipped, so no FlatBuffers dependency is ever linked in. Dependents must therefore
# reference it via if_flatbuffers_enabled().
cc_library(
    name = "configuration_flatbuffer_parsing_strategy",
    srcs = [
        "configuration_flatbuffer_parsing_strategy.cpp",
        ":mw_com_config_generated_h",
    ],
    hdrs = ["configuration_flatbuffer_parsing_strategy.h"],
    implementation_deps = [
        ":config_validate",
        ":lola_service_instance_deployment",
        ":quality_type",
        ":service_type_deployment",
        "@score_baselibs//score/filesystem",
        "@score_baselibs//score/flatbuffers:flatbufferscpp",
        "@score_baselibs//score/flatbuffers:flatbufferutils",
        "@score_baselibs//score/mw/log",
        "@score_baselibs//score/quality/compiler_warnings",
    ] + if_someip_enabled([
        ":someip_service_instance_deployment",
        ":someip_service_type_deployment",
    ]),
    tags = ["FFI"],
    target_compatible_with = FLATBUFFERS_ENABLED_ONLY,
    visibility = [
        "//score/mw/com/impl/configuration:__subpackages__",
    ],
    deps = [
        ":configuration_local",
        ":i_configuration_parsing_strategy",
        "//score/mw/com/flags:e2e_feature",
        "//score/mw/com/flags:someip_feature",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "config_validate",
    srcs = ["config_validate.cpp"],
    hdrs = ["config_validate.h"],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl/configuration:__subpackages__",
    ],
    deps = [
        ":configuration_local",
        ":lola_service_instance_deployment",
        ":lola_service_type_deployment",
        "//score/mw/com/impl:instance_specifier",
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/mw/log",
    ],
)

cc_library(
    name = "config_parser",
    srcs = ["config_parser.cpp"],
    hdrs = ["config_parser.h"],
    implementation_deps = [
        ":configuration_json_parsing_strategy",
        "@score_baselibs//score/mw/log",
    ] + if_flatbuffers_enabled([":configuration_flatbuffer_parsing_strategy"]),
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl/configuration:__subpackages__",
    ],
    deps = [
        ":configuration_local",
        "//score/mw/com/flags:flatbuffers_feature",
        "@score_baselibs//score/json",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "configuration_local",
    srcs = ["configuration.cpp"],
    hdrs = ["configuration.h"],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl/configuration:__subpackages__",
    ],
    deps = [
        ":configuration_error",
        ":global_configuration",
        ":service_identifier_type",
        ":service_instance_deployment",
        ":service_type_deployment",
        ":tracing_configuration",
        "//score/mw/com/impl:instance_specifier",
        "//score/mw/com/impl/tracing/configuration:service_element_identifier",
        "//score/mw/com/impl/tracing/configuration:tracing_config",
        "@score_baselibs//score/mw/log",
    ],
)

cc_library(
    name = "global_configuration",
    srcs = ["global_configuration.cpp"],
    hdrs = ["global_configuration.h"],
    implementation_deps = ["@score_baselibs//score/mw/log"],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl:__subpackages__",
    ],
    deps = [
        ":quality_type",
        ":shm_size_calc_mode",
    ],
)

cc_library(
    name = "tracing_configuration",
    srcs = ["tracing_configuration.cpp"],
    hdrs = ["tracing_configuration.h"],
    implementation_deps = ["@score_baselibs//score/mw/log"],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl/configuration:__subpackages__",
    ],
    deps = [
        "//score/mw/com/impl:instance_specifier",
        "//score/mw/com/impl/tracing/configuration:service_element_identifier",
        "//score/mw/com/impl/tracing/configuration:service_element_identifier_view",
        "//score/mw/com/impl/tracing/configuration:tracing_config",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "configuration_error",
    srcs = ["configuration_error.cpp"],
    hdrs = ["configuration_error.h"],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/impl/configuration:__subpackages__",
    ],
    deps = ["@score_baselibs//score/result"],
)

cc_library(
    name = "lola_event_instance_deployment",
    srcs = ["lola_event_instance_deployment.cpp"],
    hdrs = ["lola_event_instance_deployment.h"],
    implementation_deps = [
        ":configuration_common_resources",
        "@score_baselibs//score/language/safecpp/safe_math",
        "@score_baselibs//score/mw/log",
    ],
    tags = ["FFI"],
    visibility = ["//score/mw/com/impl:__subpackages__"],
    deps = [
        "@score_baselibs//score/json",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "lola_event_id",
    srcs = ["lola_event_id.cpp"],
    hdrs = ["lola_event_id.h"],
    tags = ["FFI"],
    deps = [":lola_service_element_id"],
)

cc_library(
    name = "lola_field_id",
    srcs = ["lola_field_id.cpp"],
    hdrs = ["lola_field_id.h"],
    tags = ["FFI"],
    visibility = ["//score/mw/com/impl/bindings/lola/methods:__pkg__"],
    deps = [":lola_service_element_id"],
)

cc_library(
    name = "lola_method_id",
    srcs = ["lola_method_id.cpp"],
    hdrs = ["lola_method_id.h"],
    tags = ["FFI"],
    visibility = ["//score/mw/com/impl/bindings/lola/methods:__pkg__"],
    deps = [":lola_service_element_id"],
)

cc_library(
    name = "lola_service_element_id",
    srcs = ["lola_service_element_id.cpp"],
    hdrs = ["lola_service_element_id.h"],
    tags = ["FFI"],
    visibility = ["//score/mw/com/impl/bindings/lola/methods:__pkg__"],
)

cc_library(
    name = "lola_service_id",
    srcs = ["lola_service_id.cpp"],
    hdrs = ["lola_service_id.h"],
    tags = ["FFI"],
)

cc_library(
    name = "lola_field_instance_deployment",
    srcs = ["lola_field_instance_deployment.cpp"],
    hdrs = ["lola_field_instance_deployment.h"],
    tags = ["FFI"],
    deps = [
        ":configuration_common_resources",
        ":lola_event_instance_deployment",
    ],
)

cc_library(
    name = "lola_method_instance_deployment",
    srcs = ["lola_method_instance_deployment.cpp"],
    hdrs = ["lola_method_instance_deployment.h"],
    implementation_deps = [":configuration_common_resources"],
    tags = ["FFI"],
    deps = ["@score_baselibs//score/json"],
)

cc_library(
    name = "lola_service_instance_deployment",
    srcs = ["lola_service_instance_deployment.cpp"],
    hdrs = ["lola_service_instance_deployment.h"],
    tags = ["FFI"],
    visibility = [
        "//score/mw/com/gateway:__subpackages__",
    ],
    deps = [
        ":configuration_common_resources",
        ":lola_event_instance_deployment",
        ":lola_field_instance_deployment",
        ":lola_method_instance_deployment",
        ":lola_service_instance_id",
        ":quality_type",
        "//score/mw/com/impl:error",
        "//score/mw/com/impl:service_element_type",
        "@score_baselibs//score/json",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "lola_service_type_deployment",
    srcs = ["lola_service_type_deployment.cpp"],
    hdrs = ["lola_service_type_deployment.h"],
    tags = ["FFI"],
    deps = [
        ":binding_service_type_deployment",
        ":lola_event_id",
        ":lola_field_id",
        ":lola_method_id",
        ":lola_service_id",
    ],
)

cc_library(
    name = "someip_service_element_id",
    srcs = ["someip_service_element_id.cpp"],
    hdrs = ["someip_service_element_id.h"],
    tags = ["FFI"],
    target_compatible_with = SOMEIP_ENABLED_ONLY,
)

cc_library(
    name = "someip_service_id",
    srcs = ["someip_service_id.cpp"],
    hdrs = ["someip_service_id.h"],
    tags = ["FFI"],
    target_compatible_with = SOMEIP_ENABLED_ONLY,
    visibility = ["//score/mw/com/impl/bindings/someip/test:__pkg__"],
)

cc_library(
    name = "someip_event_id",
    srcs = ["someip_event_id.cpp"],
    hdrs = ["someip_event_id.h"],
    tags = ["FFI"],
    target_compatible_with = SOMEIP_ENABLED_ONLY,
    deps = [":someip_service_element_id"],
)

cc_library(
    name = "someip_field_id",
    srcs = ["someip_field_id.cpp"],
    hdrs = ["someip_field_id.h"],
    tags = ["FFI"],
    target_compatible_with = SOMEIP_ENABLED_ONLY,
    deps = [":someip_service_element_id"],
)

cc_library(
    name = "someip_method_id",
    srcs = ["someip_method_id.cpp"],
    hdrs = ["someip_method_id.h"],
    tags = ["FFI"],
    target_compatible_with = SOMEIP_ENABLED_ONLY,
    deps = [":someip_service_element_id"],
)

cc_library(
    name = "someip_service_type_deployment",
    srcs = ["someip_service_type_deployment.cpp"],
    hdrs = ["someip_service_type_deployment.h"],
    tags = ["FFI"],
    target_compatible_with = SOMEIP_ENABLED_ONLY,
    visibility = ["//score/mw/com/impl/bindings/someip/test:__pkg__"],
    deps = [
        ":binding_service_type_deployment",
        ":someip_event_id",
        ":someip_field_id",
        ":someip_method_id",
        ":someip_service_id",
    ],
)

cc_library(
    name = "someip_service_instance_id",
    srcs = ["someip_service_instance_id.cpp"],
    hdrs = ["someip_service_instance_id.h"],
    implementation_deps = [
        ":configuration_common_resources",
        ":to_hex_with_padding",
        "@score_baselibs//score/language/safecpp/safe_math",
    ],
    tags = ["FFI"],
    target_compatible_with = SOMEIP_ENABLED_ONLY,
    visibility = [
        "//score/mw/com/impl/bindings/someip:__pkg__",
        "//score/mw/com/impl/bindings/someip/test:__pkg__",
    ],
    deps = ["@score_baselibs//score/json"],
)

cc_library(
    name = "someip_event_instance_deployment",
    srcs = ["someip_event_instance_deployment.cpp"],
    hdrs = ["someip_event_instance_deployment.h"],
    implementation_deps = [
        ":configuration_common_resources",
        "@score_baselibs//score/mw/log",
    ],
    tags = ["FFI"],
    target_compatible_with = SOMEIP_ENABLED_ONLY,
    visibility = ["//score/mw/com/impl:__subpackages__"],
    deps = [
        "@score_baselibs//score/json",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "someip_field_instance_deployment",
    srcs = ["someip_field_instance_deployment.cpp"],
    hdrs = ["someip_field_instance_deployment.h"],
    tags = ["FFI"],
    target_compatible_with = SOMEIP_ENABLED_ONLY,
    deps = [
        ":configuration_common_resources",
        ":someip_event_instance_deployment",
    ],
)

cc_library(
    name = "someip_service_instance_deployment",
    srcs = ["someip_service_instance_deployment.cpp"],
    hdrs = ["someip_service_instance_deployment.h"],
    tags = ["FFI"],
    target_compatible_with = SOMEIP_ENABLED_ONLY,
    visibility = ["//score/mw/com/impl/bindings/someip/test:__pkg__"],
    deps = [
        ":configuration_common_resources",
        ":someip_event_instance_deployment",
        ":someip_field_instance_deployment",
        ":someip_service_instance_id",
        "//score/mw/com/impl:error",
        "//score/mw/com/impl:service_element_type",
        "@score_baselibs//score/json",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "lola_service_instance_id",
    srcs = ["lola_service_instance_id.cpp"],
    hdrs = ["lola_service_instance_id.h"],
    implementation_deps = [
        ":configuration_common_resources",
        ":to_hex_with_padding",
        "@score_baselibs//score/language/safecpp/safe_math",
    ],
    tags = ["FFI"],
    visibility = ["//score/mw/com/impl/bindings/lola:__pkg__"],
    deps = ["@score_baselibs//score/json"],
)

cc_library(
    name = "service_identifier_type",
    srcs = ["service_identifier_type.cpp"],
    hdrs = ["service_identifier_type.h"],
    tags = ["FFI"],
    visibility = ["//score/mw/com/impl/bindings/someip/test:__pkg__"],
    deps = [
        ":configuration_common_resources",
        ":service_version_type",
        "@score_baselibs//score/json",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_library(
    name = "service_instance_deployment",
    srcs = ["service_instance_deployment.cpp"],
    hdrs = ["service_instance_deployment.h"],
    tags = ["FFI"],
    visibility = ["//score/mw/com/impl/bindings/someip/test:__pkg__"],
    deps = [
        ":configuration_common_resources",
        ":lola_service_instance_deployment",
        ":quality_type",
        ":service_identifier_type",
        "//score/mw/com/flags:someip_feature",
        "//score/mw/com/impl:binding_type",
        "//score/mw/com/impl:error",
        "//score/mw/com/impl:instance_specifier",
        "@score_baselibs//score/language/futurecpp",
    ] + if_someip_enabled([":someip_service_instance_deployment"]),
)

cc_library(
    name = "service_instance_id",
    srcs = ["service_instance_id.cpp"],
    hdrs = ["service_instance_id.h"],
    implementation_deps = [":to_hex_with_padding"],
    tags = ["FFI"],
    visibility = ["//score/mw/com/impl:__subpackages__"],
    deps = [
        ":configuration_common_resources",
        ":lola_service_instance_id",
        "//score/mw/com/flags:someip_feature",
        "@score_baselibs//score/json",
        "@score_baselibs//score/language/futurecpp",
    ] + if_someip_enabled([":someip_service_instance_id"]),
)

cc_library(
    name = "service_type_deployment",
    srcs = ["service_type_deployment.cpp"],
    hdrs = ["service_type_deployment.h"],
    implementation_deps = [
        ":to_hex_with_padding",
        "@score_baselibs//score/language/futurecpp",
    ],
    tags = ["FFI"],
    visibility = ["//score/mw/com/impl/bindings/someip/test:__pkg__"],
    deps = [
        ":configuration_common_resources",
        ":lola_service_type_deployment",
        "//score/mw/com/flags:someip_feature",
        "@score_baselibs//score/json",
    ] + if_someip_enabled([":someip_service_type_deployment"]),
)

cc_library(
    name = "service_version_type",
    srcs = ["service_version_type.cpp"],
    hdrs = ["service_version_type.h"],
    implementation_deps = [
        "@score_baselibs//score/language/futurecpp",
    ],
    tags = ["FFI"],
    deps = [
        ":configuration_common_resources",
        "@score_baselibs//score/json",
    ],
)

cc_library(
    name = "binding_service_type_deployment",
    srcs = ["binding_service_type_deployment.cpp"],
    hdrs = [
        "binding_service_type_deployment.h",
        "binding_service_type_deployment_impl.h",
    ],
    tags = ["FFI"],
    deps = [
        ":configuration_common_resources",
        ":to_hex_with_padding",
        "//score/mw/com/flags:e2e_feature",
        "//score/mw/com/impl:binding_type",
        "//score/mw/com/impl:service_element_type",
        "@score_baselibs//score/json",
        "@score_baselibs//score/language/safecpp/safe_math",
    ] + if_e2e_enabled([":e2e_event_type_deployment"]),
)

cc_library(
    name = "e2e_event_type_deployment",
    srcs = ["e2e_event_type_deployment.cpp"],
    hdrs = ["e2e_event_type_deployment.h"],
    tags = ["FFI"],
    target_compatible_with = E2E_ENABLED_ONLY,
    deps = ["@score_baselibs//score/language/safecpp/safe_math"],
)

cc_library(
    name = "shm_size_calc_mode",
    srcs = ["shm_size_calc_mode.cpp"],
    hdrs = ["shm_size_calc_mode.h"],
    tags = ["FFI"],
)

cc_library(
    name = "configuration_common_resources",
    srcs = ["configuration_common_resources.cpp"],
    hdrs = ["configuration_common_resources.h"],
    tags = ["FFI"],
    deps = [
        "@score_baselibs//score/json",
        "@score_baselibs//score/language/futurecpp",
        "@score_baselibs//score/mw/log",
    ],
)

cc_library(
    name = "configuration",
    tags = ["FFI"],
    visibility = ["//score/mw/com/impl:__subpackages__"],
    deps = [
        ":config_parser",
        ":configuration_error",
        ":configuration_local",
        ":lola_event_id",
        ":lola_event_instance_deployment",
        ":lola_field_id",
        ":lola_method_id",
        ":lola_service_instance_deployment",
        ":lola_service_type_deployment",
        ":service_identifier_type",
        ":service_instance_deployment",
        ":service_instance_id",
        ":service_type_deployment",
        ":service_version_type",
        ":shm_size_calc_mode",
    ],
)

# A valid JSON configuration with the extension of a FlatBuffer. Without the FlatBuffers configuration flag, the
# extension must be rejected by config_parser instead of falling back to the JSON parser, which would accept it.
expand_template(
    name = "json_content_with_bin_extension",
    testonly = True,
    out = "json_content_with_bin_extension.bin",
    template = "example/mw_com_config.json",
)

cc_unit_test(
    name = "config_parser_test",
    srcs = ["config_parser_test.cpp"],
    data = [
        "example/mw_com_config.json",
        ":json_content_with_bin_extension",
    ] + if_flatbuffers_enabled([
        "//score/mw/com/impl/configuration/converter:mw_com_config",
    ]),
    features = [
        # These tests catch exceptions instead of using gtest EXPECT_DEATH so we disable aborts_upon_exception.
        "-aborts_upon_exception",
    ],
    deps = [
        ":config_parser",
        ":configuration_json_parsing_strategy",
        "//score/mw/com/flags:flatbuffers_feature",
        "@score_baselibs//score/json:json_literals",
        "@score_baselibs//score/language/futurecpp:futurecpp_test_support",
    ] + if_flatbuffers_enabled([":configuration_flatbuffer_parsing_strategy"]),
)

# Runs the shared tests with ConfigurationJsonParsingStrategy and, if the FlatBuffers configuration flag is enabled,
# additionally with ConfigurationFlatbufferParsingStrategy.
cc_unit_test(
    name = "configuration_parsing_strategy_test",
    srcs = ["configuration_parsing_strategy_test.cpp"],
    data = [
        "example/mw_com_config.json",
        "//score/mw/com/impl/configuration/test/parsing_strategy_configs:test_configs_json",
    ] + if_flatbuffers_enabled([
        "//score/mw/com/impl/configuration/converter:mw_com_config",
        "//score/mw/com/impl/configuration/test/parsing_strategy_configs:test_configs_bin",
    ]),
    features = [
        # These tests catch exceptions instead of using gtest EXPECT_DEATH so we disable aborts_upon_exception.
        "-aborts_upon_exception",
    ],
    deps = [
        ":configuration_json_parsing_strategy",
        "//score/mw/com/flags:flatbuffers_feature",
        "@score_baselibs//score/language/futurecpp:futurecpp_test_support",
    ] + if_flatbuffers_enabled([":configuration_flatbuffer_parsing_strategy"]),
)

# Only buildable when the FlatBuffers configuration flag is enabled, as is the strategy under test.
cc_unit_test(
    name = "configuration_flatbuffer_parsing_strategy_test",
    srcs = [
        "configuration_flatbuffer_parsing_strategy_test.cpp",
        ":mw_com_config_generated_h",
    ],
    data = [
        ":mw_com_config_optional_scalars",
        "//score/mw/com/impl/configuration/converter:mw_com_config",
    ],
    features = [
        # These tests catch exceptions instead of using gtest EXPECT_DEATH so we disable aborts_upon_exception.
        "-aborts_upon_exception",
    ],
    target_compatible_with = FLATBUFFERS_ENABLED_ONLY,
    deps = [
        ":configuration_flatbuffer_parsing_strategy",
        "@score_baselibs//score/flatbuffers:flatbufferscpp",
        "@score_baselibs//score/language/futurecpp:futurecpp_test_support",
    ],
)

cc_unit_test(
    name = "config_validate_test",
    srcs = ["config_validate_test.cpp"],
    features = [
        # These tests catch exceptions instead of using gtest EXPECT_DEATH so we disable aborts_upon_exception.
        "-aborts_upon_exception",
    ],
    deps = [
        ":config_validate",
        "@score_baselibs//score/language/futurecpp:futurecpp_test_support",
    ],
)

cc_unit_test(
    name = "config_parser_methods_test",
    srcs = ["config_parser_methods_test.cpp"],
    data = ["example/mw_com_config.json"],
    features = [
        # These tests catch exceptions instead of using gtest EXPECT_DEATH so we disable aborts_upon_exception.
        "-aborts_upon_exception",
    ],
    deps = [
        ":config_parser",
        "@score_baselibs//score/json:json_literals",
        "@score_baselibs//score/language/futurecpp:futurecpp_test_support",
    ],
)

cc_unit_test(
    name = "configuration_common_resources_test",
    srcs = ["configuration_common_resources_test.cpp"],
    features = [
        "aborts_upon_exception",
    ],
    deps = [
        ":configuration_common_resources",
        "@score_baselibs//score/json",
        "@score_baselibs//score/json:json_literals",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_unit_test(
    name = "configuration_error_test",
    srcs = ["configuration_error_test.cpp"],
    deps = [":configuration_error"],
)

cc_unit_test(
    name = "configuration_test",
    srcs = ["configuration_test.cpp"],
    data = ["example/mw_com_config.json"],
    deps = [
        ":config_parser",
        ":configuration_local",
        "//score/mw/com/impl/configuration/test:configuration_store",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_unit_test(
    name = "lola_service_instance_deployment_test",
    srcs = ["lola_service_instance_deployment_test.cpp"],
    deps = [
        ":lola_service_instance_deployment",
        "//score/mw/com/impl/configuration/test:configuration_test_resources",
        "@score_baselibs//score/language/futurecpp",
    ],
)

cc_unit_test(
    name = "lola_event_instance_deployment_test",
    srcs = ["lola_event_instance_deployment_test.cpp"],
    deps = [
        ":lola_event_instance_deployment",
        "//score/mw/com/impl/configuration/test:configuration_test_resources",
    ],
)

cc_library(
    name = "to_hex_with_padding",
    srcs = ["to_hex_with_padding.cpp"],
    hdrs = ["to_hex_with_padding.h"],
    implementation_deps = ["@score_baselibs//score/language/futurecpp"],
    tags = ["FFI"],
)

cc_unit_test(
    name = "to_hex_with_padding_test",
    srcs = ["to_hex_with_padding_test.cpp"],
    deps = [":to_hex_with_padding"],
)

cc_unit_test(
    name = "lola_field_instance_deployment_test",
    srcs = ["lola_field_instance_deployment_test.cpp"],
    deps = [
        ":lola_field_instance_deployment",
        "//score/mw/com/impl/configuration/test:configuration_test_resources",
    ],
)

cc_unit_test(
    name = "lola_method_instance_deployment_test",
    srcs = ["lola_method_instance_deployment_test.cpp"],
    features = [
        # These tests catch exceptions instead of using gtest EXPECT_DEATH so we disable aborts_upon_exception.
        "-aborts_upon_exception",
    ],
    deps = [
        ":lola_method_instance_deployment",
        "@score_baselibs//score/language/futurecpp:futurecpp_test_support",
    ],
)

cc_unit_test(
    name = "quality_type_test",
    srcs = ["quality_type_test.cpp"],
    deps = [":quality_type"],
)

cc_unit_test(
    name = "service_identifier_type_test",
    srcs = ["service_identifier_type_test.cpp"],
    deps = [
        ":service_identifier_type",
        "//score/mw/com/impl/configuration/test:configuration_test_resources",
    ],
)

cc_unit_test(
    name = "service_instance_deployment_test",
    srcs = ["service_instance_deployment_test.cpp"],
    deps = [
        ":service_instance_deployment",
        "//score/mw/com/impl/configuration/test:configuration_test_resources",
    ],
)

cc_unit_test(
    name = "service_version_type_test",
    srcs = ["service_version_type_test.cpp"],
    deps = [
        ":service_version_type",
        "//score/mw/com/impl/configuration/test:configuration_test_resources",
    ],
)

cc_unit_test(
    name = "service_type_deployment_test",
    srcs = ["service_type_deployment_test.cpp"],
    deps = [
        ":service_type_deployment",
        "//score/mw/com/impl/configuration/test:configuration_test_resources",
    ],
)

cc_unit_test(
    name = "lola_service_type_deployment_test",
    srcs = ["lola_service_type_deployment_test.cpp"],
    deps = [
        ":lola_service_type_deployment",
        "//score/mw/com/impl/configuration/test:configuration_test_resources",
    ],
)

cc_unit_test(
    name = "service_instance_id_test",
    srcs = ["service_instance_id_test.cpp"],
    deps = [
        ":service_instance_id",
        "//score/mw/com/impl/configuration/test:configuration_test_resources",
    ],
)

cc_unit_test(
    name = "someip_service_instance_deployment_test",
    srcs = ["someip_service_instance_deployment_test.cpp"],
    target_compatible_with = SOMEIP_ENABLED_ONLY,
    deps = [
        ":someip_service_instance_deployment",
    ],
)

cc_unit_test(
    name = "lola_service_instance_id_test",
    srcs = ["lola_service_instance_id_test.cpp"],
    deps = [
        ":lola_service_instance_id",
        "//score/mw/com/impl/configuration/test:configuration_test_resources",
    ],
)

cc_unit_test(
    name = "global_configuration_test",
    srcs = ["global_configuration_test.cpp"],
    deps = [
        ":global_configuration",
    ],
)

cc_unit_test(
    name = "tracing_configuration_test",
    srcs = ["tracing_configuration_test.cpp"],
    deps = [
        ":tracing_configuration",
    ],
)

cc_unit_test(
    name = "shm_size_calc_mode_test",
    srcs = ["shm_size_calc_mode_test.cpp"],
    deps = [":shm_size_calc_mode"],
)

filegroup(
    name = "mw_com_config.json",
    srcs = ["example/mw_com_config.json"],
    visibility = ["//score/mw/com:__subpackages__"],
)

filegroup(
    name = "mw_com_config_other.json",
    srcs = ["example/mw_com_config_other.json"],
    visibility = ["//score/mw/com:__subpackages__"],
)

filegroup(
    name = "mw_com_config_to_merge.json",
    srcs = ["example/mw_com_config_to_merge.json"],
    visibility = ["//score/mw/com/impl:__subpackages__"],
)

filegroup(
    name = "mw_com_config_to_merge_second.json",
    srcs = ["example/mw_com_config_to_merge_second.json"],
    visibility = ["//score/mw/com/impl:__subpackages__"],
)

filegroup(
    name = "mw_com_config_invalid_trace_config_path.json",
    srcs = ["example/mw_com_config_invalid_trace_config_path.json"],
    visibility = ["//score/mw/com:__subpackages__"],
)

filegroup(
    name = "mw_com_config_disabled_trace_config.json",
    srcs = ["example/mw_com_config_disabled_trace_config.json"],
    visibility = ["//score/mw/com:__subpackages__"],
)

filegroup(
    name = "mw_com_config_valid_trace_config.json",
    srcs = [
        "example/mw_com_config_valid_trace_config.json",
        "example/mw_com_config_valid_trace_config_external.json",
    ],
    visibility = ["//score/mw/com:__subpackages__"],
)
