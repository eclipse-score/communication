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
"""Bidirectional integration test for the mw::com hypervisor gateway.

Runs 4 real processes across 2 QNX QEMU VMs, communicating through the
ivshmem-backed gateway transport:
  - VM-B (target_b): provider_app (skeleton) + gateway in "sender" mode
  - VM-A (target_a): consumer_app (proxy) + gateway in "receiver" mode

The provider_app publishes samples; the sender gateway forwards them over
ivshmem to the receiver gateway on VM-A, which republishes them locally for
consumer_app to pick up. consumer_app touches a sentinel file once it has
received enough samples, which this test polls for as proof that the full
publish -> sender-gateway -> receiver-gateway -> subscribe chain works.
"""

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


def test_hv_gateway(target_a, target_b):
    """Smoke test: provider (VM-B) -> sender gateway -> receiver gateway -> consumer (VM-A)."""
    with provider_app(target_b, "mw_com_config.json"):
        with provider_gateway(target_b, "mw_com_config_sender.json", "mw_com_gateway_config_sender.json"):
            with consumer_app(target_a, "mw_com_config.json"):
                with consumer_gateway(target_a, "mw_com_config_receiver.json", "mw_com_gateway_config_receiver.json"):
                    wait_for_sentinel(
                        target_a,
                        SUCCESS_SENTINEL,
                        SENTINEL_TIMEOUT_SECONDS,
                        SENTINEL_POLL_INTERVAL_SECONDS,
                    )
