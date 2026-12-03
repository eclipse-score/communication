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

load(
    "@score_tooling//bazel/rules/rules_score:rules_score.bzl",
    "failure_modes",
)

# Root Causes
filegroup(
    name = "ftas",
    srcs = [
        "allocate/allocate_in_wrong_memory_fta.puml",
        "allocate/allocates_already_allocated_memory_fta.puml",
        "allocate/to_few_memory_allocated_fta.puml",
        "allocate/too_much_memory_allocated_fta.puml",
        "allocate/wrongly_alligned_memory_allocated_fta.puml",
    ],
    visibility = ["//score/mw/com/dependability/safety_analysis/failure_modes_and_ftas/binding_independent/skeleton_and_service_elements:__pkg__"],
)

failure_modes(
    name = "mw_com_failure_modes",
    srcs = ["failure_modes.trlc"],
    target_compatible_with = ["@platforms//os:linux"],
    visibility = ["//score/mw/com/dependability:__subpackages__"],
)

