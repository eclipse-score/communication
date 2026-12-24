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

import unittest
from types import SimpleNamespace

import trlc_to_needs


class Record:
    def __init__(self, values):
        self.name = "REQ_TEST"
        self.n_typ = SimpleNamespace(name="FeatReq")
        self.location = SimpleNamespace(
            file_name="score/mw/com/dependability/requirements/example.trlc",
            line_no=17,
        )
        self._values = values

    def fully_qualified_name(self):
        return "Communication.REQ_TEST"

    def to_python_dict(self):
        return self._values


class Symbols:
    def __init__(self, values):
        self._values = values

    def iter_record_objects(self):
        return iter([Record(self._values)])


class LinksTest(unittest.TestCase):
    def test_rendered_content_preserves_lists_and_resolves_known_references(self) -> None:
        renderer = SimpleNamespace(
            field_value_for=lambda _id, _field: (
                "* An item wraps\nonto the next line\nand another\n"
                "  * Nested\n    continuation\n\n"
                ":requirement:upstream-ref:`Parent <Communication.Parent>`\n"
                ":requirement:upstream-ref:`Other <External.Other>`"
            )
        )
        content = trlc_to_needs._render_content(
            renderer, "Communication.REQ_TEST", {"Communication.Parent"}
        )
        self.assertIn("* An item wraps\n  onto the next line\n  and another", content)
        self.assertIn("  * Nested\n    continuation", content)
        self.assertIn(":need:`Parent <Communication__Parent>`", content)
        self.assertIn(":requirement:upstream-ref:`Other <External.Other>`", content)

    def test_rendered_content_rejects_missing_description(self) -> None:
        renderer = SimpleNamespace(field_value_for=lambda _id, _field: None)
        with self.assertRaisesRegex(ValueError, "Missing description"):
            trlc_to_needs._render_content(renderer, "Communication.REQ_TEST", set())

    def test_rendered_content_preserves_directives_after_a_list(self) -> None:
        rendered = (
            "* Item\nwrapped text\n\n"
            ".. image:: images/diagram.svg\n"
            "   :alt: Diagram\n\n"
            ".. note::\n\n"
            "   Additional detail."
        )
        renderer = SimpleNamespace(field_value_for=lambda _id, _field: rendered)
        self.assertEqual(
            trlc_to_needs._render_content(renderer, "Communication.REQ_TEST", set()),
            rendered.replace("* Item\nwrapped text", "* Item\n  wrapped text"),
        )

    def test_versioned_links_are_preserved(self) -> None:
        self.assertEqual(
            trlc_to_needs._links(
                [
                    {"item": "Communication.FEAT_X", "version": 2},
                    {"item": "Communication.ASR_Y", "version": 1},
                ]
            ),
            [
                "Communication__FEAT_X[version==2]",
                "Communication__ASR_Y[version==1]",
            ],
        )

    def test_safety_values_match_sphinx_needs(self) -> None:
        self.assertEqual(trlc_to_needs._safety("B"), "ASIL_B")
        self.assertEqual(trlc_to_needs._safety("D"), "ASIL_D")
        self.assertEqual(trlc_to_needs._safety("QM"), "QM")

    def test_record_is_converted_to_need(self) -> None:
        needs = trlc_to_needs.records_to_needs(
            Symbols(
                {
                    "description": "The component shall test this conversion.",
                    "version": 2,
                    "status": "valid",
                    "safety": "B",
                    "derived_from": [
                        {"item": "Communication.ASR_PARENT", "version": 1}
                    ],
                }
            )
        )
        self.assertEqual(
            needs["Communication__REQ_TEST"],
            {
                "id": "Communication__REQ_TEST",
                "trlc_id": "Communication.REQ_TEST",
                "type": "feat_req",
                "title": "REQ_TEST",
                "content": "The component shall test this conversion.",
                "version": 2,
                "status": "valid",
                "safety": "ASIL_B",
                "docname": "score/mw/com/dependability/requirements/example",
                "lineno": 17,
                "derived_from": [
                    "Communication__ASR_PARENT",
                ],
                "derived_from_versions": [
                    "Communication__ASR_PARENT[version==1]",
                ],
            },
        )


if __name__ == "__main__":
    unittest.main()
