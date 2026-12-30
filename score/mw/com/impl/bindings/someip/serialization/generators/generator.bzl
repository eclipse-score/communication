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

"""Public macros for generating SOME/IP C++ artifacts and serializer shared library."""

load("@rules_cc//cc:defs.bzl", "CcInfo", "cc_binary", "cc_library")
load("@rules_cc//cc/common:cc_common.bzl", "cc_common")
load("@score_inc_ecu_model//score/parsers/runner:parsers.bzl", "score_ecu_model_parser")

def _score_someip_cpp_artifacts_gen_impl(ctx):
    artifacts = ctx.actions.declare_directory(ctx.label.name + "_out")
    args = ctx.actions.args()
    args.add("--input", ctx.file.model)
    args.add("--output-dir", artifacts.path)
    if ctx.attr.validate_model:
        args.add("--validate-model")
    args.add("--submodule", ctx.attr.submodule)
    ctx.actions.run(
        executable = ctx.attr._runner[DefaultInfo].files_to_run,
        inputs = [ctx.file.model],
        outputs = [artifacts],
        arguments = [args],
        mnemonic = "GenerateScoreSomeipCppArtifacts",
        progress_message = "Generate SOME/IP C++ artifacts for {}".format(ctx.label),
    )
    headers = depset([artifacts])
    serializer_sources = []
    serializer_exports = []
    if ctx.attr.submodule != "datatypes":
        sources = ctx.actions.declare_directory(ctx.label.name + "_sources.cpp")
        ctx.actions.run_shell(
            inputs = [artifacts],
            outputs = [sources],
            arguments = [artifacts.path, sources.path],
            command = 'mkdir -p "$2" && find -L "$1/someip/serialization" -maxdepth 2 -type f -name "*.cpp" -exec cp -t "$2" {} +',
            mnemonic = "ExtractSerializerSources",
        )
        serializer_sources.append(sources)
        exports = ctx.actions.declare_file(ctx.label.name + "_exports.lds")
        ctx.actions.run_shell(
            inputs = [artifacts],
            outputs = [exports],
            arguments = [artifacts.path, exports.path],
            command = 'cp "$1/someip/serialization/serializer_exports.lds" "$2"',
            mnemonic = "ExtractSerializerExports",
        )
        serializer_exports.append(exports)
    return [
        DefaultInfo(files = headers),
        OutputGroupInfo(
            serializer_sources = depset(serializer_sources),
            serializer_exports = depset(serializer_exports),
        ),
        CcInfo(compilation_context = cc_common.create_compilation_context(
            headers = headers,
            system_includes = depset([artifacts.path]),
        )),
    ]

someip_cpp_artifacts = rule(
    implementation = _score_someip_cpp_artifacts_gen_impl,
    doc = "Internal rule generating C++ artifacts from a final model pickle.",
    attrs = {
        "model": attr.label(
            mandatory = True,
            allow_single_file = [".pkl"],
            doc = "Target providing one trusted ECU-model pickle with resolved references.",
        ),
        "submodule": attr.string(
            default = "interface_serializers",
            values = ["interface_serializers", "datatypes"],
            doc = "Select interface serializers or datatype headers.",
        ),
        "validate_model": attr.bool(
            default = False,
            doc = "Validate the input model structure before generating artifacts.",
        ),
        "_runner": attr.label(
            default = Label("//score/mw/com/impl/bindings/someip/serialization/generators:generator_runner"),
            cfg = "exec",
            executable = True,
        ),
    },
)

