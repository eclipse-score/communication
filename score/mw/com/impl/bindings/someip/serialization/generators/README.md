# ECU Model SOME/IP C++ Serializer Generator

The generator produces C++ serializers for supported SOME/IP deployments in an ECU-model registry.
The generated artifacts can be compiled into a serializer shared library for use by Communication.

## Input And Output

Inputs can come from Franca files or Protobuf descriptor targets.
The generated artifacts include datatype and serializer headers, C++ serializer sources, and supporting layout and export files.
Serializer generation produces headers for datatypes required by deployed interfaces.
Design-only generation produces headers for all supported datatypes in the input model without generating serializers.

```text
Franca / Protobuf inputs -> ECU model -> C++ artifacts -> serializer shared library
```

## Prerequisites

Use a Communication version containing this package and compatible Baselibs and ECU-model dependencies.
Generation requires a Linux build host with a Python 3.12 toolchain.
Serializer library targets require SOME/IP support to be enabled; the commands below use `--config=someip`.

## Bazel Usage

Use `score_someip_cpp_artifacts_gen` to generate artifacts and `score_someip_cpp_serializer_library` to compile them into a `.so`.
See [generator.bzl](./generator.bzl) for additional macro arguments.

## Examples: Franca Inputs

The examples below use a Bazel package `//example_interfaces` containing:

- `my_interface_def.fidl`: datatype and interface definitions.
- `my_interface_depl.cdepl`: SOME/IP deployment definitions, including an import of `my_interface_def.fidl`.

### 1. Complete File Inputs

This example generates and compiles serializers directly from design and deployment files.

```starlark
load("//score/mw/com/impl/bindings/someip/serialization/generators:generator.bzl", "score_someip_cpp_artifacts_gen", "score_someip_cpp_serializer_library")

score_someip_cpp_artifacts_gen(
    name = "complete",
    franca_srcs = [
        "my_interface_def.fidl",
        "my_interface_depl.cdepl",
    ],
)

score_someip_cpp_serializer_library(
    name = "complete_serializer.so",
    artifacts = ":complete",
)
```

```sh
bazel build --config=someip //example_interfaces:complete //example_interfaces:complete_serializer.so
```

Generated headers, serializer sources, and supporting files are written under `bazel-bin/example_interfaces/complete_out/`.

### 2. Design Only

This example generates datatype headers from design files without deployment information.

```starlark
score_someip_cpp_artifacts_gen(
    name = "design",
    franca_srcs = ["my_interface_def.fidl"],
    interface_design_only = True,
)
```

```sh
bazel build --config=someip //example_interfaces:design
```

Datatype headers are written under `bazel-bin/example_interfaces/design_out/`.
The design-only build also produces a design model pickle for use as input to deployment-only generation.

> [!NOTE]
> For design-only parsing, arrays must have a maximum size in FIDL.
> Enum backing types are inferred from their values, including inherited values.
> If a header-only C++ library is needed, use Baselibs' `score_cpp_datatype_library` to expose the generated headers.

### 3. Deployment Only

This example generates and compiles serializers from deployment files and an existing design model pickle.

```starlark
score_someip_cpp_artifacts_gen(
    name = "deployment",
    franca_srcs = ["my_interface_depl.cdepl"],
    interface_depl_only = True,
    model_pickles = [":design_interface_definitions"],  # Design model from Example 2.
)

score_someip_cpp_serializer_library(
    name = "deployment_serializer.so",
    artifacts = ":deployment",
)
```

```sh
bazel build --config=someip //example_interfaces:deployment //example_interfaces:deployment_serializer.so
```

Generated headers, serializer sources, and supporting files are written under `bazel-bin/example_interfaces/deployment_out/`.

> [!NOTE]
> Deployment-only parsing reuses the design model pickle without reparsing FIDL files.
> The design model pickle supplied through `model_pickles` must be trusted and contain the up-to-date FIDL design required by the deployment files.
