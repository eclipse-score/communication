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
"""Process wrapper that launches a QEMU VM with ivshmem and boot-retry logic.

Owns an :class:`IvshmemQemu` instance so the VM is launched with an ``ivshmem-plain``
device, and exposes the VM through a small SSH-based target.

The ``start()`` method is self-healing: it waits for stable SSH and restarts the QEMU
process up to ``max_boot_attempts`` times if sshd never comes up.
"""

import logging
import time

from score.itf.packs.ping.ping import ping
from score.itf.packs.ssh.files import Sftp
from score.itf.packs.ssh.session import Ssh

from .ivshmem_qemu import IvshmemQemu

logger = logging.getLogger(__name__)

INTERVM_INTERFACE = "vtnet1"
INTERVM_NETMASK = "255.255.255.0"


def _wait_for_ssh(target, total_timeout: int = 180, interval: int = 1, stable_successes: int = 2):
    """Wait until the VM *stably* serves SSH.

    Early-boot sshd is briefly unstable, so require several consecutive successes to
    avoid the first SSH commands (5 retries) failing in that window.
    """
    deadline = time.monotonic() + total_timeout
    last_error = None
    consecutive = 0
    while time.monotonic() < deadline:
        try:
            with target.ssh(timeout=10, n_retries=1, retry_interval=1) as ssh:
                if ssh.execute_command("echo ready") == 0:
                    consecutive += 1
                    if consecutive >= stable_successes:
                        return
                    time.sleep(interval)
                    continue
            consecutive = 0
        except Exception as ex:  # pylint: disable=broad-except
            last_error = ex
            consecutive = 0
        time.sleep(interval)
    raise TimeoutError(f"VM never became stably reachable via SSH within {total_timeout}s: {last_error}")


class VmTarget:
    """SSH access to one VM, described by its :class:`QemuConfigModel`."""

    def __init__(self, vm_config):
        self._host = vm_config.networks[0].ip_address
        self._port = vm_config.ssh_port
        auth = vm_config.ssh_auth
        self._login = {
            "username": auth.username or "root",
            "password": auth.password or "",
            "pkey_path": auth.pkey_path,
        }

    def ssh(self, timeout=15, port=None, n_retries=5, retry_interval=1):
        """A new SSH connection to the VM."""
        return Ssh(
            target_ip=self._host,
            port=port or self._port,
            timeout=timeout,
            n_retries=n_retries,
            retry_interval=retry_interval,
            **self._login,
        )

    def sftp(self, ssh_connection=None):
        """SFTP over ``ssh_connection``, else over a new connection to the VM."""
        return Sftp(ssh_connection, self._host, self._port, **self._login)

    def ping(self, timeout, wait_ms_precision=None):
        return ping(address=self._host, timeout=timeout, wait_ms_precision=wait_ms_precision)

    def execute(self, command: str):
        """Run ``command`` over SSH; returns ``(exit_code, stdout)`` with -1 when it runs longer than 180 s."""
        with self.ssh(timeout=30) as ssh:
            code, stdout, _ = ssh.execute_command_output(command, timeout=30, max_exec_time=180)
        return code, "".join(stdout).encode()


