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
from pathlib import Path
import tempfile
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
        self.assertEqual(need["traces"], ["Communication__ReqCovered"])
        self.assertNotIn("fully_verifies", need)
        self.assertEqual(traced, ["Communication__ReqCovered"])

    def test_failure_error_and_skip_results_are_distinct(self) -> None:
        failure = ET.fromstring('<testcase name="failure"><failure>bad</failure></testcase>')
        error = ET.fromstring('<testcase name="error"><error>crash</error></testcase>')
        skipped = ET.fromstring('<testcase name="skipped"><skipped message="reason"/></testcase>')
        self.assertEqual(test_needs._result(failure), ("failed", "bad"))
        self.assertEqual(test_needs._result(error), ("errored", "crash"))
        self.assertEqual(test_needs._result(skipped), ("skipped", "reason"))

    def test_short_requirement_id_resolves_to_qualified_id(self) -> None:
        testcase = ET.fromstring(
            """
            <testcase name="case"><properties>
              <property name="lobster-tracing"
                        value="ReqCovered Communication.ReqCovered"/>
            </properties></testcase>
            """
        )
        need, traced = test_needs.parse_testcase(testcase, Path("test.xml"), self.requirements)
        self.assertEqual(traced, ["Communication__ReqCovered"])
        self.assertEqual(need["traces"], traced)

    def test_ambiguous_short_requirement_id_fails_but_qualified_id_resolves(self) -> None:
        self.requirements["Other__ReqCovered"] = {
            "trlc_id": "Other.ReqCovered",
            "type": "comp_req",
        }
        testcase = ET.fromstring(
            """
            <testcase name="case"><properties>
              <property name="lobster-tracing" value="ReqCovered"/>
            </properties></testcase>
            """
        )
        with self.assertRaisesRegex(
            ValueError, r"ambiguous requirement ID ReqCovered: Communication\.ReqCovered, Other\.ReqCovered"
        ):
            test_needs.parse_testcase(testcase, Path("test.xml"), self.requirements)
        testcase.find("./properties/property").set("value", "Communication.ReqCovered")
        _, traced = test_needs.parse_testcase(testcase, Path("test.xml"), self.requirements)
        self.assertEqual(traced, ["Communication__ReqCovered"])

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
        testcase.find("./properties/property").set("value", "Other.ReqCovered")
        with self.assertRaisesRegex(ValueError, "unknown requirement IDs"):
            test_needs.parse_testcase(testcase, Path("test.xml"), self.requirements)
        testcase.find("./properties/property").set("value", "Unknown")
        with self.assertRaisesRegex(ValueError, "unknown requirement IDs"):
            test_needs.parse_testcase(testcase, Path("test.xml"), self.requirements)

    def test_missing_component_requirements_are_reported(self) -> None:
        missing = test_needs.missing_needs(
            self.requirements, {"Communication__ReqCovered"}
        )
        self.assertEqual(len(missing), 1)
        self.assertEqual(missing[0]["requirement_coverage"], "uncovered")
        self.assertEqual(missing[0]["test_result"], "not_applicable")
        self.assertNotIn("traces", missing[0])
        self.assertNotIn("fully_verifies", missing[0])

    def test_missing_xml_needs_are_reported(self) -> None:
        missing = test_needs.missing_xml_needs(
            {"//score/mw/com:a", "//score/mw/com:b"},
            {"//score/mw/com:a"},
            {"//score/mw/com:b"},
        )
        self.assertEqual(len(missing), 1)
        self.assertEqual(missing[0]["test_result"], "missing_xml")
        self.assertEqual(missing[0]["requirement_coverage"], "unknown")

    def test_no_test_results_cannot_establish_missing_coverage(self) -> None:
        document = test_needs.build_document(
            {"versions": {"0": {"needs": self.requirements}}}, [], [], set()
        )
        needs = document["versions"]["0.0.0"]["needs"].values()
        self.assertTrue(all(need["requirement_coverage"] == "unknown" for need in needs))

    def test_bep_selects_only_manifest_xml_outputs(self) -> None:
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

    def test_partial_bep_reports_missing_expected_results(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp)
            test_xml = directory / "current.xml"
            test_xml.write_text(
                '<testsuite><testcase name="case"><properties>'
                '<property name="lobster-tracing" value="ReqCovered"/>'
                '</properties></testcase></testsuite>',
                encoding="utf-8",
            )
            events = [
                {
                    "id": {"testResult": {"label": "//score/mw/com:a"}},
                    "testResult": {"testActionOutput": [
                        {"name": "test.xml", "uri": test_xml.as_uri()}
                    ]},
                },
                {
                    "id": {"testResult": {"label": "//score/mw/com:b"}},
                    "testResult": {"status": "FAILED"},
                },
                {
                    "id": {"testResult": {"label": "//score/mw/com:c"}},
                    "testResult": {"testActionOutput": [
                        {"name": "test.xml", "uri": (directory / "absent.xml").as_uri()}
                    ]},
                },
            ]
            bep = directory / "bep.json"
            bep.write_text("".join(json.dumps(event) + "\n" for event in events), encoding="utf-8")
            xml_results, missing = test_needs.read_bep_manifest(bep)
            self.assertEqual(missing, {"//score/mw/com:b", "//score/mw/com:c"})
            document = test_needs.build_document(
                {"versions": {"0": {"needs": self.requirements}}},
                xml_results,
                ["//score/mw/com:a", "//score/mw/com:b", "//score/mw/com:c", "//score/mw/com:d"],
                missing,
            )
            needs = list(document["versions"]["0.0.0"]["needs"].values())
            missing_targets = {
                need["name"] for need in needs if need["test_result"] == "missing_xml"
            }
            self.assertEqual(
                missing_targets, {"//score/mw/com:b", "//score/mw/com:c", "//score/mw/com:d"}
            )
            covered = [need for need in needs if need["test_result"] == "passed"]
            self.assertEqual(covered[0]["traces"], ["Communication__ReqCovered"])
            untraced = [need for need in needs if need["name"] == "Communication__ReqMissing"]
            self.assertEqual(untraced[0]["requirement_coverage"], "unknown")

    def test_bep_includes_all_shards_and_uses_latest_attempt(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp)
            shard_one = directory / "shard_one.xml"
            shard_two = directory / "shard_two.xml"
            old_attempt = directory / "old_attempt.xml"
            for path in (shard_one, shard_two, old_attempt):
                path.write_text("<testsuite/>", encoding="utf-8")

            def event(shard, attempt, xml_path):
                return {
                    "id": {"testResult": {
                        "label": "//score/mw/com:a",
                        "run": 1,
                        "shard": shard,
                        "attempt": attempt,
                    }},
                    "testResult": {"testActionOutput": [
                        {"name": "test.xml", "uri": xml_path.as_uri()}
                    ]},
                }

            bep = directory / "bep.json"
            bep.write_text(
                "".join(json.dumps(item) + "\n" for item in [
                    event(1, 2, shard_one),
                    event(2, 1, shard_two),
                    event(1, 1, old_attempt),
                    event(3, 1, directory / "missing.xml"),
                ]),
                encoding="utf-8",
            )
            results, missing = test_needs.read_bep_manifest(bep)
            self.assertEqual(results, [
                ("//score/mw/com:a", shard_one),
                ("//score/mw/com:a", shard_two),
            ])
            self.assertEqual(missing, {"//score/mw/com:a"})
            missing_needs = test_needs.missing_xml_needs(
                {"//score/mw/com:a"}, {"//score/mw/com:a"}, missing
            )
            self.assertEqual(missing_needs[0]["test_result"], "missing_xml")


if __name__ == "__main__":
    unittest.main()
