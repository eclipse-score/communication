# *******************************************************************************
# Copyright (c) 2024 Contributors to the Eclipse Foundation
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

load(
    "@score_tooling//bazel/rules/rules_score:rules_score.bzl",
    "failure_modes",
    "fault_trees",
)

# Root Causes
filegroup(
    name = "root_causes",
    srcs = [
        "adding_new_configuration_while_existing_configuration_is_accessed_fta.puml",
        "configuration_invalid_after_adding_new_configuration_fta.puml",
        "does_not_add_new_configuration_fta.puml",
        "in_memory_configuration_wrong_fta.puml",
        "instance_specifier_does_not_resolve_to_any_instance_identifier_fta.puml",
        "instance_specifier_resolves_to_wrong_instance_identifier_fta.puml",
        "overrides_existing_configuration_fta.puml",
    ],
    visibility = ["//score/mw/com/dependability:__subpackages__"],
)

failure_modes(
    name = "mw_com_failure_modes",
    srcs = ["failure_modes.trlc"],
    target_compatible_with = ["@platforms//os:linux"],
    visibility = ["//score/mw/com/dependability:__subpackages__"],
)

fault_trees(
    name = "mw_com_fault_trees",
    srcs = [":root_causes"],
    fta_package = "mw_com_binding_independent_runtime_fta",
    target_compatible_with = ["@platforms//os:linux"],
    visibility = ["//score/mw/com/dependability:__subpackages__"],
    deps = [":mw_com_failure_modes"],
)
