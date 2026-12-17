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

"""Service availability tests for the ETS SOME/IP service.

Service under test (EnhancedTestabilityServiceLow2):
  Service ID    : 0x0103 (259)
  Instance ID   : 0x0091 (145)
  Major version : 2

The tests are strict expected failures until mw::com can offer the service, see README.md.
"""

from __future__ import annotations

import pytest
from someip_itf.dut import EtsNotOffered
from someip_itf.ets.constants import ETS_INSTANCE_ID, ETS_SERVICE_ID

pytestmark = [
    pytest.mark.asyncio(loop_scope="class"),
    pytest.mark.xfail(
        raises=EtsNotOffered, strict=True, reason="mw::com does not support SOME/IP service instances yet"
    ),
]


class TestEtsServiceAvailability:
    async def test_service_is_discoverable(self, ets_client):
        assert await ets_client.is_available(), (
            f"ETS service 0x{ETS_SERVICE_ID:04x}/0x{ETS_INSTANCE_ID:04x} not available"
        )
