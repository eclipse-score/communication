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

import native_needs


def document(needs):
    return {"current_version": "1.0", "versions": {"1.0": {"needs": needs}}}


class NativeNeedsTest(unittest.TestCase):
    def test_maps_links_and_preserves_source_fields(self):
        requirements = document({
            "P": {"id": "P", "type": "feat_req", "trlc_id": "Pkg.Parent"},
            "R": {
                "id": "R", "type": "comp_req", "trlc_id": "Pkg.Req",
                "derived_from": ["P"], "derived_from_versions": ["P[version==2]"],
                "content": ":need:`Parent <P>`", "note": "Original note",
            },
        })
        tests = document({"T": {"id": "T", "type": "testcase", "traces": ["R"]}})
        mapped_requirements, mapped_tests = native_needs.map_documents(requirements, tests)
        by_source = {
            need["source_need_id"]: need
            for doc in (mapped_requirements, mapped_tests)
            for need in native_needs.current_needs(doc).values()
        }
        parent, requirement, test = (by_source[key] for key in ("P", "R", "T"))
        self.assertIn("__trace__req_", requirement["id"])
        self.assertEqual(requirement["trlc_id"], "Pkg.Req")
        self.assertEqual(requirement["note"], "Original note")
        self.assertEqual(requirement["derived_from"], [parent["id"]])
        self.assertEqual(requirement["derived_from_versions"], [parent["id"] + "[version==2]"])
        self.assertEqual(requirement["content"], f':need:`Parent <{parent["id"]}>`')
        self.assertEqual(test["traces"], [requirement["id"]])
        self.assertIn("P", native_needs.current_needs(requirements))

    def test_native_ids_are_readable_bounded_and_distinct(self):
        long_name = "Very_Long_Requirement_Name_With_Extra_Characters"
        first = {"type": "comp_req", "trlc_id": f"First.{long_name}"}
        second = {"type": "comp_req", "trlc_id": f"Second.{long_name}"}
        first_id = native_needs.native_id("First__" + long_name, first)
        second_id = native_needs.native_id("Second__" + long_name, second)
        self.assertTrue(first_id.startswith("comp_req__trace__very_long_"))
        self.assertLessEqual(len(first_id), 45)
        self.assertEqual(len(first_id.split("__")), 3)
        self.assertNotEqual(first_id, second_id)
        self.assertEqual(first_id, native_needs.native_id("First__" + long_name, first))

    def test_missing_targets_and_duplicate_ids_fail(self):
        requirements = document({"R": {"id": "R", "type": "comp_req", "derived_from": ["missing"]}})
        with self.assertRaisesRegex(ValueError, "unexported ID"):
            native_needs.map_documents(requirements, document({}))
        with self.assertRaisesRegex(ValueError, "Duplicate"):
            native_needs.map_documents(requirements, document({"R": {"id": "R", "type": "testcase"}}))


if __name__ == "__main__":
    unittest.main()
