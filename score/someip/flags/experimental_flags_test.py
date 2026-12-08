"""Checks the SOME/IP experimental feature flags."""

import os
import unittest

from score.flags.experimental_flags import check_experimental_flags

_FLAGS_PACKAGE = "//score/someip/flags"
_BUILD = """
bool_flag(
    name = "experimental_enable_foo",
    build_setting_default = False,
)

config_setting(
    name = "no_experimental_features_enabled",
    flag_values = {
        ":experimental_enable_foo": "False",
    },
)
"""
_BAZELRC = f"""
build:foo --{_FLAGS_PACKAGE}:experimental_enable_foo=True
build:activate_all_experimental_features --config=foo
"""


class ExperimentalFlagsTest(unittest.TestCase):
    def test_repository_follows_the_feature_flag_rules(self):
        with open(os.environ["FLAGS_BUILD_FILE"], encoding="utf-8") as stream:
            build_text = stream.read()
        with open(os.environ["BAZELRC_FILE"], encoding="utf-8") as stream:
            bazelrc_text = stream.read()

        self.assertEqual([], check_experimental_flags(build_text, bazelrc_text, _FLAGS_PACKAGE))

    def test_someip_config_enables_daemon(self):
        with open(os.environ["BAZELRC_FILE"], encoding="utf-8") as stream:
            lines = stream.read().splitlines()

        self.assertIn(f"build:someip --{_FLAGS_PACKAGE}:experimental_enable_someip_daemon=True", lines)


class CheckExperimentalFlagsTest(unittest.TestCase):
    def test_accepts_someip_flag(self):
        self.assertEqual([], check_experimental_flags(_BUILD, _BAZELRC, _FLAGS_PACKAGE))

    def test_rejects_flag_enabled_in_a_different_package(self):
        bazelrc = _BAZELRC.replace(_FLAGS_PACKAGE, "//score/mw/com/flags")

        errors = check_experimental_flags(_BUILD, bazelrc, _FLAGS_PACKAGE)

        self.assertEqual(1, len(errors))
        self.assertIn("no 'build:<name>", errors[0])

    def test_rejects_missing_no_features_entry(self):
        build = _BUILD.replace('":experimental_enable_foo"', '"//score/mw/com/flags:experimental_enable_foo"')

        errors = check_experimental_flags(build, _BAZELRC, _FLAGS_PACKAGE)

        self.assertEqual(1, len(errors))
        self.assertIn('not set to "False"', errors[0])


if __name__ == "__main__":
    unittest.main()
