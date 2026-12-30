<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# SOME/IP Routing Module Integration

This package builds the QNX routing module, a routing probe, and their runtime configuration as `routing_test_archive`.

## Build

Build the ARM64 QNX archive with:

```sh
bazel build --config=qnx_arm64 \
  --//score/someip/flags:experimental_enable_someip_daemon \
  //score/someip/test:routing_test_archive
```

The archive is written to `bazel-bin/score/someip/test/routing_test_archive.tar`.
Use `--strip=never --copt=-g` when building an archive for core-dump analysis.

## Downstream Packaging

Downstream modules can build the components from source and package them with their own rules:

- `//score/someip/routing_module:platform_routing_module` provides the routing module.
- `//score/someip/test/probe:routing_probe` provides the probe.
- `//score/someip/test/probe:routing_config` provides `mw_com_config.json` and `logging.json` for the probe.

The `probe` package loads only non-dev dependencies, unlike this package.
Set `--@score_communication//score/someip/flags:experimental_enable_someip_daemon` when building the routing module.

## QNX SDK Configuration

The QNX routing module uses the target directory of the QNX SDP for its io-sock kernel headers.
Standalone builds select the SDK matching the target architecture by default.
Downstream builds can override this with a label that provides one directory artifact containing `usr/include/devs`:

```sh
--@score_communication//score/someip/flags:qnx_sdp_target=//path/to:qnx_sdp_target
```

The SDK must match the target architecture and the QNX toolchain used for the build.

## Target Requirements

The target must provide a QNX version and architecture compatible with the module build, and an `io-sock` module loader that supports the module ABI.
The module package includes `mw_com_config.json` entries for the services and events used by the probe, plus the logging configuration.
The target must provide the configured `mw::com` binding, LoLa service resources, and UDP networking.
The security policy must allow the `io-sock` process to attach the routing control endpoint and dynamically named LoLa service endpoints.
Keep the package layout as `<install-root>/bin/` and sibling `<install-root>/etc/` directories.
On QNX, the module and probe discover their loaded paths and locate the configuration files relative to `bin/`, so the install root can vary without source changes.
`/opt/someip_routing` is the fallback used when loaded-path discovery is unavailable.

## Run

The QNX QEMU startup test mounts the module and runs the probe:

```sh
bazel test --config=qnx_x86_64 \
  --//score/someip/flags:experimental_enable_someip_daemon \
  //score/someip/test:qnx_startup_test
```

On a target, set the install root to the package location, then load the module and run the probe once:

```sh
ROUTING_INSTALL_ROOT=/opt/someip_routing
mount -T io-sock "$ROUTING_INSTALL_ROOT/bin/mods-someip-routing.so"
"$ROUTING_INSTALL_ROOT/bin/routing_probe"
```

# SD Daemon Component Integration

`sd_daemon_tester` runs the SD daemon and plays both of its `score::message_passing` peers: local clients via the SD control protocol and the routing module via the routing control protocol.
Neither the routing module nor a remote SOME/IP-SD node is involved, so the same scenarios in `sd_daemon_component_test.py` run on Linux and QNX:

```sh
bazel test --config=someip //score/someip/test:linux_sd_daemon_component_test
bazel test --config=someip --config=qnx_x86_64 //score/someip/test:qnx_sd_daemon_component_test
```
