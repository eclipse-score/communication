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

"""Build Sphinx-Needs testcase records from Bazel JUnit XML."""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import re
import sys
from typing import Any
from urllib.parse import unquote, urlparse
import xml.etree.ElementTree as ET

SUPPORTED_REQUIREMENT_TYPES = {"stkh_req", "feat_req", "comp_req", "aou_req"}


def _all_needs(document: dict[str, Any]) -> dict[str, dict[str, Any]]:
    needs = {}
    for version in document.get("versions", {}).values():
        for need_id, need in version.get("needs", {}).items():
            if need_id in needs:
                raise ValueError(f"Duplicate requirement ID in needs JSON: {need_id}")
            needs[need_id] = need
    return needs


def _requirement_ids(value: str) -> list[str]:
    return sorted(set(filter(None, re.split(r"[\s,]+", value.strip()))))


def _result(testcase: ET.Element) -> tuple[str, str]:
    if testcase.find("failure") is not None:
        failure = testcase.find("failure")
        return "failed", failure.get("message", failure.text or "")
    if testcase.find("error") is not None:
        return "errored", testcase.findtext("error", default="")
    skipped = testcase.find("skipped")
    if skipped is not None:
        return "skipped", skipped.get("message", "")
    if testcase.get("status") == "notrun":
        return "skipped", ""
    return "passed", ""


def _properties(testcase: ET.Element) -> dict[str, str]:
    return {
        prop.get("name", ""): prop.get("value", "")
        for prop in testcase.findall("./properties/property")
        if prop.get("name")
    }


def _need_id(prefix: str, value: str) -> str:
    digest = hashlib.sha256(value.encode("utf-8")).hexdigest()[:12]
    return f"{prefix}__{digest}"


def parse_testcase(
    testcase: ET.Element,
    xml_path: Path,
    requirements: dict[str, dict[str, Any]],
) -> tuple[dict[str, Any] | None, list[str]]:
    properties = _properties(testcase)
    trace_value = properties.get("lobster-tracing", "")
    trace_ids = _requirement_ids(trace_value)
    if not trace_ids:
        return None, []

    aliases = {
        need.get("trlc_id", need_id): need_id for need_id, need in requirements.items()
    }
    resolved = set()
    unknown = []
    for trace_id in trace_ids:
        if trace_id in aliases:
            resolved.add(aliases[trace_id])
            continue
        matches = (
            [alias for alias in aliases if alias.rsplit(".", 1)[-1] == trace_id]
            if "." not in trace_id
            else []
        )
        if len(matches) > 1:
            raise ValueError(
                f"{xml_path}: testcase {testcase.get('name', '')} references ambiguous "
                f"requirement ID {trace_id}: {', '.join(sorted(matches))}"
            )
        if matches:
            resolved.add(aliases[matches[0]])
        else:
            unknown.append(trace_id)
    if unknown:
        raise ValueError(
            f"{xml_path}: testcase {testcase.get('name', '')} references unknown "
            f"requirement IDs: {', '.join(unknown)}"
        )
    sphinx_trace_ids = sorted(resolved)

    classname = testcase.get("classname", "")
    case_name = testcase.get("name", "")
    name = f"{classname.split('.')[-1]}__{case_name}" if classname else case_name
    source_file = testcase.get("file", "")
    line = testcase.get("line", "1")
    result, result_text = _result(testcase)
    unique_name = "|".join(
        [xml_path.as_posix(), classname, case_name, ",".join(sphinx_trace_ids)]
    )
    need_id = _need_id("testcase", unique_name)
    return (
        {
            "id": need_id,
            "type": "testcase",
            "title": name,
            "name": name,
            "file": source_file,
            "line": line,
            "test_type": properties.get("TestType", properties.get("TestingTechnique", "")),
            "derivation_technique": properties.get("DerivationTechnique", ""),
            "result": result,
            "result_text": result_text,
            "test_result": result,
            "requirement_coverage": "covered",
            "traces": sphinx_trace_ids,
            "docname": "quality/test_traceability",
            "lineno": 1,
        },
        sphinx_trace_ids,
    )


def missing_needs(
    requirements: dict[str, dict[str, Any]],
    covered: set[str],
    incomplete_results: bool = False,
) -> list[dict[str, Any]]:
    missing = []
    for need_id, requirement in sorted(requirements.items()):
        if requirement.get("type") != "comp_req" or need_id in covered:
            continue
        missing.append(
            {
                "id": _need_id("testcase_missing", need_id),
                "type": "testcase",
                "title": f"Missing test: {need_id}",
                "name": need_id,
                "result": "not_applicable",
                "test_result": "not_applicable",
                "result_text": (
                    "Test results are incomplete; traceability cannot be determined."
                    if incomplete_results
                    else "No testcase with lobster-tracing references this requirement."
                ),
                "requirement_coverage": "unknown" if incomplete_results else "uncovered",
                "docname": "quality/test_traceability",
                "lineno": 1,
            }
        )
    return missing


