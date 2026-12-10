"""Checks experimental feature flag policy for a single Bazel package."""

import re

_FLAG_PREFIX = "experimental_enable_"
_ALL_FEATURES_CONFIG = "activate_all_experimental_features"
_NO_FEATURES_SETTING = "no_experimental_features_enabled"

_BOOL_FLAG_CALL = re.compile(r"^bool_flag\((.*?)^\)", re.DOTALL | re.MULTILINE)
_CONFIG_SETTING_CALL = re.compile(r"^config_setting\((.*?)^\)", re.DOTALL | re.MULTILINE)
_NAME = re.compile(r'\bname\s*=\s*"([^"]+)"')
_DEFAULT = re.compile(r"\bbuild_setting_default\s*=\s*(\w+)")
_RC_CONFIG = re.compile(r"^build:(\S+)\s+--config=(\S+)$")


def _parse_experimental_flags(build_text):
    flags = {}
    for call in _BOOL_FLAG_CALL.finditer(build_text):
        name = _NAME.search(call.group(1))
        default = _DEFAULT.search(call.group(1))
        if name and name.group(1).startswith(_FLAG_PREFIX):
            flags[name.group(1)] = default.group(1) if default else None
    return flags


def _parse_no_features_setting(build_text, flags_package):
    flag_value = re.compile(r'"(?:' + re.escape(flags_package) + r")?:(" + _FLAG_PREFIX + r'\w+)":\s*"(\w+)"')
    for call in _CONFIG_SETTING_CALL.finditer(build_text):
        name = _NAME.search(call.group(1))
        if name and name.group(1) == _NO_FEATURES_SETTING:
            return {flag.group(1): flag.group(2) for flag in flag_value.finditer(call.group(1))}
    return None


def _parse_bazelrc(bazelrc_text, flags_package):
    rc_flag = re.compile(r"^build:(\S+)\s+--" + re.escape(flags_package) + r":(\S+)=(\S+)$")
    config_flags = {}
    config_refs = {}
    for line in bazelrc_text.splitlines():
        line = line.strip()
        if flag := rc_flag.match(line):
            config_flags.setdefault(flag.group(1), {})[flag.group(2)] = flag.group(3)
        elif ref := _RC_CONFIG.match(line):
            config_refs.setdefault(ref.group(1), set()).add(ref.group(2))
    return config_flags, config_refs


def _expand(config, config_refs):
    seen = set()
    todo = [config]
    while todo:
        current = todo.pop()
        if current not in seen:
            seen.add(current)
            todo.extend(config_refs.get(current, ()))
    return seen


def check_experimental_flags(build_text, bazelrc_text, flags_package):
    """Returns a list of policy violations for flags in the specified package."""
    flags = _parse_experimental_flags(build_text)
    no_features_setting = _parse_no_features_setting(build_text, flags_package)
    config_flags, config_refs = _parse_bazelrc(bazelrc_text, flags_package)
    activated = {}
    for config in _expand(_ALL_FEATURES_CONFIG, config_refs):
        for flag, value in config_flags.get(config, {}).items():
            activated[flag] = value

    errors = []
    if not flags:
        errors.append(f"No flag named {_FLAG_PREFIX}* found in {flags_package}, is the BUILD file parsed correctly?")
    if no_features_setting is None:
        errors.append(f"config_setting {_NO_FEATURES_SETTING} not found in {flags_package}.")
    for flag, default in sorted(flags.items()):
        if no_features_setting is not None and no_features_setting.get(flag) != "False":
            errors.append(f'{flag}: not set to "False" in the config_setting {_NO_FEATURES_SETTING}.')
        if default != "False":
            errors.append(f"{flag}: build_setting_default must be False, but is {default}.")
        if not any(values.get(flag) == "True" for values in config_flags.values()):
            errors.append(f"{flag}: no 'build:<name> --{flags_package}:{flag}=True' config found in .bazelrc.")
        elif activated.get(flag) != "True":
            errors.append(f"{flag}: not set to True by build:{_ALL_FEATURES_CONFIG} in .bazelrc.")
    for flag in sorted(set(no_features_setting or {}) - set(flags)):
        errors.append(
            f"config_setting {_NO_FEATURES_SETTING} refers to {flag}, which is not defined in {flags_package}."
        )
    for config, values in sorted(config_flags.items()):
        for flag in sorted(set(values) - set(flags)):
            if flag.startswith(_FLAG_PREFIX):
                errors.append(f"build:{config} in .bazelrc sets {flag}, which is not defined in {flags_package}.")
    return errors
