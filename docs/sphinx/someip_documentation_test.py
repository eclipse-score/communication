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
import posixpath
import sys
import unittest


class SomeipDocumentationTest(unittest.TestCase):
    def test_dependable_element_indexes_are_linked_at_canonical_paths(self):
        html_dir = pathlib.Path(sys.argv[1])
        links = [
            ("lola.html", "mw_com"),
            ("memory_shared.html", "dependable_element_memory_shared"),
            ("message_passing.html", "dependable_element_message_passing"),
        ]
        if sys.argv[2] == "enabled":
            links.append(("score/someip/doc/index.html", "someip"))
        for source, element in links:
            with self.subTest(element=element):
                canonical = f"docs/sphinx/{element}/index.html"
                self.assertTrue((html_dir / canonical).is_file())
                self.assertFalse((html_dir / f"docs/sphinx/{element}_index/index.html").exists())
                href = posixpath.relpath(canonical, posixpath.dirname(source) or ".")
                self.assertIn(f'href="{href}"', (html_dir / source).read_text())

    def test_pages_and_navigation_match_feature_flag(self):
        html_dir = pathlib.Path(sys.argv[1])
        enabled = sys.argv[2] == "enabled"
        someip_pages = [
            path for path in html_dir.rglob("*.html") if "someip" in path.relative_to(html_dir).as_posix().lower()
        ]
        self.assertEqual(bool(someip_pages), enabled)
        homepage = (html_dir / "index.html").read_text()
        self.assertEqual("score/someip/doc/index.html" in homepage, enabled)
        self.assertEqual("SOME/IP" in homepage, enabled)
        if not enabled:
            self.assertNotIn("score/someip/", (html_dir / "searchindex.js").read_text())


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
