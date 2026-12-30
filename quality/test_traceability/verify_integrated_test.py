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

import verify_integrated


def document(entries):
    return {"current_version": "1.0", "versions": {"1.0": {"needs": entries}}}


class VerifyIntegratedTest(unittest.TestCase):
    def setUp(self):
        self.requirements = document({"R": {"type": "comp_req"}})
        self.tests = document({"T": {"type": "testcase", "test_result": "passed", "traces": ["R"]}})
        self.integrated = document({
            "R": {"id": "R", "source_need_id": "R", "type": "comp_req", "is_external": False, "traces_back": ["T"]},
            "T": {"id": "T", "source_need_id": "T", "type": "testcase", "is_external": False, "test_result": "passed", "traces": ["R"]},
        })
        self.metrics = {"overall_metrics": {"total": 1}, "tests": {"total": 1}}
        self.html = '<div id="R"></div><div id="T"></div><a href="#R"></a><a href="#T"></a>'

    def test_native_trace_and_backlink_are_required(self):
        self.assertEqual(verify_integrated.verify(
            self.requirements, self.tests, self.integrated, self.metrics, self.html
        ), (1, 1, 1))
        self.integrated["versions"]["1.0"]["needs"]["R"]["traces_back"] = []
        with self.assertRaisesRegex(ValueError, "backlink missing"):
            verify_integrated.verify(self.requirements, self.tests, self.integrated, self.metrics, self.html)

    def test_external_or_unanchored_needs_are_rejected(self):
        self.integrated["versions"]["1.0"]["needs"]["R"]["is_external"] = True
        with self.assertRaisesRegex(ValueError, "not a native"):
            verify_integrated.verify(self.requirements, self.tests, self.integrated, self.metrics, self.html)
        self.integrated["versions"]["1.0"]["needs"]["R"]["is_external"] = False
        with self.assertRaisesRegex(ValueError, "anchor missing"):
            verify_integrated.verify(self.requirements, self.tests, self.integrated, self.metrics, "")


if __name__ == "__main__":
    unittest.main()
