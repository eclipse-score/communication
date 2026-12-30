..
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

Quality Reports
===============

.. include:: quality_links.rst

Nightly quality job results are built and published to GitHub Pages after each
nightly run of the `Nightly Quality Jobs`_ workflow.

.. list-table::
   :widths: 20 45 35
   :header-rows: 1

   * - Job
     - Description
     - Report
   * - Coverage
     - Line, function, and branch coverage from C++ unit tests (gcov/lcov)
     - |coverage_report_link| · |experimental_coverage_report_link|
   * - Clang-Tidy
     - Static analysis findings (errors and warnings) across all C++ targets
     - |clang_tidy_report_link| · |experimental_clang_tidy_report_link|
   * - Clippy
     - Static analysis findings across Rust targets
     - |clippy_report_link| · |experimental_clippy_report_link|
   * - Ruff
     - Python lint findings
     - |ruff_report_link| · |experimental_ruff_report_link|
   * - CodeQL
     - MISRA C++ compliance findings via CodeQL (codeql/misra-cpp-coding-standards).
       Each configuration analyzes Linux and, when licensed, QNX; findings are
       deduplicated within that configuration. Code Scanning uses separate
       categories for standard and experimental results.
     - | |codeql_report_link| · |experimental_codeql_report_link|
       | |codeql_comparison_link|
       | |codeql_integrity_report_link|
       | |codeql_deviations_report_link|
       | |codeql_compliance_report_link|
       | |codeql_recat_report_link|

|quality_dashboard_link| · |standard_quality_dashboard_link| · |experimental_quality_dashboard_link|

.. note::

   The nightly job analyzes both configurations at the same commit, publishes
   separate coverage and findings artifacts, and provides a side-by-side KPI
   dashboard. CodeQL findings are classified as shared, standard-only, or
   experimental-only using SARIF fingerprints where available; “experimental-only”
   describes where a finding was observed and does not prove that an experimental
   feature caused it. Versioned release docs link to the unified quality-report
   archive produced for that release; ``latest`` and branch-preview docs link
   to browsable per-configuration reports from the latest nightly run.

.. _Nightly Quality Jobs: https://github.com/eclipse-score/communication/actions/workflows/nightly_quality.yml
