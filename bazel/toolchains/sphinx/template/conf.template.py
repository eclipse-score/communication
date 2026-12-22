# *******************************************************************************
# Copyright (c) 2025 Contributors to the Eclipse Foundation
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

"""
Generic Sphinx configuration template for SCORE modules.

This file is auto-generated from a template and should not be edited directly.
Template variables like {PROJECT_NAME} are replaced during Bazel build.
"""

from pathlib import Path

from sphinx.util import logging

import sphinx_conf_helpers

logger = logging.getLogger(__name__)

# Project configuration - {PROJECT_NAME} will be replaced by the module name during build
project = "{PROJECT_NAME}"
author = "S-CORE"
version = "1.0"
release = "1.0.0"
project_url = "https://github.com/eclipse-score"  # Required by score_metamodel extension

# Sphinx extensions - comprehensive list for SCORE modules
extensions = [
    "sphinx_module_ext",
    "sphinx_needs",
    "sphinx_design",
    "myst_parser",
    "sphinxcontrib.plantuml",
    "clickable_plantuml",
    "breathe",
    "trlc",
]

# -- Breathe configuration --
# Breathe projects can be set via extra_opts using Sphinx -D dot notation:
#   -Dbreathe_projects.project_name=path/to/doxygen/xml
breathe_projects = {}
breathe_default_project = ""
breathe_default_members = ("members",)
breathe_show_define_initializer = True
breathe_show_enumvalue_initializer = True

# MyST parser extensions
myst_enable_extensions = sphinx_conf_helpers.DEFAULT_MYST_ENABLE_EXTENSIONS

# Exclude patterns for Bazel builds
exclude_patterns = sphinx_conf_helpers.DEFAULT_EXCLUDE_PATTERNS

# Enable markdown rendering
source_suffix = {
    ".rst": "restructuredtext",
    ".md": "markdown",
}

# -- Options for HTML output --
html_theme = "pydata_sphinx_theme"

html_css_files = ["css/default_custom.css"]

# Professional theme configuration inspired by modern open-source projects
html_theme_options = {
    # Navigation settings
    "navigation_depth": 4,
    "collapse_navigation": False,
    "show_nav_level": 2,  # Depth of sidebar navigation
    "show_toc_level": 2,  # Depth of page table of contents
    # Header layout
    "navbar_align": "left",
    "navbar_start": ["navbar-logo"],
    "navbar_center": ["navbar-nav"],
    "navbar_end": ["navbar-icon-links", "theme-switcher"],
    # Search configuration
    "search_bar_text": "Search documentation...",
    # Footer configuration
    "footer_start": ["copyright"],
    "footer_end": ["sphinx-version"],
    # Navigation buttons
    "show_prev_next": True,
    # Logo configuration
    "logo": {
        "text": "Eclipse S-CORE",
        **({} if (Path(__file__).parent / "docs").is_dir() else {"link": "../index.html"}),
    },
    # External links - S-CORE GitHub
    "icon_links": [
        {
            "name": "S-CORE GitHub",
            "url": "https://github.com/eclipse-score/communication",
            "icon": "fab fa-github",
        }
    ],
}