class DualQemuProcess:
    """A QEMU VM with ivshmem support and self-healing boot.

    Use as a context manager::

        with DualQemuProcess(...) as process:
            target = process.target
            ...
    """

    def __init__(
        self,
        path_to_qemu_image,
        available_ram,
        available_cores,
        vm_config,
        port_forwarding=[],
        ivshmem_path=None,
        ivshmem_size="4M",
        intervm=None,
        vm_index=0,
        max_boot_attempts=3,
        boot_timeout=100,
        intervm_address=None,
    ):
        self._qemu = IvshmemQemu(
            path_to_qemu_image,
            available_ram,
            available_cores,
            network_adapters=[],
            port_forwarding=port_forwarding,
            ivshmem_path=ivshmem_path,
            ivshmem_size=ivshmem_size,
            intervm=intervm,
            vm_index=vm_index,
        )
        self._vm_config = vm_config
        self._vm_index = vm_index
        self._max_boot_attempts = max_boot_attempts
        self._boot_timeout = boot_timeout
        self._intervm_address = intervm_address
        self._process = None
        self._target = None

    @property
    def console(self):
        """The VM's serial console (available after ``start()``)."""
        return self._process.console if self._process is not None else None

    def stop(self):
        self._qemu.stop()

    def restart(self):
        self.stop()
        return self.start()

    def __enter__(self):
        return self.start()

    def __exit__(self, exc_type, exc_val, exc_tb):
        self.stop()

    def start(self):
        """Boot the VM, retrying up to ``max_boot_attempts`` times if sshd never serves."""
        last_error = None
        for attempt in range(1, self._max_boot_attempts + 1):
            self._process = self._qemu.start()
            try:
                self._target = VmTarget(self._vm_config)
                self._wait_for_console()
                if self._intervm_address:
                    logger.info("VM %d booted; using serial console for test control", self._vm_index)
                else:
                    _wait_for_ssh(self._target, total_timeout=self._boot_timeout)
                return self
            except Exception as ex:  # pylint: disable=broad-except
                last_error = ex
                logger.warning(
                    "VM boot attempt %d/%d did not reach a usable state (%s); restarting",
                    attempt,
                    self._max_boot_attempts,
                    ex,
                )
                try:
                    self.stop()
                except Exception:  # pylint: disable=broad-except
                    logger.exception("Failed to stop the wedged QEMU before retrying")
        raise RuntimeError(
            f"VM never booted into a usable state after {self._max_boot_attempts} attempts: {last_error}"
        )

    def _wait_for_console(self, timeout_s=90):
        """Wait until the QNX shell on the serial console responds."""
        deadline = time.monotonic() + timeout_s
        last_error = None
        while time.monotonic() < deadline:
            try:
                code, _ = self.console.run_sh_cmd_output("echo console-ready", timeout=5)
                if code == 0:
                    return
                last_error = RuntimeError(f"rc={code}")
            except Exception as error:  # pylint: disable=broad-except
                last_error = error
            time.sleep(1)
        raise RuntimeError(f"VM console never responded within {timeout_s}s: {last_error}")

    def configure_intervm_nic(self, timeout_s=90):
        """Configure the test-only inter-VM NIC through the independent console."""
        if not self._intervm_address:
            return

        deadline = time.monotonic() + timeout_s
        last_error = None
        while time.monotonic() < deadline:
            try:
                ready_code, _ = self.console.run_sh_cmd_output("echo console-ready", timeout=15)
                if ready_code != 0:
                    raise RuntimeError(f"console not ready (rc={ready_code})")
                command = (
                    f"if_up -p {INTERVM_INTERFACE} ; "
                    f"ifconfig {INTERVM_INTERFACE} {self._intervm_address} "
                    f"netmask {INTERVM_NETMASK} up ; "
                    f"ifconfig {INTERVM_INTERFACE}"
                )
                exit_code, readback = self.console.run_sh_cmd_output(command, timeout=60)
                if exit_code == 0 and self._intervm_address in readback:
                    logger.info("VM configured %s as %s", INTERVM_INTERFACE, self._intervm_address)
                    return
                last_error = RuntimeError(f"rc={exit_code}, ifconfig said:\n{readback}")
            except Exception as error:  # pylint: disable=broad-except
                last_error = error
            time.sleep(2)
        raise RuntimeError(
            f"Could not configure {INTERVM_INTERFACE} as {self._intervm_address} within {timeout_s}s: {last_error}"
        )

    def ensure_responsive(self, timeout: int = 30, stable_successes: int = 2):
        """Re-verify the VM is still reachable; restart in place if not."""
        try:
            _wait_for_ssh(self._target, total_timeout=timeout, stable_successes=stable_successes)
        except Exception as ex:  # pylint: disable=broad-except
            logger.warning("VM went unresponsive (%s); restarting", ex)
            self.restart()

    @property
    def target(self):
        """The ``VmTarget`` for this VM (available after ``start()``)."""
        return self._target
