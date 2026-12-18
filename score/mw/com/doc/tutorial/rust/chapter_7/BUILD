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

load("@rules_rust//rust:defs.bzl", "rust_binary")

# The producer and the consumer have their own configuration file, because every process needs its own
# applicationID.
rust_binary(
    name = "method_producer_app",
    srcs = [
        "method_producer.rs",
        "producer_main.rs",
    ],
    crate_root = "producer_main.rs",
    data = [
        "etc/producer_config.json",
        "//score/mw/com/doc/tutorial/rust/common:config",
    ],
    env = {
        "MW_LOG_CONFIG_FILE": "score/mw/com/doc/tutorial/rust/common/etc/logging.json",
    },
    features = ["link_std_cpp_lib"],
    deps = [
        "//score/mw/com/doc/tutorial/rust/common",
        "//score/mw/com/doc/tutorial/rust/common/com-api-gen",
        "//score/mw/com/rust:score_com",
        "@score_baselibs//score/log_rust/score_log",
        "@score_communication_crate_index//:clap",
    ],
)

rust_binary(
    name = "method_consumer_app",
    srcs = [
        "consumer_main.rs",
        "method_consumer.rs",
    ],
    crate_root = "consumer_main.rs",
    data = [
        "etc/consumer_config.json",
        "//score/mw/com/doc/tutorial/rust/common:config",
    ],
    env = {
        "MW_LOG_CONFIG_FILE": "score/mw/com/doc/tutorial/rust/common/etc/logging.json",
    },
    features = ["link_std_cpp_lib"],
    deps = [
        "//score/mw/com/doc/tutorial/rust/common",
        "//score/mw/com/doc/tutorial/rust/common/com-api-gen",
        "//score/mw/com/rust:score_com",
        "@score_baselibs//score/log_rust/score_log",
        "@score_communication_crate_index//:clap",
        "@score_communication_crate_index//:futures",
    ],
)

filegroup(
    name = "doc_files",
    srcs = glob([
        "*.rst",
        "*.rs",
        "etc/*.json",
    ]),
    visibility = ["//score/mw/com/doc/tutorial/rust:__pkg__"],
)
