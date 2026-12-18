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

"""Render the requirement/test Sphinx-Needs smoke-test page."""

from __future__ import annotations

import argparse
from html.parser import HTMLParser
import json
import os
from pathlib import Path
import shutil
import tempfile

from sphinx.cmd.build import build_main


class LinkTableParser(HTMLParser):
    def __init__(self) -> None:
        super().__init__()
        self._row_cells: list[tuple[set[str], list[str]]] = []
        self._cell_classes: set[str] | None = None
        self._cell_text: list[str] = []
        self._cell_links: list[str] = []

    def handle_starttag(self, tag: str, attrs: list[tuple[str, str | None]]) -> None:
        attributes = dict(attrs)
        classes = set((attributes.get("class") or "").split())
        if tag == "td":
            self._cell_classes = classes
            self._cell_text = []
            self._cell_links = []
        elif tag == "a" and self._cell_classes is not None:
            self._cell_links.append(attributes.get("href") or "")

    def handle_data(self, data: str) -> None:
        if self._cell_classes is not None:
            self._cell_text.append(data)

    def handle_endtag(self, tag: str) -> None:
        if tag == "td" and self._cell_classes is not None:
            self._row_cells.append(
                (self._cell_classes, ["".join(self._cell_text), *self._cell_links])
            )
            self._cell_classes = None

    def has_backlink(self, requirement_id: str, testcase_id: str) -> bool:
        return self._has_linked_pair(requirement_id, testcase_id)

    def _has_linked_pair(self, requirement_id: str, testcase_id: str) -> bool:
        row_has_requirement = False
        row_has_testcase = False
        rows: list[list[tuple[set[str], list[str]]]] = []
        current: list[tuple[set[str], list[str]]] = []
        # Cells are emitted in document order; a new ID cell starts a table row
        # in the needtable markup.
        for cell in self._row_cells:
            if "needs_id" in cell[0] and current:
                rows.append(current)
                current = []
            current.append(cell)
        if current:
            rows.append(current)

        for row in rows:
            row_has_requirement = any(
                requirement_id in value
                for _, values in row
                for value in values
            )
            row_has_testcase = any(
                testcase_id in value
                for classes, values in row
                if "needs_fully_verifies_back" in classes
                   or "needs_fully_verified_by" in classes
                for value in values
            )
            if row_has_requirement and row_has_testcase:
                return True
        return False


def _source_file(name: str) -> Path:
    return Path(__file__).with_name(name)


def _find_template() -> Path:
    for parent in Path(__file__).resolve().parents:
        candidate = parent / "bazel/toolchains/sphinx/template/conf.template.py"
        if candidate.is_file():
            return candidate
    raise FileNotFoundError("Cannot find bazel Sphinx conf.template.py")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--requirements", required=True, type=Path)
    parser.add_argument("--tests", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--allow-no-linked-tests", action="store_true")
    args = parser.parse_args()

    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        source = root / "source"
        source.mkdir()
        shutil.copy2(args.requirements, source / "needs.json")
        shutil.copy2(args.tests, source / "test_needs.json")
        shutil.copy2(_source_file("index.rst"), source / "index.rst")
        (source / "conf.py").write_text(
            _find_template()
            .read_text(encoding="utf-8")
            .replace("{PROJECT_NAME}", "Communication traceability"),
            encoding="utf-8",
        )

        fontconfig = root / "fontconfig"
        fontconfig.mkdir()
        (fontconfig / "fontconfig.properties.tpl").write_text("{font_path}\n")
        (fontconfig / "LiberationSans-Regular.ttf").touch()
        os.environ["PLANTUML_BIN"] = "/bin/true"
        os.environ["GRAPHVIZ_DOT"] = "/bin/true"
        os.environ["FTA_METAMODEL_DIR"] = str(fontconfig)
        os.environ["PLANTUML_FONTCONFIG_DIR"] = str(fontconfig)

        args.output.parent.mkdir(parents=True, exist_ok=True)
        result = build_main(["-b", "html", "-W", str(source), str(args.output)])
        if result:
            return result

        tests = json.loads(args.tests.read_text(encoding="utf-8"))
        linked_tests = [
            need
            for version in tests["versions"].values()
            for need in version.get("needs", {}).values()
            if need.get("fully_verifies")
        ]
        if not linked_tests:
            if args.allow_no_linked_tests:
                return 0
            print("Traceability smoke test failed: no linked test needs found")
            return 1

        html = (args.output / "index.html").read_text(encoding="utf-8")
        linked_test = linked_tests[0]
        parser = LinkTableParser()
        parser.feed(html)
        if not parser.has_backlink(
            linked_test["fully_verifies"][0], linked_test["id"]
        ):
            print(
                "Traceability smoke test failed: the component requirement row "
                "does not link back to its testcase need"
            )
            return 1
        return 0


if __name__ == "__main__":
    raise SystemExit(main())
