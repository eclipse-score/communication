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
load("@score_tooling//bazel/rules/rules_score:rules_score.bzl", "architectural_design")

architectural_design(
    name = "software_architectural_design",
    dynamic = [
        "dynamic_design/proxy_create_seq.puml",
        "dynamic_design/proxy_subdiagrams/lola_proxy_creation.puml",
        "dynamic_design/proxy_subdiagrams/lola_proxy_event_creation.puml",
        "dynamic_design/skeleton_create_seq.puml",
        "dynamic_design/skeleton_offer_seq.puml",
        "dynamic_design/skeleton_subdiagrams/lola_skeleton_binding_offer.puml",
        "dynamic_design/skeleton_subdiagrams/lola_skeleton_event_binding_offer.puml",
        "dynamic_design/generic_skeleton_create_seq.puml",
        "dynamic_design/generic_skeleton_offer_seq.puml",
        "dynamic_design/generic_proxy_create_seq.puml",
        "dynamic_design/method_call.puml",
        "dynamic_design/method_setup.puml",
        "dynamic_design/event_subscription.puml",
        "dynamic_design/event_send_and_receive_data.puml",
        "dynamic_design/field_set_and_get_seq.puml",
        "dynamic_design/skeleton_stop_offer_seq.puml",
        "dynamic_design/partial_restart/proxy_auto_reconnect_seq.puml",
        "dynamic_design/partial_restart/proxy_crash_restart_seq.puml",
    ],
    internal_api = [
        "//score/mw/com/dependability/architectural_design/static_design/interfaces/internal_interfaces",
    ],
    maturity = "development",
    package = "mw_com_api",
    public_api = ["static_design/public_api.puml"],
    static = [
        "static_design/overall.puml",
        "static_design/binding_independent.puml",
        "static_design/lola_binding.puml",
        "static_design/mock_binding.puml",
        "//score/mw/com/dependability/architectural_design/static_design/interfaces/component_interactions",
    ],
    visibility = ["//score/mw/com/dependability:__subpackages__"],
)
