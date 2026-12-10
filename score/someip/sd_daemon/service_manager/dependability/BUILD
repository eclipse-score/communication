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
load("@score_tooling//bazel/rules/rules_score:rules_score.bzl", "unit_design")

unit_design(
    name = "service_manager_unit_design",
    static = [
        "i_service_manager_class.puml",
        "service_manager_adapter_class.puml",
        "service_manager_class_diagram.puml",
        "service_manager_class_diagram.rst",
        "service_manager_threads_sequence.puml",
    ],
    visibility = ["//score/someip/sd_daemon/service_manager:__pkg__"],
)
