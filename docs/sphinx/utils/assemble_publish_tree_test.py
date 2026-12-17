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

import pathlib
import tempfile
import unittest

from docs.sphinx.utils.assemble_publish_tree import write_dependable_element_redirects


class DependableElementRedirectTest(unittest.TestCase):
    def test_redirects_keep_nested_paths_and_skip_missing_elements(self):
        with tempfile.TemporaryDirectory() as directory:
            site = pathlib.Path(directory)
            sphinx_dir = site / "docs" / "sphinx"
            current = sphinx_dir / "mw_com"
            (current / "reports").mkdir(parents=True)
            (current / "index.html").touch()
            (current / "reports" / "trace report.html").touch()

            write_dependable_element_redirects(site)

            legacy = sphinx_dir / "mw_com_index"
            self.assertIn('href="../mw_com/index.html"', (legacy / "index.html").read_text(encoding="utf-8"))
            self.assertIn(
                'href="../../mw_com/reports/trace%20report.html"',
                (legacy / "reports" / "trace report.html").read_text(encoding="utf-8"),
            )
            self.assertFalse((sphinx_dir / "someip_index").exists())

    def test_existing_legacy_page_is_preserved(self):
        with tempfile.TemporaryDirectory() as directory:
            site = pathlib.Path(directory)
            sphinx_dir = site / "docs" / "sphinx"
            current = sphinx_dir / "someip" / "index.html"
            current.parent.mkdir(parents=True)
            current.touch()
            legacy = sphinx_dir / "someip_index" / "index.html"
            legacy.parent.mkdir(parents=True)
            legacy.write_text("Original documentation", encoding="utf-8")

            write_dependable_element_redirects(site)

            self.assertEqual(legacy.read_text(encoding="utf-8"), "Original documentation")


if __name__ == "__main__":
    unittest.main()
