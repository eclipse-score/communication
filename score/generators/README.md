# Generating artifacts from Franca models

`score_ecu_model_artifacts` parses Franca inputs into an ECU-model pickle and
generates C++ artifacts. The examples below assume a Bazel package
`//example_interfaces` containing:

- `my_interface_def.fidl`: datatype and interface definitions.
- `my_interface_depl.cdepl`: SOME/IP deployment definitions for those interfaces,
  including an import of `my_interface_def.fidl`.

The deployment file and its imports must be valid for the project. Add other
required Franca files to `franca_srcs` or `franca_deps` as appropriate.

## BUILD file

In `example_interfaces/BUILD`:

```starlark
load("//score/generators:generators.bzl", "cc_score_ecu_model_serializer_library", "score_ecu_model_artifacts")

# 1. Parse FIDL and generate datatype headers.
score_ecu_model_artifacts(
    name = "design",
    franca_srcs = ["my_interface_def.fidl"],
    design_only = True,
    subModule = "datatypes",
)

# 2. Parse deployment using the design pickle.
score_ecu_model_artifacts(
    name = "deployment",
    franca_srcs = ["my_interface_depl.cdepl"],
    depl_only = True,
    model_pickles = [":design_interface_definitions"],
    subModule = "interfaces",
)

cc_score_ecu_model_serializer_library(
    name = "deployment_serializer.so",
    artifacts = ":deployment",
)

# 3. Parse design and deployment together.
score_ecu_model_artifacts(
    name = "complete",
    franca_srcs = [
        "my_interface_def.fidl",
        "my_interface_depl.cdepl",
    ],
    subModule = "interfaces",
)

cc_score_ecu_model_serializer_library(
    name = "complete_serializer.so",
    artifacts = ":complete",
)
```

For project-specific import URIs, `import_uri_prefixes` can be used to strip
prefixes before resolving imports. See the macro's arguments in
[`generators.bzl`](./generators.bzl).

## 1. Design only

```sh
bazel build --config=someip //example_interfaces:design
```

The FIDL files are parsed without deployment information. The generator writes
datatype `.h` files under `bazel-bin/example_interfaces/design_out/`; it does
not generate serializer `.cpp` files or a `.so`. The parser also produces
`bazel-bin/example_interfaces/design_interface_definitions.pkl`.

For design-only parsing, arrays must have a maximum size in FIDL. Enum backing
types are inferred from their values, including inherited values.

## 2. Deployment only

```sh
bazel build --config=someip //example_interfaces:deployment //example_interfaces:deployment_serializer.so
```

The parser consumes the FDEPL/CDEPL files and one previously generated design
pickle; it does not reparse the FIDL. In this example, Bazel builds the design
pickle from `my_interface_def.fidl` if needed. An existing trusted design pickle can
instead be provided as a Bazel label in `model_pickles`; it must contain the
parsed FIDL graph required by the deployment files. Ensure it is up to date.

The earlier design `.h` files are **not inputs** to this step. The current
interface generator emits the datatype headers needed by the deployed
interfaces again, along with serializer headers, `.cpp` files and other
supporting files, under `bazel-bin/example_interfaces/deployment_out/`. The
deployment model pickle is
`bazel-bin/example_interfaces/deployment_interface_definitions.pkl`.

`score_ecu_model_artifacts` does not itself produce a shared library. The
separate `cc_score_ecu_model_serializer_library` target compiles its serializer
artifacts into `bazel-bin/example_interfaces/deployment_serializer.so`.

## 3. Design and deployment together

```sh
bazel build --config=someip //example_interfaces:complete //example_interfaces:complete_serializer.so
```

With neither `design_only` nor `depl_only`, the parser processes the FIDL and
FDEPL/CDEPL inputs together. The model pickle is
`bazel-bin/example_interfaces/complete_interface_definitions.pkl`. The
generator writes headers, serializer `.cpp` files and supporting files under
`bazel-bin/example_interfaces/complete_out/`; the separate serializer target
builds `bazel-bin/example_interfaces/complete_serializer.so`.

The interface generator emits datatype headers needed by deployed interfaces;
use the design-only datatype generator when headers for all defined datatypes
are required. The serializer library targets above require SOME/IP to be
enabled, as in the commands' `--config=someip`.
