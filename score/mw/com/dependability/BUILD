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
load("@score_tooling//bazel/rules/rules_score:rules_score.bzl", "component", "dependable_element")
load("//tools/trlc_to_needs:trlc_to_needs.bzl", "trlc_needs_json")

trlc_needs_json(
    name = "needs_json",
    testonly = True,
    visibility = ["//visibility:public"],
    deps = [
        "//score/dependability/assumed_system:assumed_system_requirements",
        "//score/mw/com/dependability/requirements/component_requirements:component_requirements_ipc",
        "//score/mw/com/dependability/requirements/feature_requirements:feature_requirements_ipc",
        "//score/mw/com/dependability/safety_analysis:aous",
    ],
)

component(
    name = "mw_com_component",
    components = [
        "//score/mw/com/impl/bindings/lola:lola_binding",
        "//score/mw/com/impl:binding_independent",
        "//score/mw/com/impl/configuration:mw_com_configuration",
        "//score/mw/com/impl/plumbing:mw_com_binding_factories",
        "//score/mw/com/impl/tracing:mw_com_tracing",
        "//score/mw/com/impl:errors",
        "//score/mw/com/impl:service_instance_identifiers",
        "//score/mw/com/impl/bindings/mock_binding:mock_binding_component",
    ],
    requirements = [],
    target_compatible_with = ["@platforms//os:linux"],
    tests = [],
    visibility = ["//score/mw/com/dependability:__pkg__"],
)

dependable_element(
    name = "mw_com",
    architectural_design = ["//score/mw/com/dependability/architectural_design:software_architectural_design"],
    components = [":mw_com_component"],
    dependability_analysis = ["//score/mw/com/dependability/safety_analysis:mw_com_dependability_analysis"],
    integrity_level = "B",
    maturity = "development",
    requirements = [
        "//score/mw/com/dependability/requirements/feature_requirements:feature_requirements_ipc",
        "//score/dependability/assumed_system:assumed_system_requirements",
    ],
    target_compatible_with = ["@platforms//os:linux"],
    tests = select({
        "@score_cpp_policies//sanitizers/flags:tsan_on": [],
        "//conditions:default": ["//score/mw/com:unit_tests_default_config"],
    }),
    visibility = ["//visibility:public"],
    deps = [
        "//third_party/score_baselibs:bitmanipulation",
        "//third_party/score_baselibs:containers",
        "//third_party/score_baselibs:futurecpp",
        "//third_party/score_baselibs:os",
    ],
)
