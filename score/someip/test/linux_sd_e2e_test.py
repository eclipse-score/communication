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

"""End-to-end SOME/IP service discovery with mw::com on top of the Linux routing module and the SD daemon."""

import pytest

from score.someip.test.sd_e2e_scenarios import SD_DAEMON, SD_DAEMON_CONFIG
from score.someip.test.sd_e2e_scenarios import test_local_offer as test_local_offer
from score.someip.test.sd_e2e_scenarios import test_local_provider_crash as test_local_provider_crash
from score.someip.test.sd_e2e_scenarios import test_remote_offer_then_search as test_remote_offer_then_search
from score.someip.test.sd_e2e_scenarios import test_remote_offer_ttl_expiry as test_remote_offer_ttl_expiry
from score.someip.test.sd_e2e_scenarios import test_search_then_remote_offer as test_search_then_remote_offer

ROUTING_MODULE = "/opt/someip_routing/bin/linux_routing_module"


@pytest.fixture
def sd_daemon(target):
    """Run the routing module and the SD daemon, which controls the routing module."""
    with target.wrap_exec(ROUTING_MODULE, enforce_clean_shutdown=True):
        with target.wrap_exec(SD_DAEMON, args=[SD_DAEMON_CONFIG], enforce_clean_shutdown=True) as daemon:
            yield target, daemon
