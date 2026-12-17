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

"""Runs the SOME/IP daemons and the ETS app on the target."""

from __future__ import annotations

import contextlib
import os
import tempfile
import time

_ROUTING_ROOT = "/opt/someip_routing"
_APP_ROOT = "/opt/ets_mw_com"

_SD_CONFIG_TEMPLATE = f"{_APP_ROOT}/etc/sd_daemon_config.json"
_SD_CONFIG = "/tmp/ets_sd_daemon_config.json"
_PLACEHOLDER_IP = "160.48.201.101"
"""The unicast address in the config file. The daemon starts only with an address of a local interface."""

_OFFERED = "ets_mw_com: offered"
# The first text is the fatal log of mw::com, which rejects a configuration with a SOME/IP service instance.
_CANNOT_OFFER = (
    "Service instance refers to an not yet supported binding",
    "ets_mw_com: skeleton not created",
    "ets_mw_com: offer failed",
)


class EtsNotOffered(Exception):
    """The ETS app reported that the mw::com SOME/IP binding cannot create or offer its service."""


def _wait_for_output(process, name: str, texts: tuple[str, ...], timeout: float = 15.0) -> str:
    """Return the first of *texts* in the output of *process*. Raise RuntimeError if it ends or is silent."""
    deadline = time.monotonic() + timeout
    while True:
        running = process.is_running()
        if not running:
            process.wait()  # the output is complete only after this call
        output = process.get_output()
        for text in texts:
            if text in output:
                return text
        if not running or time.monotonic() > deadline:
            state = "is running" if running else f"ended with exit code {process.get_exit_code()}"
            raise RuntimeError(f"{name} {state} and did not print any of {texts}:\n{output}")
        time.sleep(0.1)


def _provision_sd_config(target, host_ip: str) -> None:
    exit_code, output = target.execute(f"cat {_SD_CONFIG_TEMPLATE}")
    text = output.decode()
    assert exit_code == 0 and _PLACEHOLDER_IP in text, f"{_SD_CONFIG_TEMPLATE} is not usable: {text}"
    with tempfile.TemporaryDirectory() as tmp:
        local = os.path.join(tmp, "config.json")
        with open(local, "w", encoding="utf-8") as config:
            config.write(text.replace(_PLACEHOLDER_IP, host_ip))
        target.upload(local, _SD_CONFIG)


def _run(target, binary: str, **kwargs):
    """Run *binary* in the background. ITF signals the PID of its shell on QEMU, so ``exec`` replaces that shell."""
    return target.wrap_exec(f"exec {binary}", **kwargs)


@contextlib.contextmanager
def _routing_module(target, is_qnx: bool):
    """Run the routing module: a process on Linux, a module of the io-sock process on QNX."""
    if is_qnx:
        exit_code, output = target.execute(f"mount -T io-sock {_ROUTING_ROOT}/bin/mods-someip-routing.so")
        assert exit_code == 0, output.decode(errors="replace")
        yield
    else:
        with _run(target, f"{_ROUTING_ROOT}/bin/linux_routing_module", enforce_clean_shutdown=True):
            yield


@contextlib.contextmanager
def ets_stack(target, host_ip: str, is_qnx: bool):
    """Run the routing module, the SD daemon and the ETS app on *target*, and yield when the service is offered.

    :raises EtsNotOffered: the daemons are in operation, but the binding cannot offer the service.
    """
    _provision_sd_config(target, host_ip)
    with (
        _routing_module(target, is_qnx),
        _run(
            target, f"{_APP_ROOT}/bin/someip_sd_daemon", args=[_SD_CONFIG], cwd=_APP_ROOT, enforce_clean_shutdown=True
        ) as daemon,
    ):
        _wait_for_output(daemon, "someip_sd_daemon", ("someip_sd_daemon running",))
        with _run(target, f"{_APP_ROOT}/bin/ets_mw_com", cwd=_APP_ROOT) as app:
            message = _wait_for_output(app, "ets_mw_com", (_OFFERED, *_CANNOT_OFFER))
            if message != _OFFERED:
                assert daemon.is_running(), f"someip_sd_daemon ended:\n{daemon.get_output()}"
                # The app ends with an error code or SIGABRT. wrap_exec must not replace EtsNotOffered with its own error.
                app.expected_exit_code = app.wait()
                raise EtsNotOffered(app.get_output())
            yield
