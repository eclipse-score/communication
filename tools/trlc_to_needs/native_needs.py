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

"""Map TRLC and test needs to metamodel-compatible native Sphinx IDs."""

import argparse
from copy import deepcopy
import hashlib
import json
from pathlib import Path
import re
import sys

NEED_REFERENCE = re.compile(r"(:need:`[^`<>]+ <)([^`<>]+)(>`)")
VERSIONED_REFERENCE = re.compile(r"^([^\[]+)(\[version==[0-9]+\])$")


def current_needs(document):
    return document["versions"][document["current_version"]]["needs"]


def native_id(old_id, need):
    name = need.get("trlc_id", need.get("title", old_id)).rsplit(".", 1)[-1]
    name = re.sub(r"[^a-z0-9]+", "_", name.lower()).strip("_") or "need"
    prefix = f'{need["type"]}__trace__'
    digest = hashlib.sha256(old_id.encode("utf-8")).hexdigest()[:12]
    available = 45 - len(prefix) - len(digest) - 1
    if available < 1:
        raise ValueError(f"Need type is too long for a native ID: {need['type']}")
    return f"{prefix}{name[:available].rstrip('_') or 'n'}_{digest}"


def map_documents(requirements, tests):
    documents = [deepcopy(requirements), deepcopy(tests)]
    source_needs = [current_needs(document) for document in documents]
    ids = {}
    reverse_ids = {}
    for entries in source_needs:
        for old_id, need in entries.items():
            if old_id in ids or need["id"] != old_id:
                raise ValueError(f"Duplicate or inconsistent source need ID: {old_id}")
            new_id = native_id(old_id, need)
            if new_id in reverse_ids:
                raise ValueError(f"Mapped need ID collision: {old_id} and {reverse_ids[new_id]}")
            ids[old_id] = new_id
            reverse_ids[new_id] = old_id

    def mapped_id(old_id):
        if old_id not in ids:
            raise ValueError(f"Need references an unexported ID: {old_id}")
        return ids[old_id]

    for document, entries in zip(documents, source_needs):
        mapped = {}
        for old_id, need in entries.items():
            need["id"] = ids[old_id]
            need["source_need_id"] = old_id
            for field in ("derived_from", "traces"):
                if field in need:
                    need[field] = [mapped_id(link) for link in need[field]]
            if "derived_from_versions" in need:
                versioned = []
                for value in need["derived_from_versions"]:
                    match = VERSIONED_REFERENCE.fullmatch(value)
                    if not match:
                        raise ValueError(f"Invalid versioned requirement reference: {value}")
                    versioned.append(mapped_id(match.group(1)) + match.group(2))
                need["derived_from_versions"] = versioned
            if "content" in need:
                need["content"] = NEED_REFERENCE.sub(
                    lambda match: match.group(1) + mapped_id(match.group(2)) + match.group(3),
                    need["content"],
                )
            mapped[need["id"]] = need
        document["versions"][document["current_version"]]["needs"] = mapped
    return documents


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--requirements", type=Path, required=True)
    parser.add_argument("--tests", type=Path, required=True)
    parser.add_argument("--requirements-output", type=Path, required=True)
    parser.add_argument("--tests-output", type=Path, required=True)
    args = parser.parse_args()
    try:
        requirements, tests = map_documents(
            json.loads(args.requirements.read_text(encoding="utf-8")),
            json.loads(args.tests.read_text(encoding="utf-8")),
        )
        for output, document in (
            (args.requirements_output, requirements),
            (args.tests_output, tests),
        ):
            output.write_text(json.dumps(document, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    except (OSError, ValueError, KeyError) as exc:
        print(f"Native needs mapping failed: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
