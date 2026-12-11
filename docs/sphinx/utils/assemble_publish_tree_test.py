#!/usr/bin/env python3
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
import pathlib
import subprocess
import sys
import tempfile
import unittest


class AssemblePublishTreeTest(unittest.TestCase):
    def test_includes_experimental_when_built_and_preserves_release(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            publish = root / "publish"
            for name in ("experimental", "v1.0.0"):
                version = publish / name
                version.mkdir(parents=True)
                (version / "index.html").write_text(name, encoding="utf-8")
            output = root / "docs"
            output.mkdir()
            (output / "index.html").write_text("latest", encoding="utf-8")
            root_index = root / "index.html"
            root_index.write_text("redirect", encoding="utf-8")

            subprocess.run(
                [
                    sys.executable,
                    str(pathlib.Path(__file__).with_name("assemble_publish_tree.py")),
                    "--version",
                    "latest",
                    "--is-tag",
                    "false",
                    "--docs-output",
                    str(output),
                    "--publish-dir",
                    str(publish),
                    "--repo-url",
                    "https://example.test/communication",
                    "--root-index",
                    str(root_index),
                ],
                check=True,
                capture_output=True,
                text=True,
            )

            versions = json.loads((publish / "switcher.json").read_text(encoding="utf-8"))
            self.assertIn(
                {
                    "name": "experimental",
                    "version": "experimental",
                    "url": "https://example.test/communication/experimental/",
                },
                versions,
            )
            self.assertEqual((publish / "latest/index.html").read_text(encoding="utf-8"), "latest")
            self.assertEqual((publish / "stable/index.html").read_text(encoding="utf-8"), "v1.0.0")
            self.assertEqual((publish / "experimental/index.html").read_text(encoding="utf-8"), "experimental")

    def test_does_not_link_missing_experimental_docs(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            output = root / "docs"
            output.mkdir()
            (output / "index.html").write_text("release", encoding="utf-8")
            root_index = root / "index.html"
            root_index.write_text("redirect", encoding="utf-8")
            publish = root / "publish"

            subprocess.run(
                [
                    sys.executable,
                    str(pathlib.Path(__file__).with_name("assemble_publish_tree.py")),
                    "--version",
                    "v1.0.0",
                    "--is-tag",
                    "true",
                    "--docs-output",
                    str(output),
                    "--publish-dir",
                    str(publish),
                    "--repo-url",
                    "https://example.test/communication",
                    "--root-index",
                    str(root_index),
                ],
                check=True,
                capture_output=True,
                text=True,
            )

            versions = json.loads((publish / "switcher.json").read_text(encoding="utf-8"))
            self.assertNotIn("experimental", [version["version"] for version in versions])
            self.assertEqual((publish / "stable/index.html").read_text(encoding="utf-8"), "release")


if __name__ == "__main__":
    unittest.main()
