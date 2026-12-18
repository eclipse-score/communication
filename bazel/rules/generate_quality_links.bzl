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
"""Generate quality_links.rst containing RST substitution definitions.

The content depends on two --define flags supplied at build time:

  --define=DOCS_VERSION=latest          (push to main / nightly)
  --define=DOCS_VERSION=v1.2.3          (tagged release)
  --define=DOCS_VERSION=preview/my-branch (branch preview)
  --define=DOCS_BASE_URL=https://...    (GitHub Pages base URL)

When neither flag is set (local bazel build), the substitutions expand to
plain text that describes how to obtain the reports locally.

Usage in docs/sphinx/BUILD:

  load("//bazel/rules:generate_quality_links.bzl", "generate_quality_links")

  generate_quality_links(name = "quality_links")

Then add ":quality_links" to sphinx_module srcs, and in quality_reports.rst:

  .. include:: quality_links.rst
"""

visibility(["//..."])

def _generate_quality_links_impl(ctx):
    docs_version = ctx.var.get("DOCS_VERSION", "")
    docs_base_url = ctx.var.get("DOCS_BASE_URL", "").rstrip("/")

    def _release_asset_url(base_url, version, asset_suffix):
        if not version.startswith("v") or not base_url.startswith("https://"):
            return ""
        url_without_scheme = base_url[8:]
        url_parts = url_without_scheme.split("/")
        if len(url_parts) < 2:
            return ""
        host = url_parts[0]
        repo = url_parts[1]
        if not (host.endswith(".github.io") and repo):
            return ""
        owner = host[:-len(".github.io")]
        if owner.endswith("."):
            owner = owner[:-1]
        if not owner:
            return ""
        return (
            "https://github.com/" + owner + "/" + repo +
            "/releases/download/" + version + "/" +
            repo + "_" + asset_suffix + "_" + version + ".zip"
        )

    release_quality_reports_asset_url = _release_asset_url(docs_base_url, docs_version, "quality_reports")

    if docs_version == "latest":
        # Both configurations are published alongside the latest docs.
        coverage_ref = "`Standard <quality/standard/coverage/index.html>`__"
        experimental_coverage_ref = "`Experimental <quality/experimental/coverage/index.html>`__"
        dashboard_ref = "`Quality comparison <quality/index.html>`__"
        standard_dashboard_ref = "`Standard dashboard <quality/standard/index.html>`__"
        experimental_dashboard_ref = "`Experimental dashboard <quality/experimental/index.html>`__"
        clang_tidy_ref = "`Standard <quality/standard/clang-tidy.sarif>`__"
        experimental_clang_tidy_ref = "`Experimental <quality/experimental/clang-tidy.sarif>`__"
        clippy_ref = "`Standard <quality/standard/clippy.sarif>`__"
        experimental_clippy_ref = "`Experimental <quality/experimental/clippy.sarif>`__"
        ruff_ref = "`Standard <quality/standard/ruff.sarif>`__"
        experimental_ruff_ref = "`Experimental <quality/experimental/ruff.sarif>`__"
        codeql_ref = "`Standard <quality/standard/codeql_findings.sarif>`__"
        experimental_codeql_ref = "`Experimental <quality/experimental/codeql_findings.sarif>`__"
        codeql_comparison_ref = "`Finding comparison <quality/index.html#codeql-finding-comparison>`__"
        codeql_integrity_ref = "`Database integrity <quality/standard/codeql/database_integrity_report.md>`__"
        codeql_deviations_ref = "`Deviations <quality/standard/codeql/deviations_report.md>`__"
        codeql_compliance_ref = "`Compliance summary <quality/standard/codeql/guideline_compliance_summary.md>`__"
        codeql_recat_ref = "`Recategorizations <quality/standard/codeql/guideline_recategorizations_report.md>`__"
    elif docs_version and docs_base_url:
        # Release reports are uploaded as one archive. Preview and experimental
        # docs do not have a release archive, so they use the latest reports.
        latest = docs_base_url + "/latest"
        if release_quality_reports_asset_url:
            coverage_ref = ("`Coverage reports (release archive) <" +
                            release_quality_reports_asset_url + ">`__")
            experimental_coverage_ref = ("`Experimental coverage (release archive) <" +
                                         release_quality_reports_asset_url + ">`__")
            dashboard_ref = ("`Quality comparison (release archive) <" +
                             release_quality_reports_asset_url + ">`__")
            standard_dashboard_ref = ("`Standard dashboard (release archive) <" +
                                      release_quality_reports_asset_url + ">`__")
            experimental_dashboard_ref = ("`Experimental dashboard (release archive) <" +
                                          release_quality_reports_asset_url + ">`__")
            clang_tidy_ref = ("`Standard Clang-Tidy (release archive) <" +
                              release_quality_reports_asset_url + ">`__")
            experimental_clang_tidy_ref = ("`Experimental Clang-Tidy (release archive) <" +
                                           release_quality_reports_asset_url + ">`__")
            clippy_ref = ("`Standard Clippy (release archive) <" +
                          release_quality_reports_asset_url + ">`__")
            experimental_clippy_ref = ("`Experimental Clippy (release archive) <" +
                                       release_quality_reports_asset_url + ">`__")
            ruff_ref = ("`Standard Ruff (release archive) <" +
                        release_quality_reports_asset_url + ">`__")
            experimental_ruff_ref = ("`Experimental Ruff (release archive) <" +
                                     release_quality_reports_asset_url + ">`__")
            codeql_ref = ("`Standard CodeQL findings (release archive) <" +
                          release_quality_reports_asset_url + ">`__")
            experimental_codeql_ref = ("`Experimental CodeQL findings (release archive) <" +
                                       release_quality_reports_asset_url + ">`__")
            codeql_comparison_ref = ("`CodeQL comparison (release archive) <" +
                                     release_quality_reports_asset_url + ">`__")
            codeql_integrity_ref = ("`Database integrity (release archive) <" +
                                    release_quality_reports_asset_url + ">`__")
            codeql_deviations_ref = ("`Deviations (release archive) <" +
                                     release_quality_reports_asset_url + ">`__")
            codeql_compliance_ref = ("`Compliance summary (release archive) <" +
                                     release_quality_reports_asset_url + ">`__")
            codeql_recat_ref = ("`Recategorizations (release archive) <" +
                                release_quality_reports_asset_url + ">`__")
        else:
            coverage_ref = ("`Standard (latest) <" + latest +
                            "/quality/standard/coverage/index.html>`__")
            standard_dashboard_ref = ("`Standard dashboard (latest) <" + latest +
                                      "/quality/standard/index.html>`__")
            clang_tidy_ref = ("`Standard Clang-Tidy (latest) <" + latest +
                              "/quality/standard/clang-tidy.sarif>`__")
            experimental_coverage_ref = ("`Experimental (latest) <" + latest +
                                         "/quality/experimental/coverage/index.html>`__")
            dashboard_ref = ("`Quality comparison (latest) <" + latest +
                             "/quality/index.html>`__")
            experimental_dashboard_ref = ("`Experimental dashboard (latest) <" + latest +
                                          "/quality/experimental/index.html>`__")
            experimental_clang_tidy_ref = ("`Experimental Clang-Tidy (latest) <" + latest +
                                           "/quality/experimental/clang-tidy.sarif>`__")
            clippy_ref = ("`Standard Clippy (latest) <" + latest +
                          "/quality/standard/clippy.sarif>`__")
            experimental_clippy_ref = ("`Experimental Clippy (latest) <" + latest +
                                       "/quality/experimental/clippy.sarif>`__")
            ruff_ref = ("`Standard Ruff (latest) <" + latest +
                        "/quality/standard/ruff.sarif>`__")
            experimental_ruff_ref = ("`Experimental Ruff (latest) <" + latest +
                                     "/quality/experimental/ruff.sarif>`__")
            codeql_ref = ("`Standard CodeQL findings (latest) <" + latest +
                          "/quality/standard/codeql_findings.sarif>`__")
            codeql_integrity_ref = ("`Database integrity (latest) <" + latest +
                                    "/quality/standard/codeql/database_integrity_report.md>`__")
            codeql_deviations_ref = ("`Deviations (latest) <" + latest +
                                     "/quality/standard/codeql/deviations_report.md>`__")
            codeql_compliance_ref = ("`Compliance summary (latest) <" + latest +
                                     "/quality/standard/codeql/guideline_compliance_summary.md>`__")
            codeql_recat_ref = ("`Recategorizations (latest) <" + latest +
                                "/quality/standard/codeql/guideline_recategorizations_report.md>`__")
            experimental_codeql_ref = ("`Experimental CodeQL findings (latest) <" + latest +
                                       "/quality/experimental/codeql_findings.sarif>`__")
            codeql_comparison_ref = ("`CodeQL comparison (latest) <" + latest +
                                     "/quality/index.html#codeql-finding-comparison>`__")
    else:
        # local build — no published reports; show the equivalent bazel command
        coverage_ref = (
            "*local build, standard* — run " +
            "``bazel run //quality/coverage:generate_coverage_html``"
        )
        experimental_coverage_ref = (
            "*local build, experimental* — run " +
            "``bazel coverage --config=activate_all_experimental_features //...``"
        )
        dashboard_ref = (
            "*local build* — comparison dashboard only available on GitHub Pages"
        )
        standard_dashboard_ref = "*local build* — dashboard only available on GitHub Pages"
        experimental_dashboard_ref = standard_dashboard_ref
        clang_tidy_ref = (
            "*local build* — run " +
            "``bazel test --config=clang-tidy //...``"
        )
        experimental_clang_tidy_ref = (
            "*local build* — run " +
            "``bazel test --config=activate_all_experimental_features --config=clang-tidy //...``"
        )
        clippy_ref = "*local build* — run ``bazel test --config=clippy //...``"
        experimental_clippy_ref = (
            "*local build* — run " +
            "``bazel test --config=activate_all_experimental_features --config=clippy //...``"
        )
        ruff_ref = "*local build* — run ``bazel test --config=ruff //...``"
        experimental_ruff_ref = (
            "*local build* — run " +
            "``bazel test --config=activate_all_experimental_features --config=ruff //...``"
        )
        codeql_ref = (
            "*local build* — run " +
            "``bazel run //quality/static_analysis:codeql_lint``"
        )
        experimental_codeql_ref = (
            "*local build* — run " +
            "``bazel run //quality/static_analysis:codeql_lint -- --build-config activate_all_experimental_features``"
        )
        codeql_comparison_ref = "*local build* — comparison only available on GitHub Pages"
        codeql_report_hint = (
            "*local build* — run " +
            "``bazel run //quality/static_analysis:codeql_lint``"
        )
        codeql_integrity_ref = codeql_report_hint
        codeql_deviations_ref = codeql_report_hint
        codeql_compliance_ref = codeql_report_hint
        codeql_recat_ref = codeql_report_hint
    content = (
        ":orphan:\n\n" +
        ".. |coverage_report_link| replace:: " + coverage_ref + "\n" +
        ".. |experimental_coverage_report_link| replace:: " + experimental_coverage_ref + "\n" +
        ".. |quality_dashboard_link| replace:: " + dashboard_ref + "\n" +
        ".. |standard_quality_dashboard_link| replace:: " + standard_dashboard_ref + "\n" +
        ".. |experimental_quality_dashboard_link| replace:: " + experimental_dashboard_ref + "\n" +
        ".. |clang_tidy_report_link| replace:: " + clang_tidy_ref + "\n" +
        ".. |experimental_clang_tidy_report_link| replace:: " + experimental_clang_tidy_ref + "\n" +
        ".. |clippy_report_link| replace:: " + clippy_ref + "\n" +
        ".. |experimental_clippy_report_link| replace:: " + experimental_clippy_ref + "\n" +
        ".. |ruff_report_link| replace:: " + ruff_ref + "\n" +
        ".. |experimental_ruff_report_link| replace:: " + experimental_ruff_ref + "\n" +
        ".. |codeql_report_link| replace:: " + codeql_ref + "\n" +
        ".. |experimental_codeql_report_link| replace:: " + experimental_codeql_ref + "\n" +
        ".. |codeql_comparison_link| replace:: " + codeql_comparison_ref + "\n" +
        ".. |codeql_integrity_report_link| replace:: " + codeql_integrity_ref + "\n" +
        ".. |codeql_deviations_report_link| replace:: " + codeql_deviations_ref + "\n" +
        ".. |codeql_compliance_report_link| replace:: " + codeql_compliance_ref + "\n" +
        ".. |codeql_recat_report_link| replace:: " + codeql_recat_ref + "\n"
    )

    output = ctx.actions.declare_file(ctx.label.name + ".rst")
    ctx.actions.write(output, content)
    return [DefaultInfo(files = depset([output]))]

generate_quality_links = rule(
    implementation = _generate_quality_links_impl,
    attrs = {},
    doc = """
    Generates RST substitutions for the standard and experimental quality
    reports and dashboards.

    Values are derived from --define=DOCS_VERSION and --define=DOCS_BASE_URL.
    """,
)
