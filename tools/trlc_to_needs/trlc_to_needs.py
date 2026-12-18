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

"""Convert TRLC requirement records to a Sphinx-Needs JSON document."""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import sys
from typing import Any

from trlc.errors import Message_Handler
from trlc.trlc import Source_Manager

TYPE_MAP = {
    "AssumedSystemReq": "stkh_req",
    "FeatReq": "feat_req",
    "CompReq": "comp_req",
    "AoU": "aou_req",
}


def _parse_inputs(paths: list[str]):
    message_handler = Message_Handler()
    source_manager = Source_Manager(
        mh=message_handler,
        lint_mode=False,
        parse_trlc=True,
        verify_mode=False,
        error_recovery=False,
    )
    registered: set[str] = set()
    for raw_path in paths:
        path = str(Path(raw_path))
        if path not in registered:
            if not source_manager.register_file(path):
                raise ValueError(f"TRLC could not register input: {path}")
            registered.add(path)
    symbols = source_manager.process()
    if symbols is None:
        raise ValueError("TRLC parsing failed")
    return symbols


def _safety(value: str | None) -> str | None:
    if value == "B":
        return "ASIL_B"
    if value == "D":
        return "ASIL_D"
    return value


def sphinx_id(value: str) -> str:
    return value.replace(".", "__")


def _links(values: Any) -> list[str]:
    links = []
    for value in values or []:
        item = sphinx_id(value["item"])
        version = value["version"]
        links.append(f"{item}[version=={version}]")
    return links


def _link_ids(values: Any) -> list[str]:
    return sorted({sphinx_id(value["item"]) for value in values or []})


def _docname(file_name: str) -> str:
    path = Path(file_name)
    if path.suffix == ".trlc":
        path = path.with_suffix("")
    return path.as_posix()


def records_to_needs(symbols) -> dict[str, dict[str, Any]]:
    needs = {}
    for record in symbols.iter_record_objects():
        need_type = TYPE_MAP.get(record.n_typ.name)
        if need_type is None:
            continue
        values = record.to_python_dict()
        trlc_id = record.fully_qualified_name()
        record_id = sphinx_id(trlc_id)
        if record_id in needs:
            raise ValueError(f"Duplicate TRLC record ID: {trlc_id}")

        need = {
            "id": record_id,
            "trlc_id": trlc_id,
            "type": need_type,
            "title": record.name,
            "content": values["description"],
            "version": values["version"],
            "status": values["status"],
            "safety": _safety(values.get("safety")),
            "docname": _docname(record.location.file_name),
            "lineno": record.location.line_no or 1,
        }
        if values.get("rationale"):
            need["rationale"] = values["rationale"]
        if values.get("note"):
            need["note"] = values["note"]
        derived_from = _links(values.get("derived_from"))
        if derived_from:
            need["derived_from"] = _link_ids(values["derived_from"])
            need["derived_from_versions"] = derived_from
        needs[record_id] = need
    return needs


def export_needs(project: str, input_paths: list[str]) -> dict[str, Any]:
    return {
        "current_version": "0.0.0",
        "project": project,
        "versions": {
            "0.0.0": {
                "needs": records_to_needs(_parse_inputs(input_paths)),
            }
        },
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True)
    parser.add_argument("--project", required=True)
    parser.add_argument("--input", action="append", required=True, dest="inputs")
    args = parser.parse_args()

    try:
        document = export_needs(args.project, args.inputs)
        output = Path(args.output)
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text(
            json.dumps(document, indent=2, sort_keys=True) + "\n",
            encoding="utf-8",
        )
    except ValueError as exc:
        print(f"TRLC needs export failed: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
