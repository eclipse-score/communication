"""Helpers for the experimental SOME/IP daemon flag."""

load("@bazel_skylib//rules:common_settings.bzl", "BuildSettingInfo")

visibility(["//..."])

SOMEIP_DAEMON_ENABLED_ONLY = select({
    "//score/someip/flags:someip_daemon_enabled": [],
    "//conditions:default": ["@platforms//:incompatible"],
})

def if_someip_daemon_enabled(labels):
    """Returns labels only when the SOME/IP daemon is enabled."""
    return select({
        "//score/someip/flags:someip_daemon_enabled": labels,
        "//conditions:default": [],
    })

def _flag_make_variable_impl(ctx):
    return [platform_common.TemplateVariableInfo({ctx.attr.variable: str(ctx.attr.flag[BuildSettingInfo].value)})]

flag_make_variable = rule(
    implementation = _flag_make_variable_impl,
    doc = "Exposes a build setting value as make variable, for `defines` of targets listing this in `toolchains`.",
    attrs = {
        "flag": attr.label(mandatory = True, providers = [BuildSettingInfo]),
        "variable": attr.string(mandatory = True),
    },
)
