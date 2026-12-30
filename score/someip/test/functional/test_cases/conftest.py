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

"""Fixtures of the SOME/IP functional tests.

The ``target`` fixture of the ITF plugin starts the docker container or the QNX QEMU guest.
The tests run on the host and reach the service in the target over the network.
"""

from __future__ import annotations

import asyncio
import json
import types

import pytest
import pytest_asyncio
from someip_itf.dut import ets_stack
from someip_itf.ets.client import ScapySomeipClient
from someip_itf.ets.constants import EVENTGROUP_UNICAST, SERVICE_DISCOVERY_TIMEOUT


@pytest.fixture(scope="session")
def network(target, request):
    """The addresses of the target (``host_ip``) and of the tester (``tester_ip``), and whether the target is QNX."""
    qemu_config = request.config.getoption("--qemu-config", None)
    if qemu_config is None:
        return types.SimpleNamespace(host_ip=target.get_ip(), tester_ip=target.get_gateway(), is_qnx=False)
    with open(qemu_config, encoding="utf-8") as config:
        link = json.load(config)["networks"][0]
    return types.SimpleNamespace(host_ip=link["ip_address"], tester_ip=link["gateway"], is_qnx=True)


@pytest.fixture(scope="session")
def ets_dut(target, network):
    """The target, with the SOME/IP daemons and the ETS app in operation in it."""
    with ets_stack(target, network.host_ip, network.is_qnx):
        yield target


@pytest.fixture(scope="class")
def ets_eventgroup():
    """The descriptor of the ETS unicast eventgroup."""
    return types.SimpleNamespace(id=EVENTGROUP_UNICAST)


@pytest_asyncio.fixture(scope="class", loop_scope="class")
async def ets_client(ets_dut, network):
    """A SOME/IP client that finds the service with SD Find and Offer."""
    client = ScapySomeipClient(network.tester_ip)
    try:
        await client.discover_endpoint(SERVICE_DISCOVERY_TIMEOUT)
        client.start(asyncio.get_running_loop())
        yield client
    finally:
        client.close()
