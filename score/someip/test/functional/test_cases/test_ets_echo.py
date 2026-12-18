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

"""Data type echo tests for the ETS SOME/IP service.

Each test sends a value to an ETS echo method and makes sure that the response holds the same value.

The tests are strict expected failures until mw::com can offer the service, see README.md.
"""

from __future__ import annotations

import asyncio

import pytest
from someip_itf.codec import MessageType, ReturnCode
from someip_itf.dut import EtsNotOffered
from someip_itf.ets.constants import METHOD_ECHO_UINT8

pytestmark = [
    pytest.mark.asyncio(loop_scope="class"),
    pytest.mark.xfail(
        raises=EtsNotOffered, strict=True, reason="mw::com does not support SOME/IP service instances yet"
    ),
]


class TestEtsEcho:
    async def test_echo_uint8_method_call(self, ets_client):
        result = await asyncio.wait_for(
            ets_client.call_method(METHOD_ECHO_UINT8, b"\x2a"),
            timeout=10.0,
        )
        assert result.message_type == MessageType.RESPONSE
        assert result.return_code == ReturnCode.E_OK
        assert result.payload[:1] == b"\x2a", f"Expected echo payload 0x2a, got {result.payload[:1].hex()}"
