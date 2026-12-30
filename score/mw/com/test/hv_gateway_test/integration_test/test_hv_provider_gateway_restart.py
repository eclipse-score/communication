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
provider-side gateway restart.

This test reuses the same setup as test_hv_gateway.py, with the main difference that
the provider gateway (provider_gateway) is stopped and restarted during the test.

Sequence:
  1. Start provider, consumer and both gateways and confirm that the regular communication works between VMs.
  2. Stop provider_gateway (graceful SIGTERM).
  3. Start a fresh provider_gateway process and confirm consumer_app, which never retarted, keeps receiving new samples.

This exercises the sender gateway's re-discovery of the still-running
provider_app (StartFindService firing again for the new GenericProxy) and the
receiver gateway's ProvideService "Reusing existing skeleton" path on the
destination side.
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


def test_hv_provider_gateway_restart(target_a, target_b):
    """Provider's gateway (VM-B) restarts mid-test; consumer (VM-A) must keep receiving afterwards."""
    with provider_app(target_b, "mw_com_config.json"):
        with consumer_app(target_a, "mw_com_config.json") as consumer:
            with consumer_gateway(target_a, "mw_com_config_receiver.json", "mw_com_gateway_config_receiver.json"):
                # Phase 1: confirm the pipeline works before touching anything.
                with provider_gateway(target_b, "mw_com_config_sender.json", "mw_com_gateway_config_sender.json"):
                    wait_for_sentinel(
                        target_a,
                        SUCCESS_SENTINEL,
                        SENTINEL_TIMEOUT_SECONDS,
                        SENTINEL_POLL_INTERVAL_SECONDS,
                    )
                    baseline_count = count_received_samples(consumer)
                # provider_gateway stops here (graceful SIGTERM).

                # Phase 2: restart provider_gateway and confirm consumer_app keeps receiving.
                with provider_gateway(target_b, "mw_com_config_sender.json", "mw_com_gateway_config_sender.json"):
                    wait_for_additional_samples(
                        consumer,
                        baseline_count,
                        RESTART_TIMEOUT_SECONDS,
                        RESTART_POLL_INTERVAL_SECONDS,
                        "provider_gateway",
                    )
