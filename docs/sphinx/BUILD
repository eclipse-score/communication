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

load("@rules_python//python:defs.bzl", "py_test")
load("@rules_python//sphinxdocs:sphinx_docs_library.bzl", "sphinx_docs_library")
load(
    "@score_tooling//bazel/rules/rules_score:rules_score.bzl",
    "filter_execpath",
    "sphinx_module",
)
load("//bazel/rules:expand_template.bzl", "expand_template")
load("//bazel/rules:generate_quality_links.bzl", "generate_quality_links")
load("//docs/sphinx/utils:defs.bzl", "generate_api_rst")
load("//score/someip/flags:flags.bzl", "if_someip_daemon_enabled")

expand_template(
    name = "index_rst",
    out = "index.rst",
    substitutions = select({
        "//score/someip/flags:someip_daemon_enabled": {
            "@SOMEIP_OVERVIEW@": """**SOME/IP** connects mw::com enabled applications to SOME/IP networks. A service discovery daemon
handles SOME/IP-SD and a routing module maps SOME/IP event notifications
onto LoLa services.""",
            "@TABLE_WIDTHS@": "25 25 25 25",
            "@SOMEIP_TABLE_HEADER@": "     - :doc:`SOME/IP <score/someip/doc/index>`",
            "@SOMEIP_TABLE_BODY@": """     - SOME/IP service discovery and routing.
       Bridges SOME/IP networks to LoLa.""",
            "@SOMEIP_TOCTREE@": "   score/someip/doc/index",
        },
        "//conditions:default": {
            "@SOMEIP_OVERVIEW@": "",
            "@TABLE_WIDTHS@": "34 33 33",
            "@SOMEIP_TABLE_HEADER@": "",
            "@SOMEIP_TABLE_BODY@": "",
            "@SOMEIP_TOCTREE@": "",
        },
    }),
    template = "index.rst.in",
)

genrule(
    name = "traceability_page",
    srcs = ["traceability.rst.in"],
    outs = ["traceability.rst"],
    cmd = "cp $< $@",
)

genrule(
    name = "traceability_data",
    testonly = True,
    srcs = [
        "//score/mw/com/dependability:needs_json",
        "@mw_com_test_results//:test_needs.json",
    ],
    outs = [
        "traceability_requirements.json",
        "traceability_tests.json",
    ],
    cmd = "$(location //tools/trlc_to_needs:native_needs)" +
          " --requirements $(location //score/mw/com/dependability:needs_json)" +
          " --tests $(location @mw_com_test_results//:test_needs.json)" +
          " --requirements-output $(location traceability_requirements.json)" +
          " --tests-output $(location traceability_tests.json)",
    tools = ["//tools/trlc_to_needs:native_needs"],
)

py_test(
    name = "someip_documentation_test",
    srcs = ["someip_documentation_test.py"],
    args = ["$(rootpath :sphinx_doc)"] + select({
        "//score/someip/flags:someip_daemon_enabled": ["enabled"],
        "//conditions:default": ["disabled"],
    }),
    data = [":sphinx_doc"],
)

# Capture the Doxygen XML output for Breathe
sphinx_docs_library(
    name = "doxygen_xml",
    srcs = ["//score/mw/com/design/doxygen_build:generate_doxygen"],
)

# Expose version flyout assets so docs/sphinx/utils targets can reference them
exports_files(
    [
        "_static/css/version_flyout.css",
        "_static/js/version_flyout.js",
    ],
    visibility = ["//docs/sphinx/utils:__pkg__"],
)

# Static assets for Sphinx documentation
filegroup(
    name = "static_assets",
    srcs = glob(["_static/**/*"]),
)

# Generate RST files from @api tagged items using custom Starlark rule
generate_api_rst(
    name = "generate_api_rst",
    doxygen_xml = "//score/mw/com/design/doxygen_build:generate_doxygen",
    output_dir = "generated",
    project_name = "mw::com",
)

# Generate RST substitution definitions for quality report links.
# Content depends on --define=DOCS_VERSION and --define=DOCS_BASE_URL.
generate_quality_links(
    name = "quality_links",
    visibility = ["//visibility:private"],
)

filter_execpath(
    name = "breathe_doxygen_xml",
    filter_pattern = "doxygen_build/xml",
    flag = "-Dbreathe_projects.doxygen_build",
    target = "//docs/sphinx:doxygen_xml",
)

# Build Sphinx documentation
sphinx_module(
    name = "sphinx_doc",
    testonly = True,
    sphinx_tags = ["mw_com_metamodel"],
    srcs =
        [
            "lola.rst",
            "memory_shared.rst",
            "message_passing.rst",
            "quality_reports.rst",
            ":doxygen_xml",
            ":generate_api_rst",
            ":index_rst",
            ":quality_links",
            ":static_assets",
            ":traceability_page",
            ":traceability_data",
        ] + if_someip_daemon_enabled(["someip.rst"]),
    docs_library_deps = [
        "//score/mw/com/dependability:mw_com_rst",
        "//score/message_passing/dependability:dependable_element_message_passing_rst",
        "//score/memory/shared/dependability:dependable_element_memory_shared_rst",
        "//:contributing_md",
        "//score/mw/com:readme_md",
        "//score/mw/com/doc:architecture_overview_md",
        "//score/mw/com/doc/tutorial:tutorial_rst",
        "//score/mw/com/gateway/transport_layer:transport_h_doc",
    ] + if_someip_daemon_enabled([
        "//score/someip/doc:someip_doc_rst",
        "//score/someip/dependability:someip_rst",
    ]),
    exec_compatible_with = ["@platforms//os:linux"],
    extra_opts = [
        "-Dbreathe_default_project=doxygen_build",
        "-W",
    ],
    extra_opts_targets = [
        # Pass location of Doxygen XML output to Breathe via -D option
        ":breathe_doxygen_xml",
    ],
    index = "index.rst",
    target_compatible_with = ["@platforms//os:linux"],
    visibility = ["//score/message_passing/dependability/software_unit_design:__pkg__"],
    deps = [],
)

genrule(
    name = "metrics_json",
    testonly = True,
    srcs = [":sphinx_doc"],
    outs = ["metrics.json"],
    cmd = "cp $(location :sphinx_doc)/metrics.json $@",
    visibility = ["//visibility:public"],
)
