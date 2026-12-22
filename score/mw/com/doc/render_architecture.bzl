# Copyright (c) 2026 Contributors to the Eclipse Foundation
# SPDX-License-Identifier: Apache-2.0

"""Stage the architecture page with source-repository links."""

def _render_architecture_impl(ctx):
    output = ctx.actions.declare_file("sphinx_source/architecture_overview.md")
    args = ctx.actions.args()
    args.add("--input", ctx.file.src)
    args.add("--output", output)
    args.add("--source-root", ctx.var.get(
        "LOBSTER_SOURCE_ROOT",
        "https://github.com/eclipse-score/communication/blob/main/",
    ))
    ctx.actions.run(
        executable = ctx.executable._renderer,
        inputs = [ctx.file.src],
        outputs = [output],
        arguments = [args],
        mnemonic = "RenderArchitecture",
    )
    return [DefaultInfo(files = depset([output]))]

render_architecture = rule(
    implementation = _render_architecture_impl,
    attrs = {
        "src": attr.label(allow_single_file = True, mandatory = True),
        "_renderer": attr.label(
            default = Label("//score/mw/com/doc:render_architecture"),
            executable = True,
            cfg = "exec",
        ),
    },
)
