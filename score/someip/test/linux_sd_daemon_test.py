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

"""Exercise the SD daemon on top of the Linux routing module with real SOME/IP-SD over UDP and LoLa."""

import pytest

ROUTING_MODULE = "/opt/someip_routing/bin/linux_routing_module"
SD_DAEMON = "/opt/someip_routing/bin/someip_sd_daemon"
SD_DAEMON_CONFIG = "/opt/someip_routing/etc/sd_daemon_config.json"
PROBE = "/opt/someip_routing/bin/sd_daemon_probe"


@pytest.fixture
def sd_daemon(target):
    """Run the routing module and the SD daemon, which controls the routing module."""
    with target.wrap_exec(ROUTING_MODULE, enforce_clean_shutdown=True):
        with target.wrap_exec(SD_DAEMON, args=[SD_DAEMON_CONFIG], enforce_clean_shutdown=True) as daemon:
            yield target, daemon


def run_probe(sd_daemon, scenario):
    target, daemon = sd_daemon
    exit_code, output = target.execute(f"timeout -s TERM 60 {PROBE} {scenario}")
    assert exit_code == 0, f"{output.decode(errors='replace')}\nSD daemon output:\n{daemon.get_output()}"


def test_remote_offer_is_routed(sd_daemon, record_property):
    record_property(
        "lobster-tracing",
        "SomeipSdDaemon.CR_SdDaemon_SdTransport,SomeipSdDaemon.CR_SdDaemon_SdMessageFilter,"
        "SomeipSdDaemon.CR_SdDaemon_RoutingCommands",
    )
    record_property("given", "an SD daemon on top of the routing module and a configured consumed service instance")
    record_property("when", "a remote SOME/IP-SD node offers the service instance and later stops the offer")
    record_property(
        "then",
        "the routing module offers the service instance in LoLa while the remote offer is valid and stops offering it "
        "afterwards",
    )
    run_probe(sd_daemon, "remote-offer")


def test_remote_subscription_delivers_notifications(sd_daemon, record_property):
    record_property(
        "lobster-tracing",
        "SomeipSdDaemon.CR_SdDaemon_ClientRegistration,SomeipSdDaemon.CR_SdDaemon_RequestService,"
        "SomeipSdDaemon.CR_SdDaemon_Subscribe,SomeipSdDaemon.CR_SdDaemon_SubscriptionState,"
        "SomeipSdDaemon.CR_SdDaemon_Unsubscribe,SomeipSdDaemon.CR_SdDaemon_RoutingCommands",
    )
    record_property("given", "an SD daemon on top of the routing module and a remote node offering a service instance")
    record_property(
        "when",
        "a local client requests the instance and subscribes to an eventgroup, the remote node acknowledges the "
        "subscription and sends notifications, and the client unsubscribes",
    )
    record_property(
        "then",
        "the client is notified of the availability and the acknowledged subscription, the notifications reach LoLa "
        "through the routing module while subscribed and are dropped after the client unsubscribed",
    )
    run_probe(sd_daemon, "subscription")


def test_route_is_kept_until_the_last_subscriber_unsubscribes(sd_daemon, record_property):
    record_property(
        "lobster-tracing",
        "SomeipSdDaemon.CR_SdDaemon_Subscribe,SomeipSdDaemon.CR_SdDaemon_Unsubscribe,"
        "SomeipSdDaemon.CR_SdDaemon_RoutingCommands",
    )
    record_property("given", "two local clients subscribed to the same eventgroup of a remote service instance")
    record_property("when", "the first client unsubscribes and later the second client unsubscribes")
    record_property(
        "then",
        "the notifications of the remote node keep reaching LoLa after the first client unsubscribed and stop after "
        "the second client unsubscribed",
    )
    run_probe(sd_daemon, "two-subscribers")
