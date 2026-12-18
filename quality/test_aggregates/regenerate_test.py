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

import contextlib
import importlib.util
import io
from pathlib import Path
import subprocess
import unittest
from unittest.mock import patch

_SPEC = importlib.util.spec_from_file_location("regenerate", Path(__file__).with_name("regenerate.py"))
assert _SPEC is not None and _SPEC.loader is not None
regenerate = importlib.util.module_from_spec(_SPEC)
_SPEC.loader.exec_module(regenerate)


class ProbeIncompatibleTest(unittest.TestCase):
    def test_returns_incompatible_configured_targets(self):
        result = subprocess.CompletedProcess(
            ["bazel"], 0, stdout="//score/mw/com:disabled\n", stderr=""
        )
        with patch.object(regenerate.subprocess, "run", return_value=result) as run:
            incompatible = regenerate.probe_incompatible(
                ["//score/mw/com:enabled", "//score/mw/com:disabled"], "bazel"
            )
        self.assertEqual(incompatible, {"//score/mw/com:disabled"})
        self.assertEqual(run.call_args.args[0][1], "cquery")

    def test_fails_on_analysis_error_even_with_incompatibility_warning(self):
        error = "WARNING: Target //score/mw/com:disabled is incompatible\nERROR: analysis failed\n"
        result = subprocess.CompletedProcess(["bazel"], 1, stdout="", stderr=error)
        stderr = io.StringIO()
        with patch.object(regenerate.subprocess, "run", return_value=result):
            with contextlib.redirect_stderr(stderr), self.assertRaises(subprocess.CalledProcessError):
                regenerate.probe_incompatible(["//score/mw/com:disabled"], "bazel")
        self.assertEqual(stderr.getvalue(), error)


if __name__ == "__main__":
    unittest.main()
