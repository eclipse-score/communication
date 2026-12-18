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

from pathlib import Path
import unittest
import xml.etree.ElementTree as ET

import test_needs


class TestNeedsTest(unittest.TestCase):
    def setUp(self) -> None:
        self.requirements = {
            "Communication__ReqCovered": {
                "id": "Communication__ReqCovered",
                "trlc_id": "Communication.ReqCovered",
                "type": "comp_req",
            },
            "Communication__ReqMissing": {
                "id": "Communication__ReqMissing",
                "trlc_id": "Communication.ReqMissing",
                "type": "comp_req",
            },
        }

    def test_passed_case_links_and_splits_requirements(self) -> None:
        testcase = ET.fromstring(
            """
            <testcase classname="Suite" name="Case" file="foo_test.cpp" line="12">
              <properties>
                <property name="lobster-tracing"
                          value="Communication.ReqCovered, Communication.ReqCovered"/>
              </properties>
            </testcase>
            """
        )
        need, traced = test_needs.parse_testcase(
            testcase, Path("bazel-testlogs/pkg/test.xml"), self.requirements
        )
        self.assertIsNotNone(need)
        self.assertEqual(need["test_result"], "passed")
        self.assertEqual(need["requirement_coverage"], "covered")
        self.assertEqual(need["fully_verifies"], ["Communication__ReqCovered"])
        self.assertEqual(traced, ["Communication__ReqCovered"])

    def test_failure_error_and_skip_results_are_distinct(self) -> None:
        failure = ET.fromstring('<testcase name="failure"><failure>bad</failure></testcase>')
        error = ET.fromstring('<testcase name="error"><error>crash</error></testcase>')
        skipped = ET.fromstring('<testcase name="skipped"><skipped message="reason"/></testcase>')
        self.assertEqual(test_needs._result(failure), ("failed", "bad"))
        self.assertEqual(test_needs._result(error), ("errored", "crash"))
        self.assertEqual(test_needs._result(skipped), ("skipped", "reason"))

    def test_unknown_requirement_fails(self) -> None:
        testcase = ET.fromstring(
            """
            <testcase name="case"><properties>
              <property name="lobster-tracing" value="Communication.Unknown"/>
            </properties></testcase>
            """
        )
        with self.assertRaisesRegex(ValueError, "unknown requirement IDs"):
            test_needs.parse_testcase(
                testcase, Path("bazel-testlogs/pkg/test.xml"), self.requirements
            )

    def test_missing_component_requirements_are_reported(self) -> None:
        missing = test_needs.missing_needs(
            self.requirements, {"Communication__ReqCovered"}
        )
        self.assertEqual(len(missing), 1)
        self.assertEqual(missing[0]["requirement_coverage"], "uncovered")
        self.assertEqual(missing[0]["test_result"], "not_applicable")
        self.assertEqual(
            missing[0]["fully_verifies"], ["Communication__ReqMissing"]
        )

    def test_missing_xml_needs_are_reported(self) -> None:
        missing = test_needs.missing_xml_needs(
            {"//score/mw/com:a", "//score/mw/com:b"},
            {"//score/mw/com:a"},
            {"//score/mw/com:b"},
        )
        self.assertEqual(len(missing), 1)
        self.assertEqual(missing[0]["test_result"], "missing_xml")
        self.assertEqual(missing[0]["requirement_coverage"], "unknown")

    def test_bep_selects_only_manifest_xml_outputs(self) -> None:
        import json
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            bep = Path(tmp) / "bep.json"
            test_xml = Path(tmp) / "current.xml"
            test_xml.write_text("<testsuite/>")
            bep.write_text(
                json.dumps(
                    {
                        "id": {
                            "testResult": {
                                "label": "//score/mw/com:a",
                            }
                        },
                        "testResult": {
                            "testActionOutput": [
                                {
                                    "name": "test.xml",
                                    "uri": test_xml.as_uri(),
                                },
                                {
                                    "name": "test.log",
                                    "uri": "file:///tmp/stale/test.log",
                                },
                            ]
                        },
                    }
                )
                + "\n"
            )
            xml_results, missing = test_needs.read_bep_manifest(bep)
        self.assertEqual(xml_results, [("//score/mw/com:a", test_xml)])
        self.assertEqual(missing, set())


if __name__ == "__main__":
    unittest.main()
