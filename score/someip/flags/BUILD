load("@bazel_skylib//rules:common_settings.bzl", "bool_flag")
load("@rules_python//python:defs.bzl", "py_test")

bool_flag(
    name = "experimental_enable_someip_daemon",
    build_setting_default = False,
    visibility = ["//score/someip:__subpackages__"],
)

label_flag(
    name = "qnx_sdp_target",
    build_setting_default = "//score/someip/routing_module/udp_transport:default_qnx_sdp_target",
    visibility = ["//visibility:public"],
)

config_setting(
    name = "someip_daemon_enabled",
    flag_values = {
        ":experimental_enable_someip_daemon": "True",
    },
    visibility = ["//visibility:public"],
)

config_setting(
    name = "no_experimental_features_enabled",
    flag_values = {
        ":experimental_enable_someip_daemon": "False",
    },
    visibility = ["//visibility:private"],
)

py_test(
    name = "experimental_flags_test",
    srcs = ["experimental_flags_test.py"],
    data = [
        "BUILD",
        "//:.bazelrc",
    ],
    env = {
        "BAZELRC_FILE": "$(rootpath //:.bazelrc)",
        "FLAGS_BUILD_FILE": "$(rootpath :BUILD)",
    },
    target_compatible_with = ["@platforms//os:linux"],
    deps = ["//score/flags:experimental_flags"],
)
