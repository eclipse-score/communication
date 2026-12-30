<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Communication Middleware (mw::com)

## Overview

`LoLa`/`mw::com`: A high-level, service-oriented communication middleware for local interprocess / intraprocess communication.

## General introduction

`mw::com` and `LoLa` are have slightly different meanings. The former refers to the binding independent public API which is used by applications. It is 
also the namespace (`mw::com` = middleware communication). The latter refers to the specific shared memory binding (`LoLa` = Low Latency).

Low latency in our `mw::com` implementation is realized by basing our underlying `technical binding` on zero-copy
shared-memory based communication.
`mw::com` defines a user-level API and its behavior. **How** this public API is realized within its lower layers
(`technical binding`) is independent of the API itself.
Thus, `mw::com` can support several different `technical binding`s (e.g. one for local and one for network communication).

## Feature flags

Optional features are hidden behind Bazel feature flags defined in [flags/BUILD](https://github.com/eclipse-score/communication/blob/main/score/mw/com/flags/BUILD). Each flag is a
`bool_flag` that defaults to `False` and has a corresponding `--config=<name>` in the repository's `.bazelrc`.
`--config=activate_all_experimental_features` enables all of them at once. The CI tests the defaults and this config,
see [CI.md](https://github.com/eclipse-score/communication/blob/main/CI.md#feature-flags).

| Feature                   | Flag                                                                 | Config                 | Preprocessor define                              |
|---------------------------|----------------------------------------------------------------------|------------------------|--------------------------------------------------|
| FlatBuffers configuration | `//score/mw/com/flags:experimental_enable_flatbuffers_configuration` | `--config=flatbuffers` | `SCORE_MW_COM_FLATBUFFERS_CONFIGURATION_ENABLED` |
| SOME/IP binding           | `//score/mw/com/flags:experimental_enable_someip_binding`            | `--config=someip`      | `SCORE_MW_COM_SOMEIP_BINDING_ENABLED`            |
| E2E protection            | `//score/mw/com/flags:experimental_enable_e2e_protection`            | `--config=e2e`         | `SCORE_MW_COM_E2E_PROTECTION_ENABLED`            |

The preprocessor define is set by the `cc_library` `//score/mw/com/flags:<name>_feature`. Every target containing
`#if defined(<define>)` must depend on it, so that all translation units agree on the define. Targets which are only
meaningful with a feature use `target_compatible_with = <NAME>_ENABLED_ONLY`, and dependencies on such targets are added
with `if_<name>_enabled([...])`, both from [flags/flags.bzl](https://github.com/eclipse-score/communication/blob/main/score/mw/com/flags/flags.bzl).

What a flag gates, and what happens if it is disabled:

- **FlatBuffers configuration:** gates parsing of `.bfbs`/`.bin` configuration files, the generated FlatBuffers schema
  code and its tests. If disabled, no FlatBuffers dependency is linked and passing a `.bfbs`/`.bin` configuration file
  terminates the application with a fatal log message.
- **SOME/IP binding:** gates the SOME/IP configuration types, the SOME/IP binding variants in the plumbing and the
  SOME/IP targets and their tests. If disabled, none of this is compiled and a configuration containing a SOME/IP
  binding terminates the application with a fatal log message.
- **E2E protection:** gates `SamplePtr::GetE2EResult()` and the public E2E types, the E2E event deployments and the E2E
  targets and their tests. If disabled, none of this is compiled and a configuration containing an `e2e` section of an
  event terminates the application with a fatal log message.

Details on the FlatBuffers configuration can be found in [impl/configuration/SCHEMA_UPDATE.md](https://github.com/eclipse-score/communication/blob/main/score/mw/com/impl/configuration/SCHEMA_UPDATE.md#build-flag).

### Public API surface

The public API is only guaranteed to be stable without experimental features, and a feature flag can change it.
Therefore `//score/mw/com:api_surface_test` checks the public API against [api_surface.lock.json](https://github.com/eclipse-score/communication/blob/main/score/mw/com/api_surface.lock.json)
only in the default configuration, where no experimental feature is enabled. It is skipped if any feature flag is set,
so the CI runs it only for the defaults, not for `--config=activate_all_experimental_features`. The API of experimental
features is not checked and may change at any time. Regenerate the lock file in the default configuration with
`bazel run //score/mw/com:api_surface_test.update`.

## Documentation for users

If you are an adaptive application developer, and you want to use `mw::com` to do local
interprocess communication, you will find the user documentation here: LINK TODO.

Documentation of `mw::com`s public API with usage examples can be found in [doc/user_facing_API_examples.md](https://github.com/eclipse-score/communication/blob/main/score/mw/com/doc/user_facing_API_examples.md).
If you want to see an example app, which uses LoLa to establish shared-memory communication between a service and a
client you can take a look at our macro benchmark app which resides in [performance_benchmarks/macro_benchmark](https://github.com/eclipse-score/communication/tree/main/score/mw/com/performance_benchmarks/macro_benchmark).

