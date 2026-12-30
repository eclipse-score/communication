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

"""Check the main Sphinx inventory and HTML against the supplied inputs."""

import argparse
from html.parser import HTMLParser
import json
from pathlib import Path
import sys
from urllib.parse import urlparse


class HTMLReferences(HTMLParser):
    def __init__(self):
        super().__init__()
        self.ids = set()
        self.fragments = set()

    def handle_starttag(self, tag, attrs):
        attributes = dict(attrs)
        if attributes.get("id"):
            self.ids.add(attributes["id"])
        if tag == "a" and attributes.get("href"):
            self.fragments.add(urlparse(attributes["href"]).fragment)


def needs(document):
    return document["versions"][document["current_version"]]["needs"]


def verify(requirements, tests, integrated, metrics, html, allow_no_linked_tests=False):
    source_requirements = needs(requirements)
    source_tests = needs(tests)
    actual = needs(integrated)
    duplicates = source_requirements.keys() & source_tests.keys()
    if duplicates:
        raise ValueError(f"Requirement and test IDs overlap: {', '.join(sorted(duplicates))}")
    by_source = {}
    for need in actual.values():
        source_id = need.get("source_need_id")
        if source_id:
            if source_id in by_source:
                raise ValueError(f"Duplicate integrated source need ID: {source_id}")
            by_source[source_id] = need
    references = HTMLReferences()
    references.feed(html)

    for need_id, source in {**source_requirements, **source_tests}.items():
        if need_id not in by_source:
            raise ValueError(f"Integrated inventory is missing {need_id}")
        need = by_source[need_id]
        if need.get("is_external") is not False or need.get("type") != source["type"]:
            raise ValueError(f"{need_id} is not a native {source['type']} need")
        if need["id"] not in references.ids:
            raise ValueError(f"HTML anchor missing for {need_id}")

    linked_tests = 0
    for test_id, test in source_tests.items():
        actual_test = by_source[test_id]
        if actual_test.get("test_result") != test.get("test_result"):
            raise ValueError(f"Test result changed for {test_id}")
        for requirement_id in test.get("traces", []):
            linked_tests += 1
            if requirement_id not in source_requirements:
                raise ValueError(f"{test_id} references unknown requirement {requirement_id}")
            actual_requirement = by_source[requirement_id]
            if actual_requirement["id"] not in actual_test.get("traces", []):
                raise ValueError(f"Integrated trace missing: {test_id} -> {requirement_id}")
            if actual_test["id"] not in actual_requirement.get("traces_back", []):
                raise ValueError(f"Integrated backlink missing: {requirement_id} -> {test_id}")
            if (actual_test["id"] not in references.fragments or
                    actual_requirement["id"] not in references.fragments):
                raise ValueError(f"HTML trace links missing for {test_id} and {requirement_id}")
    if not linked_tests and not allow_no_linked_tests:
        raise ValueError("No linked test results were supplied")
    if metrics["overall_metrics"]["total"] != len(source_requirements):
        raise ValueError("Metrics requirement count does not match the TRLC export")
    if metrics["tests"]["total"] != len(source_tests):
        raise ValueError("Metrics testcase count does not match the supplied test needs")
    return len(source_requirements), len(source_tests), linked_tests


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--requirements", type=Path, required=True)
    parser.add_argument("--tests", type=Path, required=True)
    parser.add_argument("--integrated", type=Path, required=True)
    parser.add_argument("--metrics", type=Path, required=True)
    parser.add_argument("--html", type=Path, required=True)
    parser.add_argument("--allow-no-linked-tests", action="store_true")
    args = parser.parse_args()
    try:
        counts = verify(
            json.loads(args.requirements.read_text(encoding="utf-8")),
            json.loads(args.tests.read_text(encoding="utf-8")),
            json.loads(args.integrated.read_text(encoding="utf-8")),
            json.loads(args.metrics.read_text(encoding="utf-8")),
            args.html.read_text(encoding="utf-8"),
            args.allow_no_linked_tests,
        )
    except (OSError, ValueError, KeyError) as exc:
        print(f"Integrated traceability check failed: {exc}", file=sys.stderr)
        return 1
    print(f"Verified {counts[0]} requirements, {counts[1]} test needs and {counts[2]} traces")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
