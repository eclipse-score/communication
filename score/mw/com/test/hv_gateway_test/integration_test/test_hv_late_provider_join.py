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
"""Integration test verifying the mw::com hypervisor gateway discovers a provider
that is started after the consumer side has already started searching for it.

The test order is as follows:

  1. Start consumer_app + consumer_gateway (VM-A) first.
  2. Only then start provider_app + provider_gateway (VM-B), after a short delay.
  3. Confirm the usual end-to-end communication still succeeds.

This proves a late-joining provider is still discovered through the gateway.
"""

import time

from hv_gateway_helpers import (
    SENTINEL_POLL_INTERVAL_SECONDS,
    SENTINEL_TIMEOUT_SECONDS,
    SUCCESS_SENTINEL,
    consumer_app,
    consumer_gateway,
    provider_app,
    provider_gateway,
    wait_for_sentinel,
)

LATE_JOIN_DELAY_SECONDS = 3


def test_hv_late_provider_join(target_a, target_b):
    """Consumer (VM-A) starts first and is left running alone; provider (VM-B) joins late."""
    with consumer_app(target_a, "mw_com_config.json"):
        with consumer_gateway(target_a, "mw_com_config_receiver.json", "mw_com_gateway_config_receiver.json"):
            # The service is not yet offered and will be discovered only after the provider side is started
            time.sleep(LATE_JOIN_DELAY_SECONDS)

            with provider_app(target_b, "mw_com_config.json"):
                with provider_gateway(target_b, "mw_com_config_sender.json", "mw_com_gateway_config_sender.json"):
                    wait_for_sentinel(
                        target_a,
                        SUCCESS_SENTINEL,
                        SENTINEL_TIMEOUT_SECONDS,
                        SENTINEL_POLL_INTERVAL_SECONDS,
                    )
