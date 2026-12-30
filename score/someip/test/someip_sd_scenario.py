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

"""Shared SOME/IP-SD integration test scenarios for Linux and QNX.

The platform specific test modules provide the ``sd_daemon`` fixture, which runs the event module and the SD daemon
and yields the target and the SD daemon process. The test application talks to the SD daemon via
``score::message_passing`` through the mw::com SOME/IP binding and plays the peer (remote SOME/IP-SD node) over UDP.
"""

SD_DAEMON = "/opt/someip_routing/bin/someip_sd_daemon"
SD_DAEMON_CONFIG = "/opt/someip_routing/etc/sd_daemon_config.json"
APP_ROOT = "/opt/someip_sd"


def run_app(sd_daemon, scenario):
    target, daemon = sd_daemon
    exit_code, output = target.execute(f"cd {APP_ROOT} && timeout -s TERM 60 bin/someip_sd_test_app {scenario}")
    assert exit_code == 0, f"{output.decode(errors='replace')}\nSD daemon output:\n{daemon.get_output()}"


def test_rx_search_never_offered(sd_daemon, record_property):
    record_property(
        "lobster-tracing",
        "SomeipSdDaemon.CR_SdDaemon_ClientInterface,SomeipSdDaemon.CR_SdDaemon_ClientRegistration,"
        "SomeipSdDaemon.CR_SdDaemon_RequestService,SomeipSdDaemon.CR_SdDaemon_ReleaseService",
    )
    record_property(
        "given",
        "an SD daemon on top of the event module and an mw::com consumer searching a SOME/IP service instance",
    )
    record_property("when", "no peer offers the service instance and the consumer stops its search")
    record_property(
        "then",
        "the consumer's find service handler is not called, FindService returns no service instance, the event "
        "module does not offer the service instance in LoLa, and the search is stopped successfully",
    )
    run_app(sd_daemon, "rx-search-never-offered")


def test_rx_search_then_peer_offer(sd_daemon, record_property):
    record_property(
        "lobster-tracing",
        "SomeipSdDaemon.CR_SdDaemon_ClientInterface,SomeipSdDaemon.CR_SdDaemon_ClientRegistration,"
        "SomeipSdDaemon.CR_SdDaemon_RequestService,SomeipSdDaemon.CR_SdDaemon_ReleaseService,"
        "SomeipSdDaemon.CR_SdDaemon_SdTransport,SomeipSdDaemon.CR_SdDaemon_RoutingCommands",
    )
    record_property(
        "given",
        "an SD daemon on top of the event module and an mw::com consumer searching a SOME/IP service instance",
    )
    record_property(
        "when",
        "a peer offers the service instance, stops the offer, offers it again, and the consumer stops its search "
        "before the last stop offer",
    )
    record_property(
        "then",
        "every availability change is reported to the consumer's find service handler and by FindService, the event "
        "module offers a usable LoLa service instance only while the peer offer is valid, and the handler is not "
        "called after StopFindService",
    )
    run_app(sd_daemon, "rx-search-then-peer-offer")


def test_rx_peer_offer_then_search(sd_daemon, record_property):
    record_property(
        "lobster-tracing",
        "SomeipSdDaemon.CR_SdDaemon_RequestService,SomeipSdDaemon.CR_SdDaemon_SdTransport,"
        "SomeipSdDaemon.CR_SdDaemon_RoutingCommands",
    )
    record_property("given", "an SD daemon on top of the event module and a peer offering a service instance")
    record_property("when", "an mw::com consumer starts searching the service instance afterwards")
    record_property(
        "then",
        "the already available service instance is reported to the consumer, and its loss is reported after the peer "
        "stopped offering",
    )
    run_app(sd_daemon, "rx-peer-offer-then-search")


def test_rx_peer_offer_ttl_expiry(sd_daemon, record_property):
    record_property(
        "lobster-tracing",
        "SomeipSdDaemon.CR_SdDaemon_RequestService,SomeipSdDaemon.CR_SdDaemon_RoutingCommands",
    )
    record_property("given", "an mw::com consumer that found a service instance offered by a peer")
    record_property("when", "the peer does not renew its offer before the TTL of the offer elapsed")
    record_property(
        "then",
        "the loss of the service instance is reported to the consumer and the event module stops offering it in LoLa",
    )
    run_app(sd_daemon, "rx-peer-offer-ttl-expiry")


def test_tx_provided_service_offer(sd_daemon, record_property):
    record_property(
        "lobster-tracing",
        "SomeipSdDaemon.CR_SdDaemon_OfferService,SomeipSdDaemon.CR_SdDaemon_SdTransport",
    )
    record_property("given", "an SD daemon and an mw::com provider of a SOME/IP service instance")
    record_property("when", "the provider offers the service instance, stops the offer and offers it again")
    record_property(
        "then",
        "a peer finds the provided service instance while it is offered and does not find it while the offer is stopped",
    )
    run_app(sd_daemon, "tx-provided-service-offer")


def test_tx_provider_crash(sd_daemon, record_property):
    record_property(
        "lobster-tracing",
        "SomeipSdDaemon.CR_SdDaemon_OfferService,SomeipSdDaemon.CR_SdDaemon_ClientDisconnect",
    )
    record_property("given", "an mw::com provider offering a SOME/IP service instance that a peer finds")
    record_property("when", "the provider is killed without stopping its offer")
    record_property("then", "the SD daemon stops offering the service instance and the peer no longer finds it")
    run_app(sd_daemon, "tx-provider-crash")
