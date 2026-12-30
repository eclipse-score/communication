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

"""Constants and call helpers for the ETS SOME/IP test suites.

They must agree with apps/ets_mw_com/config.
"""

ETS_SERVICE_ID = 0x0103
ETS_INSTANCE_ID = 0x0091
ETS_MAJOR_VERSION = 2

METHOD_TRIGGER_EVENT_UINT8 = 3  # FIRE-AND-FORGET
METHOD_ECHO_UINT8 = 8  # REQUEST/RESPONSE

EVENTGROUP_UNICAST = 5
EVENT_UINT8 = 0x8001  # TestEventUINT8

CLIENT_ENDPOINT_PORT = 60010
SERVICE_DISCOVERY_TIMEOUT = 15.0

SD_MULTICAST_GROUP = "239.10.10.10"
SD_PORT = 30490


async def trigger(client, method_id: int, payload: bytes) -> None:
    """Send a fire-and-forget method as REQUEST_NO_RETURN. The server sends no RESPONSE.

    The function returns when the datagram is sent.
    If a test needs the result of the trigger, the test must wait for its visible effect.
    """
    client.send_no_return(method_id, payload)