def read_bep_manifest(path: Path) -> tuple[list[tuple[str, Path]], set[str]]:
    attempts: dict[tuple[str, str, int, int], tuple[int, Path | None]] = {}
    with path.open(encoding="utf-8") as stream:
        for line in stream:
            if not line.strip():
                continue
            event = json.loads(line)
            result_id = event.get("id", {}).get("testResult")
            test_result = event.get("testResult")
            if not result_id or not test_result:
                continue
            target = result_id.get("label")
            if not target:
                continue
            key = (
                target,
                result_id.get("configuration", {}).get("id", ""),
                result_id.get("run", 0),
                result_id.get("shard", 0),
            )
            attempt = result_id.get("attempt", 0)
            xml_outputs = [
                output
                for output in test_result.get("testActionOutput", [])
                if output.get("name") == "test.xml"
            ]
            xml_path = None
            for output in xml_outputs:
                parsed = urlparse(output.get("uri", ""))
                if parsed.scheme != "file":
                    raise ValueError(
                        f"BEP test.xml output for {target} is not a local file URI: "
                        f"{output.get('uri', '')}"
                    )
                candidate = Path(unquote(parsed.path))
                if candidate.is_file():
                    xml_path = candidate
                    break
            if key not in attempts or attempt > attempts[key][0]:
                attempts[key] = (attempt, xml_path)
    xml_results = [
        (key[0], xml_path)
        for key, (_, xml_path) in attempts.items()
        if xml_path is not None
    ]
    missing_targets = {
        key[0] for key, (_, xml_path) in attempts.items() if xml_path is None
    }
    return sorted(xml_results), missing_targets


def read_expected_targets(path: Path) -> list[str]:
    return sorted(
        {
            line.strip()
            for line in path.read_text(encoding="utf-8").splitlines()
            if line.strip().startswith("//")
        }
    )


def missing_xml_needs(
    expected_targets: set[str],
    xml_targets: set[str],
    bep_targets_without_xml: set[str],
) -> list[dict[str, Any]]:
    targets = expected_targets - xml_targets
    targets.update(bep_targets_without_xml & expected_targets)
    needs = []
    for target in sorted(targets):
        needs.append(
            {
                "id": _need_id("testcase_missing_xml", target),
                "type": "testcase",
                "title": target,
                "name": target,
                "result": "missing_xml",
                "test_result": "missing_xml",
                "result_text": "The test target produced no test.xml in this Bazel run.",
                "requirement_coverage": "unknown",
                "docname": "quality/test_traceability",
                "lineno": 1,
            }
        )
    return needs


def build_document(
    requirements_document: dict[str, Any],
    xml_results: list[tuple[str, Path]],
    expected_targets: list[str],
    bep_targets_without_xml: set[str],
) -> dict[str, Any]:
    requirements = _all_needs(requirements_document)
    requirement_ids = {
        need_id: need
        for need_id, need in requirements.items()
        if need.get("type") in SUPPORTED_REQUIREMENT_TYPES
    }
    testcase_needs = []
    covered: set[str] = set()
    xml_targets = set()
    for target, xml_path in sorted(xml_results):
        xml_targets.add(target)
        root = ET.parse(xml_path).getroot()
        cases = root.findall(".//testcase")
        for testcase in cases:
            need, trace_ids = parse_testcase(testcase, xml_path, requirement_ids)
            if need is not None:
                testcase_needs.append(need)
                covered.update(trace_ids)

    incomplete_results = bool(
        not xml_results or set(expected_targets) - xml_targets or bep_targets_without_xml
    )
    testcase_needs.extend(missing_needs(requirement_ids, covered, incomplete_results))
    testcase_needs.extend(
        missing_xml_needs(
            set(expected_targets), xml_targets, bep_targets_without_xml
        )
    )
    return {
        "current_version": "0.0.0",
        "project": requirements_document.get("project", "score_communication"),
        "versions": {
            "0.0.0": {
                "needs": {need["id"]: need for need in testcase_needs},
            }
        },
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--requirements", required=True, type=Path)
    parser.add_argument("--bep", required=True, type=Path)
    parser.add_argument("--expected-targets", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--allow-no-test-results", action="store_true")
    args = parser.parse_args()

    try:
        requirements = json.loads(args.requirements.read_text(encoding="utf-8"))
        xml_results, targets_without_xml = (
            read_bep_manifest(args.bep)
            if args.bep.is_file()
            else ([], set())
        )
        if (
            not xml_results
            and not targets_without_xml
            and not args.allow_no_test_results
        ):
            raise ValueError(f"No testResult events found in {args.bep}")
        expected_targets = read_expected_targets(args.expected_targets)
        document = build_document(
            requirements,
            xml_results,
            expected_targets,
            targets_without_xml,
        )
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(
            json.dumps(document, indent=2, sort_keys=True) + "\n",
            encoding="utf-8",
        )
    except (OSError, ValueError, ET.ParseError) as exc:
        print(f"Test needs harvest failed: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
