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

import json
import importlib.util
import os
import pathlib
import sys
import tempfile
import unittest


_MODULE_PATH = pathlib.Path(__file__).with_name("generate_dashboard.py")
_SPEC = importlib.util.spec_from_file_location("generate_dashboard", _MODULE_PATH)
assert _SPEC is not None and _SPEC.loader is not None
generate_dashboard = importlib.util.module_from_spec(_SPEC)
_SPEC.loader.exec_module(generate_dashboard)


class GenerateDashboardTest(unittest.TestCase):
    def test_load_linter_findings_reads_sarif_levels(self) -> None:
        with tempfile.TemporaryDirectory() as tmp_dir:
            sarif_path = pathlib.Path(tmp_dir) / "clang-tidy.sarif"
            sarif_path.write_text(
                json.dumps(
                    {
                        "$schema": "https://docs.oasis-open.org/sarif/sarif/v2.1.0/errata01/os/schemas/sarif-schema-2.1.0.json",
                        "version": "2.1.0",
                        "runs": [
                            {
                                "tool": {
                                    "driver": {
                                        "name": "ClangTidy",
                                    },
                                },
                                "results": [
                                    {
                                        "level": "warning",
                                        "message": {"text": "unused variable"},
                                        "locations": [
                                            {
                                                "physicalLocation": {
                                                    "artifactLocation": {
                                                        "uri": "./src/foo.cc",
                                                        "uriBaseId": "%SRCROOT%",
                                                    },
                                                    "region": {
                                                        "startLine": 7,
                                                        "startColumn": 4,
                                                    },
                                                },
                                            },
                                        ],
                                    },
                                    {
                                        "level": "error",
                                        "message": {"text": "null dereference"},
                                        "locations": [
                                            {
                                                "physicalLocation": {
                                                    "artifactLocation": {
                                                        "uri": "./src/bar.cc",
                                                        "uriBaseId": "%SRCROOT%",
                                                    },
                                                    "region": {
                                                        "startLine": 12,
                                                        "startColumn": 9,
                                                    },
                                                },
                                            },
                                        ],
                                    },
                                ],
                            },
                        ],
                    }
                ),
                encoding="utf-8",
            )

            findings = generate_dashboard.load_linter_findings(sarif_path)

        self.assertIsNotNone(findings)
        self.assertEqual(findings["errors"], 1)
        self.assertEqual(findings["warnings"], 1)
        self.assertEqual(findings["notes"], 0)
        self.assertEqual(findings["total"], 2)
        self.assertEqual(findings["findings"][0]["path"], "./src/foo.cc")
        self.assertEqual(findings["findings"][0]["name"], "")
        self.assertEqual(findings["findings"][1]["line"], 12)

    def test_load_codeql_sarif_resolves_merged_rule_id_and_severity(self) -> None:
        """Regression test: after Sarif.Multitool merge, CodeQL results carry a
        nested "rule": {"id", "index"} instead of a top-level "ruleId" string,
        and have no top-level "level" (severity comes from the rule's
        defaultConfiguration.level). load_codeql_sarif must still resolve the
        rule name and classify severity correctly instead of miscounting
        everything as a "recommendation"."""
        with tempfile.TemporaryDirectory() as tmp_dir:
            sarif_path = pathlib.Path(tmp_dir) / "codeql-nightly.sarif"
            sarif_path.write_text(
                json.dumps(
                    {
                        "version": "2.1.0",
                        "runs": [
                            {
                                "tool": {
                                    "driver": {
                                        "name": "CodeQL",
                                        "rules": [
                                            {
                                                "id": "cpp/misra/no-c-style-or-functional-casts",
                                                "defaultConfiguration": {"level": "error"},
                                            },
                                            {
                                                "id": "cpp/misra/empty-loop-body",
                                                "defaultConfiguration": {"level": "warning"},
                                            },
                                        ],
                                    },
                                },
                                "results": [
                                    {
                                        "ruleIndex": 0,
                                        "rule": {
                                            "id": "cpp/misra/no-c-style-or-functional-casts",
                                            "index": 0,
                                        },
                                        "message": {"text": "avoid C-style casts"},
                                        "locations": [
                                            {
                                                "physicalLocation": {
                                                    "artifactLocation": {"uri": "score/example/src/main.cc"},
                                                    "region": {"startLine": 42},
                                                },
                                            },
                                        ],
                                    },
                                    {
                                        "ruleIndex": 1,
                                        "rule": {
                                            "id": "cpp/misra/empty-loop-body",
                                            "index": 1,
                                        },
                                        "message": {"text": "empty loop body"},
                                        "locations": [
                                            {
                                                "physicalLocation": {
                                                    "artifactLocation": {"uri": "score/example/src/main.cc"},
                                                    "region": {"startLine": 55},
                                                },
                                            },
                                        ],
                                    },
                                ],
                            },
                        ],
                    }
                ),
                encoding="utf-8",
            )

            codeql = generate_dashboard.load_codeql_sarif(sarif_path)

        self.assertIsNotNone(codeql)
        self.assertEqual(codeql["errors"], 1)
        self.assertEqual(codeql["warnings"], 1)
        self.assertEqual(codeql["recommendations"], 0)
        self.assertEqual(codeql["total"], 2)
        self.assertEqual(codeql["findings"][0]["name"], "cpp/misra/no-c-style-or-functional-casts")
        self.assertEqual(codeql["findings"][0]["severity"], "error")
        self.assertEqual(codeql["findings"][1]["severity"], "warning")

    def test_compare_codeql_findings_classifies_variant_differences(self) -> None:
        with tempfile.TemporaryDirectory() as tmp_dir:
            standard_path = pathlib.Path(tmp_dir) / "standard.sarif"
            experimental_path = pathlib.Path(tmp_dir) / "experimental.sarif"

            def write_sarif(path: pathlib.Path, fingerprints: list[str]) -> None:
                path.write_text(
                    json.dumps(
                        {
                            "version": "2.1.0",
                            "runs": [
                                {
                                    "tool": {"driver": {"name": "CodeQL"}},
                                    "results": [
                                        {
                                            "ruleId": "cpp/misra/example",
                                            "partialFingerprints": {
                                                "primaryLocationLineHash": "same-line-content",
                                                "primaryLocationStartColumnFingerprint": fingerprint,
                                            },
                                            "message": {"text": "finding " + fingerprint},
                                            "locations": [
                                                {
                                                    "physicalLocation": {
                                                        "artifactLocation": {"uri": "src/example.cc"},
                                                        "region": {"startLine": 10},
                                                    },
                                                },
                                            ],
                                        }
                                        for fingerprint in fingerprints
                                    ],
                                },
                            ],
                        }
                    ),
                    encoding="utf-8",
                )

            write_sarif(standard_path, ["shared", "standard-only"])
            write_sarif(experimental_path, ["shared", "experimental-only"])

            comparison = generate_dashboard.compare_codeql_findings(standard_path, experimental_path)

        self.assertEqual(comparison["shared"], 1)
        self.assertEqual(comparison["standard_only"], 1)
        self.assertEqual(comparison["experimental_only"], 1)
        self.assertEqual(comparison["total_standard"], 2)
        self.assertEqual(comparison["total_experimental"], 2)

    def test_comparison_dashboard_shows_both_configurations_and_codeql_delta(self) -> None:
        standard = {
            "label": "Standard",
            "coverage": {
                "line_pct": 75.0,
                "lines": "3/4",
                "func_pct": 50.0,
                "funcs": "1/2",
                "branch_pct": 25.0,
                "branches": "1/4",
            },
            "clang_tidy": {"errors": 1, "warnings": 2, "total": 3},
            "clippy": {"errors": 0, "warnings": 1, "total": 1},
            "codeql": {"errors": 1, "warnings": 0, "recommendations": 0, "total": 1},
        }
        experimental = {
            "label": "Experimental",
            "coverage": {
                "line_pct": 80.0,
                "lines": "4/5",
                "func_pct": 60.0,
                "funcs": "3/5",
                "branch_pct": 50.0,
                "branches": "2/4",
            },
            "clang_tidy": {"errors": 2, "warnings": 2, "total": 4},
            "clippy": {"errors": 0, "warnings": 2, "total": 2},
            "codeql": {"errors": 1, "warnings": 1, "recommendations": 0, "total": 2},
        }
        codeql_comparison = {
            "shared": 1,
            "standard_only": 0,
            "experimental_only": 1,
            "total_standard": 1,
            "total_experimental": 2,
        }

        html = generate_dashboard.render_comparison_dashboard(
            standard,
            experimental,
            codeql_comparison,
            "2026-01-01 00:00 UTC",
        )

        self.assertIn("Standard configuration", html)
        self.assertIn("Experimental configuration", html)
        self.assertIn("75.0%", html)
        self.assertIn("80.0%", html)
        self.assertIn("Experimental-only CodeQL findings", html)
        self.assertIn("not proof that experimental code caused the finding", html)

    def test_main_generates_dashboard_from_linter_and_codeql_sarif(self) -> None:
        with tempfile.TemporaryDirectory() as tmp_dir:
            tmp_path = pathlib.Path(tmp_dir)
            lcov_path = tmp_path / "coverage.dat"
            clang_tidy_path = tmp_path / "clang-tidy.sarif"
            clippy_path = tmp_path / "clippy.sarif"
            ruff_path = tmp_path / "ruff.sarif"
            codeql_path = tmp_path / "codeql.sarif"
            html_path = tmp_path / "index.html"
            history_path = tmp_path / "history.json"
            summary_path = tmp_path / "summary.md"

            lcov_path.write_text(
                "\n".join(
                    [
                        "SF:src/demo.cc",
                        "DA:1,1",
                        "DA:2,0",
                        "LF:2",
                        "LH:1",
                        "FNF:1",
                        "FNH:1",
                        "BRF:2",
                        "BRH:1",
                        "end_of_record",
                    ]
                ),
                encoding="utf-8",
            )
            clang_tidy_path.write_text(
                json.dumps(
                    {
                        "$schema": "https://docs.oasis-open.org/sarif/sarif/v2.1.0/errata01/os/schemas/sarif-schema-2.1.0.json",
                        "version": "2.1.0",
                        "runs": [
                            {
                                "tool": {"driver": {"name": "ClangTidy"}},
                                "results": [
                                    {
                                        "level": "warning",
                                        "message": {"text": "use nullptr [modernize-use-nullptr]"},
                                        "locations": [
                                            {
                                                "physicalLocation": {
                                                    "artifactLocation": {
                                                        "uri": "./src/demo.cc",
                                                        "uriBaseId": "%SRCROOT%",
                                                    },
                                                    "region": {
                                                        "startLine": 4,
                                                        "startColumn": 2,
                                                    },
                                                },
                                            },
                                        ],
                                    },
                                    {
                                        "level": "error",
                                        "message": {"text": "analyzer error [clang-analyzer-core.CallAndMessage]"},
                                        "locations": [
                                            {
                                                "physicalLocation": {
                                                    "artifactLocation": {
                                                        "uri": "./src/demo.cc",
                                                        "uriBaseId": "%SRCROOT%",
                                                    },
                                                    "region": {
                                                        "startLine": 11,
                                                        "startColumn": 6,
                                                    },
                                                },
                                            },
                                        ],
                                    },
                                ],
                            },
                        ],
                    }
                ),
                encoding="utf-8",
            )
            clippy_path.write_text(
                json.dumps(
                    {
                        "$schema": "https://docs.oasis-open.org/sarif/sarif/v2.1.0/errata01/os/schemas/sarif-schema-2.1.0.json",
                        "version": "2.1.0",
                        "runs": [
                            {
                                "tool": {
                                    "driver": {
                                        "name": "clippy",
                                        "informationUri": "https://rust-lang.github.io/rust-clippy/",
                                        "rules": [
                                            {
                                                "id": "clippy::needless_return",
                                                "fullDescription": {
                                                    "text": "lint docs",
                                                },
                                                "helpUri": "https://rust-lang.github.io/rust-clippy/master/index.html#needless_return",
                                            },
                                        ],
                                    },
                                },
                                "results": [
                                    {
                                        "ruleId": "clippy::needless_return",
                                        "ruleIndex": 0,
                                        "level": "warning",
                                        "message": {"text": "remove needless return"},
                                        "locations": [
                                            {
                                                "physicalLocation": {
                                                    "artifactLocation": {
                                                        "uri": "score/example/src/main.rs",
                                                    },
                                                    "region": {
                                                        "startLine": 18,
                                                        "startColumn": 9,
                                                        "endLine": 18,
                                                        "endColumn": 21,
                                                    },
                                                },
                                            },
                                        ],
                                        "relatedLocations": [
                                            {
                                                "physicalLocation": {
                                                    "artifactLocation": {
                                                        "uri": "score/example/src/main.rs",
                                                    },
                                                    "region": {
                                                        "startLine": 16,
                                                        "startColumn": 9,
                                                        "endLine": 16,
                                                        "endColumn": 32,
                                                    },
                                                },
                                                "message": {
                                                    "text": "consider removing explicit return",
                                                },
                                            },
                                        ],
                                    },
                                    {
                                        "level": "note",
                                        "message": {"text": "style note"},
                                        "locations": [
                                            {
                                                "physicalLocation": {
                                                    "artifactLocation": {
                                                        "uri": "score/example/src/main.rs",
                                                    },
                                                    "region": {
                                                        "startLine": 23,
                                                        "startColumn": 5,
                                                    },
                                                },
                                            },
                                        ],
                                    },
                                ],
                            },
                        ],
                    }
                ),
                encoding="utf-8",
            )
            ruff_path.write_text(
                json.dumps(
                    {
                        "version": "2.1.0",
                        "runs": [
                            {
                                "tool": {"driver": {"name": "ruff"}},
                                "results": [
                                    {
                                        "ruleId": "F401",
                                        "level": "warning",
                                        "message": {"text": "unused import"},
                                        "locations": [
                                            {
                                                "physicalLocation": {
                                                    "artifactLocation": {"uri": "quality/example.py"},
                                                    "region": {"startLine": 3},
                                                },
                                            },
                                        ],
                                    },
                                ],
                            },
                        ],
                    }
                ),
                encoding="utf-8",
            )
            codeql_path.write_text(
                json.dumps(
                    {
                        "version": "2.1.0",
                        "runs": [
                            {
                                "tool": {
                                    "driver": {
                                        "name": "CodeQL",
                                        "rules": [
                                            {
                                                "id": "cpp/misra/rule",
                                                "defaultConfiguration": {"level": "warning"},
                                            },
                                        ],
                                    },
                                },
                                "results": [
                                    {
                                        "ruleIndex": 0,
                                        "rule": {"id": "cpp/misra/rule", "index": 0},
                                        "message": {"text": "Example finding"},
                                        "locations": [
                                            {
                                                "physicalLocation": {
                                                    "artifactLocation": {"uri": "src/demo.cc"},
                                                    "region": {"startLine": 9},
                                                },
                                            },
                                        ],
                                    },
                                ],
                            },
                        ],
                    }
                ),
                encoding="utf-8",
            )

            previous_argv = sys.argv[:]
            previous_summary = os.environ.get("GITHUB_STEP_SUMMARY")
            sys.argv = [
                "generate_dashboard.py",
                "--lcov",
                str(lcov_path),
                "--clang-tidy",
                str(clang_tidy_path),
                "--clippy",
                str(clippy_path),
                "--ruff",
                str(ruff_path),
                "--codeql",
                str(codeql_path),
                "--html",
                str(html_path),
                "--history",
                str(history_path),
                "--github-summary",
            ]
            os.environ["GITHUB_STEP_SUMMARY"] = str(summary_path)
            try:
                exit_code = generate_dashboard.main()
            finally:
                sys.argv = previous_argv
                if previous_summary is None:
                    os.environ.pop("GITHUB_STEP_SUMMARY", None)
                else:
                    os.environ["GITHUB_STEP_SUMMARY"] = previous_summary

            self.assertEqual(exit_code, 0)
            html = html_path.read_text(encoding="utf-8")
            summary = summary_path.read_text(encoding="utf-8")
            history = json.loads(history_path.read_text(encoding="utf-8"))

        self.assertIn("Clang-Tidy", html)
        self.assertIn("Clippy", html)
        self.assertIn("Ruff", html)
        self.assertIn("Total Findings", html)
        self.assertIn("### Clippy", summary)
        self.assertIn("**2**", summary)
        self.assertEqual(history[-1]["ct_errors"], 1)
        self.assertEqual(history[-1]["ct_warnings"], 1)
        self.assertEqual(history[-1]["clippy_errors"], 0)
        self.assertEqual(history[-1]["clippy_warnings"], 1)
        self.assertEqual(history[-1]["clippy_total"], 2)
        self.assertEqual(history[-1]["ruff_warnings"], 1)


if __name__ == "__main__":
    unittest.main()
