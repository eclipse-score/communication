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

"""Generate visitor-only headers for internal C++ access tests."""

load("@rules_cc//cc:defs.bzl", "CcInfo")
load("@rules_cc//cc/common:cc_common.bzl", "cc_common")

def _visitor_test_artifacts_impl(ctx):
    output = ctx.actions.declare_directory(ctx.label.name + "_out")
    ctx.actions.run(
        executable = ctx.executable._generator,
        outputs = [output],
        arguments = ["--output", output.path, "--visitor-output"],
        mnemonic = "GenerateVisitorTestHeaders",
    )
    headers = depset([output])
    return [
        DefaultInfo(files = headers),
        CcInfo(compilation_context = cc_common.create_compilation_context(
            headers = headers,
            system_includes = depset([output.path]),
        )),
    ]

visitor_test_artifacts = rule(
    implementation = _visitor_test_artifacts_impl,
    attrs = {
        "_generator": attr.label(
            default = Label("//score/mw/com/impl/bindings/someip/serialization/generators/test/serializers:create_test_model"),
            executable = True,
            cfg = "exec",
        ),
    },
)
