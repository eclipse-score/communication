"""Default input for documentation builds without runtime test results."""

def _results_repository_impl(ctx):
    ctx.file("BUILD.bazel", 'exports_files(["test_needs.json"])\n')
    ctx.file(
        "test_needs.json",
        '{"current_version":"0.0.0","project":"score_communication","versions":{"0.0.0":{"needs":{}}}}\n',
    )

results_repository = repository_rule(implementation = _results_repository_impl)

def _results_extension_impl(_ctx):
    results_repository(name = "mw_com_test_results")

results = module_extension(implementation = _results_extension_impl)
