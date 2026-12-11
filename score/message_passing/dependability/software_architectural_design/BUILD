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
    "architectural_design",
)
load("//tools/documentation:defs.bzl", "plantuml_render")

architectural_design(
    name = "message_passing_architectural_design",
    dynamic = [
        "client_server_async_integration.puml",
        "server_client_sequence_linux.puml",
        "server_client_sequence_qnx.puml",
        "server_client_os_fault_sequence_linux.puml",
        "server_client_os_fault_sequence_qnx.puml",
        "server_client_internal_fault_sequence.puml",
    ],
    internal_api = [
        "private_api.puml",
    ],
    maturity = "development",
    package = "message_passing_api",
    public_api = [
        "public_api.puml",
    ],
    static = [
        "static_design.puml",
    ],
    target_compatible_with = ["@platforms//os:linux"],
    visibility = ["//score/message_passing/dependability:__subpackages__"],
)

plantuml_render(
    name = "message_passing_architectural_design_render",
    srcs = [
        "client_server_async_integration.puml",
        "public_api.puml",
        "server_client_internal_fault_sequence.puml",
        "server_client_os_fault_sequence_linux.puml",
        "server_client_os_fault_sequence_qnx.puml",
        "server_client_sequence_linux.puml",
        "server_client_sequence_qnx.puml",
    ],
)
