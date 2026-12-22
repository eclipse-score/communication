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

"""Render checkout-relative architecture links as links to the source repository."""

import argparse
from pathlib import Path
import posixpath
import re
from urllib.parse import urlsplit, urlunsplit


def render(markdown: str, source_root: str) -> str:
    if "/blob/" not in source_root or not source_root.startswith("https://"):
        raise ValueError("Source root must be an HTTPS GitHub blob URL")
    source_root = source_root.rstrip("/") + "/"
    tree_root = source_root.replace("/blob/", "/tree/", 1)

    def replace(match: re.Match[str]) -> str:
        target = urlsplit(match.group(2))
        if target.scheme or target.netloc or not target.path:
            return match.group(0)
        path = posixpath.normpath(posixpath.join("score/mw/com/doc", target.path))
        if path == ".." or path.startswith("../") or path.startswith("/"):
            raise ValueError(f"Architecture link escapes the repository: {target.path}")
        root = tree_root if target.path.endswith("/") else source_root
        url = urlsplit(root + path)
        return match.group(1) + urlunsplit(
            (url.scheme, url.netloc, url.path, target.query, target.fragment)
        ) + ")"

    sections = re.split(r"(```.*?```)", markdown, flags=re.DOTALL)
    for index in range(0, len(sections), 2):
        sections[index] = re.sub(r"(\[[^\]]*\]\()([^)]+)\)", replace, sections[index])
    return "".join(sections)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--source-root", required=True)
    args = parser.parse_args()
    args.output.write_text(
        render(args.input.read_text(encoding="utf-8"), args.source_root),
        encoding="utf-8",
    )


if __name__ == "__main__":
    main()
