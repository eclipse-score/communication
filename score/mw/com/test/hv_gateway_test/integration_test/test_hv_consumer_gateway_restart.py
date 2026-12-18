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
"""Integration test verifying the mw::com hypervisor gateway recovers after a
consumer-side gateway restart.

This test reuses the same setup as test_hv_gateway.py, with the main difference that
the receiver gateway (consumer_gateway) is stopped and restarted during the test.

Sequence:
  1. Start provider, consumer and both gateways and confirm that the regular communication works between VMs.
  2. Stop consumer_gateway (graceful SIGTERM).
  3. Start a fresh consumer_gateway process and confirm consumer_app, which did not restart, keeps receiving new samples.

This exercises the receiver gateway's ProvideService path recreating the
forwarding skeleton from scratch on restart, while the sender side (whose
service never went away) never re-announces on its own.
"""

from hv_gateway_helpers import (
    RESTART_POLL_INTERVAL_SECONDS,
    RESTART_TIMEOUT_SECONDS,
    SENTINEL_POLL_INTERVAL_SECONDS,
    SENTINEL_TIMEOUT_SECONDS,
    SUCCESS_SENTINEL,
    consumer_app,
    consumer_gateway,
    count_received_samples,
    provider_app,
    provider_gateway,
    wait_for_additional_samples,
    wait_for_sentinel,
)


def test_hv_consumer_gateway_restart(target_a, target_b):
    """Consumer's gateway (VM-A) restarts mid-test; consumer (VM-A) must keep receiving afterwards."""
    with provider_app(target_b, "mw_com_config.json"):
        with provider_gateway(target_b, "mw_com_config_sender.json", "mw_com_gateway_config_sender.json"):
            with consumer_app(target_a, "mw_com_config.json") as consumer:
                # Phase 1: confirm the communication works before restarting the consumer
                with consumer_gateway(target_a, "mw_com_config_receiver.json", "mw_com_gateway_config_receiver.json"):
                    wait_for_sentinel(
                        target_a,
                        SUCCESS_SENTINEL,
                        SENTINEL_TIMEOUT_SECONDS,
                        SENTINEL_POLL_INTERVAL_SECONDS,
                    )
                    baseline_count = count_received_samples(consumer)
                # consumer_gateway stops here

                # Phase 2: restart consumer_gateway and confirm consumer_app keeps receiving.
                with consumer_gateway(target_a, "mw_com_config_receiver.json", "mw_com_gateway_config_receiver.json"):
                    wait_for_additional_samples(
                        consumer,
                        baseline_count,
                        RESTART_TIMEOUT_SECONDS,
                        RESTART_POLL_INTERVAL_SECONDS,
                        "consumer_gateway",
                    )