# Enable numref for cross-references
numfig = True
needs_types = [
    {
        "directive": "req",
        "title": "Requirement",
        "prefix": "R_",
        "color": "#BFD8D2",
        "style": "node",
    },
    {
        "directive": "spec",
        "title": "Specification",
        "prefix": "S_",
        "color": "#FEDCD2",
        "style": "node",
    },
    {
        "directive": "impl",
        "title": "Implementation",
        "prefix": "I_",
        "color": "#DF744A",
        "style": "node",
    },
    {
        "directive": "test",
        "title": "Test Case",
        "prefix": "T_",
        "color": "#DCB239",
        "style": "node",
    },
    {
        "directive": "need",
        "title": "Need",
        "prefix": "N_",
        "color": "#9856A5",
        "style": "node",
    },
    {
        "directive": "stkh_req",
        "title": "Stakeholder Requirement",
        "prefix": "STKH_REQ_",
        "color": "#DAE8FC",
        "style": "node",
    },
    {
        "directive": "feat_req",
        "title": "Feature Requirement",
        "prefix": "FEAT_REQ_",
        "color": "#FFF2CC",
        "style": "node",
    },
    {
        "directive": "comp_req",
        "title": "Component Requirement",
        "prefix": "COMP_REQ_",
        "color": "#D5E8D4",
        "style": "node",
    },
    {
        "directive": "aou_req",
        "title": "Assumption of Use",
        "prefix": "AOU_REQ_",
        "color": "#E1D5E7",
        "style": "node",
    },
    {
        "directive": "testcase",
        "title": "Test Case",
        "prefix": "TESTCASE_",
        "color": "#D5E8D4",
        "style": "node",
    },
]
needs_fields = {
    "name": {"schema": {"type": "string"}},
    "test_type": {"schema": {"type": "string"}},
    "derivation_technique": {"schema": {"type": "string"}},
    "result": {"schema": {"type": "string"}},
    "result_text": {"schema": {"type": "string"}},
    "file": {"schema": {"type": "string"}},
    "line": {"schema": {"type": "string"}},
    "test_result": {"schema": {"type": "string"}},
    "requirement_coverage": {"schema": {"type": "string"}},
    "safety": {"schema": {"type": "string"}},
    "trlc_id": {"schema": {"type": "string"}},
    "trlc_description": {"schema": {"type": "string"}, "parse_dynamic_functions": False},
    "note": {"schema": {"type": "string"}},
    "rationale": {"schema": {"type": "string"}},
    "derived_from_versions": {
        "schema": {"type": "array", "items": {"type": "string"}}
    },
    "version": {"schema": {"type": "integer"}},
}
needs_links = {
    "derived_from": {
        "incoming": "derives",
        "outgoing": "derived_from",
    },
    "fully_verifies": {
        "incoming": "fully_verified_by",
        "outgoing": "fully_verifies",
    },
    "traces": {
        "incoming": "traced_by",
        "outgoing": "traces",
    }
}
needs_id_regex = r"^[A-Za-z0-9_.-]+$"

if tags.has("mw_com_metamodel"):
    from python.runfiles import runfiles

    score_metamodel_yaml = runfiles.Create().Rlocation(
        "_main/tools/trlc_to_needs/metamodel.yaml", source_repo=""
    )
    external_needs_source = "[]"
    needs_json_remove_defaults = False
    extensions += ["score_metamodel", "score_metrics"]
    needs_types = []

    def setup(app):
        def restore_fields(_app, config):
            config.needs_fields["derived_from_versions"] = {
                "schema": {"type": "array", "items": {"type": "string"}}
            }
            config.needs_fields["trlc_description"]["parse_dynamic_functions"] = False

        app.connect("config-inited", restore_fields, priority=100)

# Needs external-needs loading and config logging are now handled by the
# "sphinx_module_ext" extension registered above (see
# @score_tooling//bazel/rules/rules_score:src/sphinx_module_ext.py) instead of
# calling bazel_sphinx_needs directly.
suppress_warnings = sphinx_conf_helpers.DEFAULT_SUPPRESS_WARNINGS + ["myst.xref_missing"]

# Hermetic PlantUML / Graphviz / FTA-metamodel/fontconfig resolution is done
# by the "sphinx_module_ext" extension's config-inited listener (see
# sphinx_conf_helpers.init_hermetic_tools), not here: this module-level scope
# runs inside Sphinx's chdir(confdir) (eval_config_file), so resolving the
# execroot-relative PLANTUML_FONTCONFIG_DIR/FTA_METAMODEL_DIR env vars here
# would resolve them against confdir instead, producing a bogus path (see
# score_tooling docs/tooling_architecture.rst §"Hermetic tool path
# resolution"). Only the fixed-literal output format stays here.
plantuml_output_format = "svg_obj"
graphviz_output_format = "svg"
