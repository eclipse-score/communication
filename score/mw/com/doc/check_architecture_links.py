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

import pathlib
import re
import unittest
from urllib.parse import urlsplit


class ArchitectureLocalLinksTest(unittest.TestCase):
    def test_relative_links_exist(self) -> None:
        source = pathlib.Path(__file__).resolve().with_name("architecture_overview.md")
        markdown = re.sub(
            r"```.*?```",
            lambda match: "\n" * match.group(0).count("\n"),
            source.read_text(),
            flags=re.DOTALL,
        )
        missing = []

        for match in re.finditer(r"\[[^\]]*\]\(([^)]+)\)", markdown):
            target = match.group(1)
            parsed = urlsplit(target)
            if parsed.scheme or parsed.netloc or not parsed.path:
                continue
            if not (source.parent / parsed.path).resolve().exists():
                line = markdown.count("\n", 0, match.start()) + 1
                missing.append(f"line {line}: {target}")

        self.assertEqual(missing, [], "\n".join(missing))


if __name__ == "__main__":
    unittest.main()
