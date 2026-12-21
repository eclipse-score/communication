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

"""SOME/IP-SD integration test with mw::com on top of the Linux event module and the SD daemon."""

import pytest

from score.someip.test.someip_sd_scenario import SD_DAEMON, SD_DAEMON_CONFIG
from score.someip.test.someip_sd_scenario import test_rx_peer_offer_then_search as test_rx_peer_offer_then_search
from score.someip.test.someip_sd_scenario import test_rx_peer_offer_ttl_expiry as test_rx_peer_offer_ttl_expiry
from score.someip.test.someip_sd_scenario import test_rx_search_never_offered as test_rx_search_never_offered
from score.someip.test.someip_sd_scenario import test_rx_search_then_peer_offer as test_rx_search_then_peer_offer
from score.someip.test.someip_sd_scenario import test_tx_provided_service_offer as test_tx_provided_service_offer
from score.someip.test.someip_sd_scenario import test_tx_provider_crash as test_tx_provider_crash

EVENT_MODULE = "/opt/someip_routing/bin/linux_routing_module"


@pytest.fixture
def sd_daemon(target):
    """Run the event module and the SD daemon, which controls the event module."""
    with target.wrap_exec(EVENT_MODULE, enforce_clean_shutdown=True):
        with target.wrap_exec(SD_DAEMON, args=[SD_DAEMON_CONFIG], enforce_clean_shutdown=True) as daemon:
            yield target, daemon
