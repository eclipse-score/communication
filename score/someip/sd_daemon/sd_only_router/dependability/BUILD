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
    name = "sd_only_router_unit_design",
    dynamic = [
        "sd_only_router_remote_offer_sequence.puml",
    ],
    static = [
        "i_message_loop_class.puml",
        "i_routing_command_sender_class.puml",
        "reboot_detector_class.puml",
        "routing_control_client_class.puml",
        "sd_only_router_class.puml",
        "sd_only_router_class_diagram.puml",
        "sd_only_router_class_diagram.rst",
    ],
    visibility = ["//score/someip/sd_daemon/sd_only_router:__pkg__"],
)
