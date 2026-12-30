"""Export TRLC requirement records as Sphinx-Needs JSON."""

load("@trlc//:trlc.bzl", "TrlcProviderInfo")

visibility(["//..."])

def _trlc_needs_json_impl(ctx):
    trlc_files = depset(transitive = [
        files
        for dep in ctx.attr.deps
        for files in (
            dep[TrlcProviderInfo].spec,
            dep[TrlcProviderInfo].reqs,
            dep[TrlcProviderInfo].deps,
        )
    ])
    output = ctx.actions.declare_file("needs.json")
    args = ctx.actions.args()
    args.add("--output", output.path)
    args.add("--project", ctx.attr.project)
    args.add_all(trlc_files, before_each = "--input")

    ctx.actions.run(
        inputs = trlc_files,
        outputs = [output],
        executable = ctx.executable._exporter,
        arguments = [args],
        progress_message = "Exporting TRLC requirements to Sphinx-Needs JSON for %s" % ctx.label,
        mnemonic = "TrlcNeedsExport",
        tools = [ctx.executable._exporter],
    )
    return [DefaultInfo(files = depset([output]))]

trlc_needs_json = rule(
    implementation = _trlc_needs_json_impl,
    attrs = {
        "deps": attr.label_list(
            providers = [TrlcProviderInfo],
            mandatory = True,
            allow_empty = False,
            doc = "Requirement targets whose transitive TRLC sources and specifications are exported.",
        ),
        "project": attr.string(
            default = "score_communication",
            doc = "Sphinx-Needs project name stored in the exported JSON.",
        ),
        "_exporter": attr.label(
            default = Label("//tools/trlc_to_needs"),
            executable = True,
            cfg = "exec",
        ),
    },
    doc = "Export transitive TRLC requirement records to Sphinx-Needs JSON.",
)
