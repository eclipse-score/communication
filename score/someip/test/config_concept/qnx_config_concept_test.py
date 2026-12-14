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

"""Configuration concept: applications with SOME/IP LoLa configurations derived from the ECU model."""

import pytest


@pytest.fixture(scope="session")
def loaded_module(target_init):
    target = target_init
    exit_code, output = target.execute("mount -T io-sock /opt/someip_routing/bin/mods-someip-routing.so")
    assert exit_code == 0, output.decode(errors="replace")
    return target


def test_apps_exchange_someip_events(loaded_module, record_property):
    record_property("given", "App1 (SOME/IP only) and App2 (IPC and SOME/IP) with their SOME/IP LoLa configurations")
    record_property("when", "App1 sends event_A and the remote ECU sends event_B through the routing module")
    record_property("then", "the remote ECU receives event_A and both applications receive event_B")
    exit_code, output = loaded_module.execute("timeout -s TERM 40 /opt/someip_routing/bin/sd_stand_in")
    if exit_code != 0:
        _, log = loaded_module.execute("slog2info | tail -60")
        output += log
    assert exit_code == 0, output.decode(errors="replace")
