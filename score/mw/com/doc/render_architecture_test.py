# Copyright (c) 2026 Contributors to the Eclipse Foundation
# SPDX-License-Identifier: Apache-2.0

import unittest

from render_architecture import render


class RenderArchitectureTest(unittest.TestCase):
    def test_local_links_use_source_revision_without_rewriting_code(self):
        source = (
            "[header](../types.h#L12) [directory](../impl/) "
            "[external](https://example.com/) [anchor](#local)\n"
            "```\n[example](../types.h)\n```\n"
        )
        self.assertEqual(
            render(source, "https://github.com/owner/repo/blob/abc123/"),
            "[header](https://github.com/owner/repo/blob/abc123/score/mw/com/types.h#L12) "
            "[directory](https://github.com/owner/repo/tree/abc123/score/mw/com/impl) "
            "[external](https://example.com/) [anchor](#local)\n"
            "```\n[example](../types.h)\n```\n",
        )

    def test_link_cannot_escape_repository(self):
        with self.assertRaisesRegex(ValueError, "escapes"):
            render("[bad](../../../../../outside)", "https://github.com/o/r/blob/main/")


if __name__ == "__main__":
    unittest.main()
