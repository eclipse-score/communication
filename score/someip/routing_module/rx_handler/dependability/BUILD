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
    name = "rx_handler_unit_design",
    dynamic = [
        "someip_datagram_parser_sequence.puml",
    ],
    static = [
        "rx_handler_class.puml",
        "rx_handler_class.rst",
        "someip_datagram_parser_class.puml",
        "someip_datagram_parser_class.rst",
    ],
    visibility = ["//score/someip/routing_module/rx_handler:__pkg__"],
)
