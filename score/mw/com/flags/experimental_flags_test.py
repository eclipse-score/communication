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

"""Checks the rules for experimental feature flags documented in CI.md#feature-flags.

Every `bool_flag` named `experimental_enable_*` in the checked package must
  * default to False,
  * be switched to True by a `build:<name>` config in .bazelrc, and
  * be reachable from `build:activate_all_experimental_features`, which is the configuration the CI tests, and
  * be listed (as "False") in the `no_experimental_features_enabled` config_setting, which matches the default
    configuration in select().
Vice versa, .bazelrc and the config_setting must not refer to flags of the checked package which do not exist (anymore).
"""

import os
import unittest

from score.flags.experimental_flags import check_experimental_flags

_FLAGS_PACKAGE = "//score/mw/com/flags"
_ALL_FEATURES_CONFIG = "activate_all_experimental_features"


class ExperimentalFlagsTest(unittest.TestCase):
    def test_repository_follows_the_feature_flag_rules(self):
        with open(os.environ["FLAGS_BUILD_FILE"], encoding="utf-8") as stream:
            build_text = stream.read()
        with open(os.environ["BAZELRC_FILE"], encoding="utf-8") as stream:
            bazelrc_text = stream.read()

        self.assertEqual([], check_experimental_flags(build_text, bazelrc_text, _FLAGS_PACKAGE))

    def test_someip_config_enables_binding(self):
        with open(os.environ["BAZELRC_FILE"], encoding="utf-8") as stream:
            lines = stream.read().splitlines()

        self.assertIn(f"build:someip --{_FLAGS_PACKAGE}:experimental_enable_someip_binding=True", lines)


_BUILD = """
bool_flag(
    name = "experimental_enable_foo",
    build_setting_default = False,
)

bool_flag(
    name = "not_an_experimental_flag",
    build_setting_default = True,
)

config_setting(
    name = "no_experimental_features_enabled",
    flag_values = {
        ":experimental_enable_foo": "False",
    },
)
"""

_BAZELRC = f"""
# comment
build:foo --{_FLAGS_PACKAGE}:experimental_enable_foo=True
build:{_ALL_FEATURES_CONFIG} --config=foo
"""


class CheckExperimentalFlagsTest(unittest.TestCase):
    def test_accepts_flag_that_is_activated_by_the_group(self):
        self.assertEqual([], check_experimental_flags(_BUILD, _BAZELRC, _FLAGS_PACKAGE))

    def test_accepts_flag_that_is_activated_via_nested_config(self):
        bazelrc = _BAZELRC.replace(f"build:{_ALL_FEATURES_CONFIG} --config=foo", "build:bar --config=foo") + (
            f"build:{_ALL_FEATURES_CONFIG} --config=bar\n"
        )

        self.assertEqual([], check_experimental_flags(_BUILD, bazelrc, _FLAGS_PACKAGE))

    def test_rejects_flag_missing_in_the_group(self):
        bazelrc = _BAZELRC.replace(f"build:{_ALL_FEATURES_CONFIG} --config=foo", "")

        errors = check_experimental_flags(_BUILD, bazelrc, _FLAGS_PACKAGE)

        self.assertEqual(1, len(errors))
        self.assertIn("experimental_enable_foo: not set to True", errors[0])

    def test_rejects_flag_without_config(self):
        errors = check_experimental_flags(_BUILD, "", _FLAGS_PACKAGE)

        self.assertEqual(1, len(errors))
        self.assertIn("no 'build:<name>", errors[0])

    def test_rejects_flag_that_is_active_by_default(self):
        errors = check_experimental_flags(_BUILD.replace("= False", "= True"), _BAZELRC, _FLAGS_PACKAGE)

        self.assertEqual(1, len(errors))
        self.assertIn("build_setting_default must be False", errors[0])

    def test_rejects_removed_flag_that_is_still_set_in_bazelrc(self):
        bazelrc = _BAZELRC + f"build:old --{_FLAGS_PACKAGE}:experimental_enable_removed=True\n"

        errors = check_experimental_flags(_BUILD, bazelrc, _FLAGS_PACKAGE)

        self.assertEqual(1, len(errors))
        self.assertIn("experimental_enable_removed, which is not defined", errors[0])

    def test_rejects_flag_missing_in_the_no_features_config_setting(self):
        build = _BUILD.replace('":experimental_enable_foo": "False"', "")

        errors = check_experimental_flags(build, _BAZELRC, _FLAGS_PACKAGE)

        self.assertEqual(1, len(errors))
        self.assertIn("experimental_enable_foo: not set to", errors[0])

    def test_rejects_flag_that_is_enabled_in_the_no_features_config_setting(self):
        build = _BUILD.replace('":experimental_enable_foo": "False"', '":experimental_enable_foo": "True"')

        errors = check_experimental_flags(build, _BAZELRC, _FLAGS_PACKAGE)

        self.assertEqual(1, len(errors))
        self.assertIn('experimental_enable_foo: not set to "False"', errors[0])

    def test_rejects_missing_no_features_config_setting(self):
        build = _BUILD.replace("no_experimental_features_enabled", "something_else")

        errors = check_experimental_flags(build, _BAZELRC, _FLAGS_PACKAGE)

        self.assertEqual(1, len(errors))
        self.assertIn("config_setting no_experimental_features_enabled not found", errors[0])

    def test_rejects_removed_flag_that_is_still_in_the_no_features_config_setting(self):
        build = _BUILD.replace(
            '":experimental_enable_foo": "False"',
            '":experimental_enable_foo": "False", ":experimental_enable_removed": "False"',
        )

        errors = check_experimental_flags(build, _BAZELRC, _FLAGS_PACKAGE)

        self.assertEqual(1, len(errors))
        self.assertIn("experimental_enable_removed, which is not defined", errors[0])


if __name__ == "__main__":
    unittest.main()
