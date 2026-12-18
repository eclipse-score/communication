load("@bazel_skylib//rules:common_settings.bzl", "bool_flag", "int_flag")
load("@rules_python//python:defs.bzl", "py_test")
load(":flags.bzl", "flag_make_variable")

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

# Benchmark-only builds of the QNX routing module, set by the transition in //score/someip/benchmark.
bool_flag(
    name = "benchmark_tx_copy_payload",
    build_setting_default = False,
    visibility = ["//score/someip/benchmark:__pkg__"],
)

config_setting(
    name = "benchmark_tx_copy_payload_enabled",
    flag_values = {
        ":benchmark_tx_copy_payload": "True",
    },
    visibility = ["//score/someip/routing_module:__subpackages__"],
)

# LoLa samples the routing module holds per TX event while their datagrams are in flight (1 to 255).
int_flag(
    name = "tx_max_sample_count",
    build_setting_default = 3,
    visibility = ["//score/someip/benchmark:__pkg__"],
)

flag_make_variable(
    name = "tx_max_sample_count_variable",
    flag = ":tx_max_sample_count",
    variable = "SOMEIP_TX_MAX_SAMPLE_COUNT",
    visibility = ["//score/someip/routing_module/tx_handler:__pkg__"],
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
