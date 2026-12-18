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
"""Bidirectional integration test for the mw::com hypervisor gateway with an
ASIL-B-declared service instance.

Identical topology/flow to test_hv_gateway.py, but every participant (provider_app,
both gateways, consumer_app) declares "asil-level": "B" for the instance instead of
"QM". ASIL-B is a superset of QM (the QM control channel always exists too; an
ASIL-B instance additionally gets its own control channel sharing the same data
channel, see SkeletonMemoryManager::CreateSharedMemory), so this specifically
exercises the gateway's additional ASIL-B control-channel forwarding path
(ResolveInterVmShmPaths / GetInterVmShmSizes / PreCreateInterVmSharedMemory) that
test_hv_gateway.py's plain QM instance never touches.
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


def test_hv_gateway_asil_b(target_a, target_b):
    """Smoke test with an ASIL-B declared instance: provider (VM-B) -> sender gateway ->
    receiver gateway -> consumer (VM-A)."""
    with provider_app(target_b, "mw_com_config_asil_b.json"):
        with provider_gateway(target_b, "mw_com_config_sender_asil_b.json", "mw_com_gateway_config_sender.json"):
            with consumer_app(target_a, "mw_com_config_asil_b.json"):
                with consumer_gateway(
                    target_a, "mw_com_config_receiver_asil_b.json", "mw_com_gateway_config_receiver.json"
                ):
                    wait_for_sentinel(
                        target_a,
                        SUCCESS_SENTINEL,
                        SENTINEL_TIMEOUT_SECONDS,
                        SENTINEL_POLL_INTERVAL_SECONDS,
                    )
