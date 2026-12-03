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

"""Integration test for close-on-exec on the file descriptors of the mw::com runtime.

See https://github.com/eclipse-score/communication/issues/1064.
"""

import pytest

SCENARIOS = ["service_offered", "proxy_subscribed", "service_offered_again"]


def close_on_exec(target, scenario):
    args = ["etc/mw_com_config.json", scenario]
    return target.wrap_exec(
        "bin/close_on_exec_test",
        args,
        cwd="/opt/CloseOnExecTestApp",
        wait_on_exit=True,
        wait_timeout=30,
    )


@pytest.mark.parametrize("scenario", SCENARIOS)
def test_close_on_exec(target, scenario):
    """Check that no file descriptor opened by the mw::com runtime is inherited by a child process.

    The application runs the scenario, checks FD_CLOEXEC on every descriptor opened by the runtime, starts a child with
    fork() + execve() and fails with a non-zero exit code if the child inherited any of them.
    """
    with close_on_exec(target, scenario):
        pass
