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

load("@bazel_skylib//rules:write_file.bzl", "write_file")
load("@rules_python//sphinxdocs:sphinx_docs_library.bzl", "sphinx_docs_library")
load("//score/someip/flags:flags.bzl", "if_someip_daemon_enabled")

write_file(
    name = "dependable_element_link",
    out = "dependable_element_link.inc",
    content = select({
        "//score/someip/flags:someip_daemon_enabled": [
            "See :doc:`/docs/sphinx/someip_index/index` for the dependable element documentation.",
        ],
        "//conditions:default": [
            "The dependable element documentation is available when building with ``--config=someip``.",
        ],
    }),
)

write_file(
    name = "dependable_element_toctree",
    out = "dependable_element_toctree.inc",
    content = if_someip_daemon_enabled([
        ".. toctree::",
        "   :hidden:",
        "",
        "   /docs/sphinx/someip_index/index",
    ]),
)

sphinx_docs_library(
    name = "someip_doc_rst",
    srcs = [
        "connection_recovery.rst",
        "connection_recovery_application_restart_sequence.puml",
        "connection_recovery_event_module_restart_sequence.puml",
        "connection_recovery_ipc_failure_client_activity.puml",
        "connection_recovery_ipc_failure_server_activity.puml",
        "connection_recovery_overview.puml",
        "connection_recovery_sd_client_states.puml",
        "connection_recovery_sd_daemon_restart_sequence.puml",
        "index.rst",
        ":dependable_element_link",
        ":dependable_element_toctree",
    ],
    prefix = "score/someip/doc/",
    visibility = ["//docs/sphinx:__pkg__"],
)
