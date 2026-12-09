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
import unittest
from unittest.mock import patch

from dependable_targets import collect_implementations, discover_implementations


def rule(name, kind, **attributes):
    return {
        "target": {
            "rule": {
                "name": name,
                "ruleClass": kind,
                "attribute": [{"name": key, "stringListValue": value} for key, value in attributes.items()],
            }
        }
    }


class CollectImplementationsTest(unittest.TestCase):
    def test_follows_only_component_edges_and_deduplicates(self):
        results = [
            rule("//a:root", "_dependable_element_index", components=["//a:component"]),
            rule("//a:component", "_component_test", components=["//a:nested", "//a:unit"]),
            rule("//a:nested", "_component_test", components=["//a:unit"]),
            rule("//a:unit", "_unit", implementation=["//a:library"]),
            rule("//other:unit", "_unit", implementation=["//other:library"]),
        ]
        self.assertEqual(collect_implementations(results, ["//a:root"]), ["//a:library"])

    def test_uses_configured_implementation_and_allows_empty_units(self):
        results = [
            rule("//a:root", "_dependable_element_index", components=["//a:empty", "//a:qnx"]),
            rule("//a:empty", "_unit", implementation=[]),
            rule("//a:qnx", "_unit", implementation=["//a:qnx_library"]),
        ]
        with self.assertWarnsRegex(UserWarning, "//a:empty"):
            self.assertEqual(collect_implementations(results, ["//a:root"]), ["//a:qnx_library"])

    def test_fails_when_a_component_reference_is_missing(self):
        results = [rule("//a:root", "_dependable_element_index", components=["//a:missing"])]
        with self.assertRaisesRegex(ValueError, "missing"):
            collect_implementations(results, ["//a:root"])

    def test_fails_when_no_implementation_is_found(self):
        results = [
            rule("//a:root", "_dependable_element_index", components=["//a:empty"]),
            rule("//a:empty", "_unit", implementation=[]),
        ]
        with self.assertRaisesRegex(ValueError, "implementation"):
            collect_implementations(results, ["//a:root"])


class DiscoverImplementationsTest(unittest.TestCase):
    @patch("dependable_targets.subprocess.check_output")
    def test_selects_configured_compatible_implementations(self, bazel):
        graph = {
            "results": [
                rule("//a:root", "_dependable_element_index", components=["//a:unit"]),
                rule("//a:unit", "_unit", implementation=["//a:qnx", "//a:linux"]),
            ]
        }
        bazel.side_effect = [
            "//a:root\n",
            "//a:root\n//a:unit\n",
            json.dumps(graph),
            "@@//a:qnx False\n@@//a:linux True\n",
        ]
        self.assertEqual(discover_implementations("/workspace", ["qnx"]), ["//a:qnx"])
        self.assertTrue(all("--config=qnx" in call.args[0] for call in bazel.call_args_list[2:]))

    @patch("dependable_targets.subprocess.check_output")
    def test_incomplete_compatibility_output_fails(self, bazel):
        graph = {
            "results": [
                rule("//a:root", "_dependable_element_index", components=["//a:unit"]),
                rule("//a:unit", "_unit", implementation=["//a:one", "//a:two"]),
            ]
        }
        bazel.side_effect = [
            "//a:root\n",
            "//a:root\n//a:unit\n",
            json.dumps(graph),
            "@@//a:one False\n",
        ]
        with self.assertRaisesRegex(ValueError, "compatibility"):
            discover_implementations("/workspace", ["qnx"])


if __name__ == "__main__":
    unittest.main()
