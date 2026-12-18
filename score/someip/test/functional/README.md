<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# SOME/IP functional tests

The suites in `test_cases` test an application that uses the `score::mw::com` SOME/IP binding. The tester runs on the
host and sends real SOME/IP and SOME/IP-SD messages over UDP. The target is a Linux docker container or a QNX x86_64 QEMU
guest. In the target, these run:

- the SOME/IP routing module and `someip_sd_daemon`
- `ets_mw_com`, which offers a part of the Enhanced Testability Service (ETS)

| Suite | Checks |
|-------|--------|
| `test_ets_availability.py` | Service discovery of the ETS service |
| `test_ets_echo.py` | Method calls that echo their arguments |
| `test_ets_events.py` | Event subscription and notification |

Each suite is a Bazel target `<platform>_ets_<suite>` with its own target and stack. `linux_ets` and `qnx_ets` run all
suites of a platform.

## The tests are expected failures

`mw::com` does not accept a SOME/IP service instance in its configuration yet, and the SOME/IP binding has no transport.
So `ets_mw_com` cannot offer its service, and **a green run does not show that SOME/IP works**. It shows that the target
starts, that the routing module and the SD daemon run in it, and that the application stops for this known reason.

The marker is `xfail(raises=EtsNotOffered, strict=True)`. All other problems fail the suite. When `ets_mw_com` offers its
service and a test passes, the suite also fails: remove the marker from that suite then.

## Run the tests

Linux:

```bash
bazel test --config=someip //score/someip/test/functional:linux_ets
```

QNX needs KVM and the host device `tap0`, because the default QEMU network carries no multicast. The QNX targets are
`manual` for that reason.

```bash
bazel run //quality/integration_testing/environments/qnx8_qemu:setup_tap  # uses sudo
bazel test --config=qnx --config=someip //score/someip/test/functional:qnx_ets
```
