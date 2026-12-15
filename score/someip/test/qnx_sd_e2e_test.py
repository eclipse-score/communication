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

"""End-to-end SOME/IP service discovery with mw::com on top of the QNX io-sock routing module and the SD daemon."""

import time

import pytest

from score.someip.test.sd_e2e_scenarios import SD_DAEMON, SD_DAEMON_CONFIG
from score.someip.test.sd_e2e_scenarios import test_local_offer as test_local_offer
from score.someip.test.sd_e2e_scenarios import test_local_provider_crash as test_local_provider_crash
from score.someip.test.sd_e2e_scenarios import test_remote_offer_then_search as test_remote_offer_then_search
from score.someip.test.sd_e2e_scenarios import test_remote_offer_ttl_expiry as test_remote_offer_ttl_expiry
from score.someip.test.sd_e2e_scenarios import test_search_then_remote_offer as test_search_then_remote_offer

ROUTING_MODULE = "/opt/someip_routing/bin/mods-someip-routing.so"
# The remote SOME/IP-SD node played by the test application, see sd_e2e_app.cpp. Unlike Linux, io-sock only accepts
# loopback addresses that are configured on lo0.
REMOTE_NODE_IP = "127.0.0.2"


@pytest.fixture(scope="session")
def loaded_module(target_init):
    target = target_init
    exit_code, output = target.execute(f"mount -T io-sock {ROUTING_MODULE}")
    assert exit_code == 0, output.decode(errors="replace")
    exit_code, output = target.execute(f"ifconfig lo0 inet {REMOTE_NODE_IP} netmask 255.255.255.255 alias")
    assert exit_code == 0, output.decode(errors="replace")
    return target


@pytest.fixture
def sd_daemon(loaded_module):
    """Run the SD daemon, which controls the routing module loaded into io-sock."""
    with loaded_module.wrap_exec(SD_DAEMON, args=[SD_DAEMON_CONFIG], enforce_clean_shutdown=True) as daemon:
        yield loaded_module, daemon
        # The QNX target only signals the shell that wraps the SD daemon, so the SD daemon is terminated directly to
        # check its graceful shutdown.
        loaded_module.execute("slay -f -s TERM someip_sd_daemon")
        deadline = time.monotonic() + 10
        while daemon.is_running() and time.monotonic() < deadline:
            time.sleep(0.1)
