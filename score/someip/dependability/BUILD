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
load("@score_tooling//bazel/rules/rules_score:rules_score.bzl", "dependable_element")

dependable_element(
    name = "someip",
    architectural_design = ["//score/someip/dependability/architectural_design:software_architectural_design"],
    components = [
        "//score/someip/sd_daemon:sd_daemon",
        "//score/someip/sd_client:sd_client_component",
        "//score/someip/routing_module:routing_module",
        "//score/someip/routing_control_protocol:routing_control",
        "//score/someip/sd_control_protocol:sd_control",
    ],
    dependability_analysis = [],
    integrity_level = "QM",
    maturity = "development",
    requirements = [
        "//score/someip/dependability/requirements/feature_requirements:feature_requirements_routing_module",
        "//score/someip/dependability/requirements/feature_requirements:feature_requirements_sd_client",
        "//score/someip/dependability/requirements/feature_requirements:feature_requirements_sd_daemon",
        "//score/dependability/assumed_system:assumed_system_requirements",
    ],
    target_compatible_with = ["@platforms//os:linux"],
    tests = [],
    visibility = ["//visibility:public"],
    # TODO: Revisit dependencies when the other libraries' certified scopes are complete.
    deps = [
        "//score/memory/shared/dependability:dependable_element_memory_shared",
        "//score/message_passing/dependability:dependable_element_message_passing",
        "//score/mw/com/dependability:mw_com",
        "//third_party/score_baselibs:concurrency",
        "//third_party/score_baselibs:filesystem",
        "//third_party/score_baselibs:futurecpp",
        "//third_party/score_baselibs:json",
        "//third_party/score_baselibs:mw_log",
        "//third_party/score_baselibs:quality",
        "//third_party/score_baselibs:result",
        "//third_party/score_baselibs:scope_exit",
        "//third_party/score_baselibs:static_reflection_visitor",
        "//third_party/score_baselibs:string_manipulation",
        "//third_party/score_baselibs:string_view",
    ],
)
