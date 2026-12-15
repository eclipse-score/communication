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

"""Shared end-to-end SOME/IP service discovery scenarios for Linux and QNX.

The platform specific test modules provide the ``sd_daemon`` fixture, which runs the routing module and the SD daemon
and yields the target and the SD daemon process.
"""

SD_DAEMON = "/opt/someip_routing/bin/someip_sd_daemon"
SD_DAEMON_CONFIG = "/opt/someip_routing/etc/sd_daemon_config.json"
APP_ROOT = "/opt/someip_sd_e2e"


def run_app(sd_daemon, scenario):
    target, daemon = sd_daemon
    exit_code, output = target.execute(f"cd {APP_ROOT} && timeout -s TERM 60 bin/sd_e2e_app {scenario}")
    assert exit_code == 0, f"{output.decode(errors='replace')}\nSD daemon output:\n{daemon.get_output()}"


def test_search_then_remote_offer(sd_daemon, record_property):
    record_property(
        "lobster-tracing",
        "SomeipSdDaemon.CR_SdDaemon_ClientInterface,SomeipSdDaemon.CR_SdDaemon_ClientRegistration,"
        "SomeipSdDaemon.CR_SdDaemon_RequestService,SomeipSdDaemon.CR_SdDaemon_ReleaseService,"
        "SomeipSdDaemon.CR_SdDaemon_SdTransport,SomeipSdDaemon.CR_SdDaemon_RoutingCommands",
    )
    record_property(
        "given",
        "an SD daemon on top of the routing module and an mw::com consumer searching a SOME/IP service instance",
    )
    record_property(
        "when",
        "a remote SOME/IP-SD node offers the service instance, stops the offer, offers it again, and the consumer "
        "stops its search before the last stop offer",
    )
    record_property(
        "then",
        "every availability change is reported to the consumer's find service handler and by FindService, the routing "
        "module offers a usable LoLa service instance only while the remote offer is valid, and the handler is not "
        "called after StopFindService",
    )
    run_app(sd_daemon, "search-then-remote-offer")


def test_remote_offer_then_search(sd_daemon, record_property):
    record_property(
        "lobster-tracing",
        "SomeipSdDaemon.CR_SdDaemon_RequestService,SomeipSdDaemon.CR_SdDaemon_SdTransport,"
        "SomeipSdDaemon.CR_SdDaemon_RoutingCommands",
    )
    record_property("given", "an SD daemon on top of the routing module and a remote node offering a service instance")
    record_property("when", "an mw::com consumer starts searching the service instance afterwards")
    record_property(
        "then",
        "the already available service instance is reported to the consumer, and its loss is reported after the remote "
        "node stopped offering",
    )
    run_app(sd_daemon, "remote-offer-then-search")


def test_remote_offer_ttl_expiry(sd_daemon, record_property):
    record_property(
        "lobster-tracing",
        "SomeipSdDaemon.CR_SdDaemon_RequestService,SomeipSdDaemon.CR_SdDaemon_RoutingCommands",
    )
    record_property("given", "an mw::com consumer that found a service instance offered by a remote node")
    record_property("when", "the remote node does not renew its offer before the TTL of the offer elapsed")
    record_property(
        "then",
        "the loss of the service instance is reported to the consumer and the routing module stops offering it in LoLa",
    )
    run_app(sd_daemon, "remote-offer-ttl-expiry")


def test_local_offer(sd_daemon, record_property):
    record_property(
        "lobster-tracing",
        "SomeipSdDaemon.CR_SdDaemon_OfferService,SomeipSdDaemon.CR_SdDaemon_SdTransport",
    )
    record_property("given", "an SD daemon and an mw::com provider of a SOME/IP service instance")
    record_property("when", "the provider offers the service instance, stops the offer and offers it again")
    record_property(
        "then",
        "a remote SOME/IP-SD node finds the service instance while it is offered and does not find it while the offer "
        "is stopped",
    )
    run_app(sd_daemon, "local-offer")


def test_local_provider_crash(sd_daemon, record_property):
    record_property(
        "lobster-tracing",
        "SomeipSdDaemon.CR_SdDaemon_OfferService,SomeipSdDaemon.CR_SdDaemon_ClientDisconnect",
    )
    record_property("given", "an mw::com provider offering a SOME/IP service instance that a remote node finds")
    record_property("when", "the provider is killed without stopping its offer")
    record_property("then", "the SD daemon stops offering the service instance and the remote node no longer finds it")
    run_app(sd_daemon, "local-provider-crash")