def score_someip_cpp_artifacts_gen(
        name,
        franca_srcs = [],
        franca_deps = [],
        defined = [],
        need_preprocessor = False,
        import_uri_prefixes = [],
        interface_design_only = False,
        interface_depl_only = False,
        submodule = None,
        validate_model = False,
        protobuf_deps = [],
        model_pickles = [],
        **kwargs):
    """Generate SOME/IP C++ artifacts from Franca, Protobuf, or design model inputs.

    Args:
        name: Target name.
        franca_srcs: Franca source labels to parse.
        franca_deps: Franca dependency labels, used only with franca_srcs.
        protobuf_deps: Protobuf targets providing ProtoInfo descriptors.
        model_pickles: Existing model registry pickles to use as inputs.
        defined: Symbols passed to the Franca parser as defined.
        need_preprocessor: Whether to preprocess Franca inputs.
        import_uri_prefixes: URI prefixes to strip from Franca imports.
        interface_design_only: Parse Franca design information without deployment inputs.
        interface_depl_only: Parse deployment files using FIDL design model pickles.
        submodule: When omitted, use datatypes for interface_design_only and
            interface_serializers otherwise.
        validate_model: Validate the model before generation.
        **kwargs: Common Bazel rule attributes forwarded to the generated targets.
    """
    if submodule == None:
        submodule = "datatypes" if interface_design_only else "interface_serializers"
    if interface_design_only and submodule != "datatypes":
        fail("interface_design_only requires submodule = 'datatypes' to generate headers only")
    target_visibility = kwargs.pop("visibility", ["//visibility:public"])
    parse_target = name + "_interface_definitions"
    score_ecu_model_parser(
        name = parse_target,
        franca_srcs = franca_srcs,
        franca_deps = franca_deps,
        protobuf_deps = protobuf_deps,
        model_pickles = model_pickles,
        defined = defined,
        need_preprocessor = need_preprocessor,
        import_uri_prefixes = import_uri_prefixes,
        interface_design_only = interface_design_only,
        interface_depl_only = interface_depl_only,
        visibility = ["//visibility:private"],
        **kwargs
    )

    someip_cpp_artifacts(
        name = name,
        model = ":" + parse_target,
        submodule = submodule,
        validate_model = validate_model,
        visibility = target_visibility,
        **kwargs
    )

def score_someip_cpp_serializer_library(name, artifacts, **kwargs):
    """Independently compile generated serializers into a caller-owned shared library.

    Args:
        name: Name of the shared library, conventionally ending in .so.
        artifacts: Label of artifacts generated with submodule interface_serializers.
        **kwargs: Additional cc_binary attributes, including deps, testonly and visibility.
    """
    native.filegroup(
        name = name + "_sources",
        srcs = [artifacts],
        output_group = "serializer_sources",
        testonly = kwargs.get("testonly", False),
        visibility = ["//visibility:private"],
    )
    native.filegroup(
        name = name + "_exports",
        srcs = [artifacts],
        output_group = "serializer_exports",
        testonly = kwargs.get("testonly", False),
        visibility = ["//visibility:private"],
    )
    cc_library(
        name = name + "_implementation",
        srcs = [":" + name + "_sources"],
        copts = ["-std=c++17"] + kwargs.pop("copts", []),
        alwayslink = True,
        linkstatic = True,
        testonly = kwargs.get("testonly", False),
        visibility = ["//visibility:private"],
        defines = kwargs.pop("defines", []),
        includes = kwargs.pop("includes", []),
        features = ["-supports_start_end_lib"] + kwargs.get("features", []),
        deps = [
            artifacts,
            Label("@score_baselibs//score/serialization"),
            Label("@score_baselibs//score/static_reflection_with_serialization/visitor"),
            Label("//score/mw/com/impl/serialization:i_serializer"),
            Label("//score/mw/com/impl/serialization:serializer_abi"),
            Label("//score/mw/com/impl/serialization:serializer_abi_info"),
            Label("//score/mw/com/impl/serialization:serializer_errc"),
            Label("//score/mw/com/impl/bindings/someip/serialization/strategy:someip_strategy"),
        ] + kwargs.pop("deps", []),
    )
    cc_binary(
        name = name,
        deps = [":" + name + "_implementation"],
        features = ["-supports_start_end_lib"] + kwargs.pop("features", []),
        additional_linker_inputs = [":" + name + "_exports"] + kwargs.pop("additional_linker_inputs", []),
        linkopts = ["-Wl,--version-script=$(location :" + name + "_exports)"] + kwargs.pop("linkopts", []),
        linkshared = True,
        visibility = kwargs.pop("visibility", ["//visibility:public"]),
        **kwargs
    )
