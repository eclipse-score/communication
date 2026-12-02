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
    "fault_trees",
)

# Root Causes
filegroup(
    name = "ftas",
    srcs = [
        "created_with_wrong_instance_idenfifier.puml",
        "skeleton_with_same_service_and_instance_id_already_exists.puml",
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
    srcs = [":ftas"],
    fta_package = "mw_com_fta",
    target_compatible_with = ["@platforms//os:linux"],
    visibility = ["//score/mw/com/dependability:__subpackages__"],
    deps = [":mw_com_failure_modes"],
)
