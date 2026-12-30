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

"""Component integration test of the SD daemon on Linux and QNX.

The tester runs the SD daemon and plays its local clients (SD control protocol) and the routing module (routing control
protocol), both via ``score::message_passing``. No routing module and no remote SOME/IP-SD node are involved, so the
test is the same on Linux and QNX.
"""

TESTER = "/opt/someip_sd_daemon/bin/sd_daemon_tester"


def run_tester(target, scenario):
    exit_code, output = target.execute(f"timeout -s TERM 120 {TESTER} {scenario}")
    assert exit_code == 0, output.decode(errors="replace")


def test_startup_and_shutdown(target, record_property):
    record_property(
        "lobster-tracing",
        "SomeipSdDaemon.CR_SdDaemon_DaemonApplication,SomeipSdDaemon.CR_SdDaemon_Configuration,"
        "SomeipSdDaemon.CR_SdDaemon_ClientInterface,SomeipSdDaemon.CR_SdDaemon_GracefulShutdown",
    )
    record_property("given", "a routing module and an SD daemon started with its configuration file")
    record_property("when", "a client registers and the SD daemon is terminated by SIGTERM, and once more by SIGINT")
    record_property(
        "then",
        "the SD daemon connects to the routing module, accepts the client, announces its shutdown to the routing "
        "module and exits successfully",
    )
    run_tester(target, "startup-and-shutdown")


def test_startup_failure(target, record_property):
    record_property("lobster-tracing", "SomeipSdDaemon.CR_SdDaemon_ErrorHandling")
    record_property("given", "no configuration file argument")
    record_property("when", "the SD daemon is started")
    record_property("then", "the SD daemon terminates with an error")
    run_tester(target, "startup-failure")


def test_client_registration(target, record_property):
    record_property("lobster-tracing", "SomeipSdDaemon.CR_SdDaemon_ClientRegistration")
    record_property("given", "a running SD daemon")
    record_property("when", "three clients register concurrently, disconnect, and another client registers")
    record_property("then", "every client connection gets a client id no other connection got")
    run_tester(target, "client-registration")


def test_request_service_never_offered(target, record_property):
    record_property(
        "lobster-tracing",
        "SomeipSdDaemon.CR_SdDaemon_RequestService,SomeipSdDaemon.CR_SdDaemon_ReleaseService",
    )
    record_property("given", "a running SD daemon and a client")
    record_property("when", "the client requests a service instance nobody offers and releases it again")
    record_property("then", "the client is not notified and no routing command is sent to the routing module")
    run_tester(target, "request-service-never-offered")


def test_offer_service(target, record_property):
    record_property(
        "lobster-tracing",
        "SomeipSdDaemon.CR_SdDaemon_OfferService,SomeipSdDaemon.CR_SdDaemon_RoutingCommands,"
        "SomeipSdDaemon.CR_SdDaemon_RoutingConfiguration",
    )
    record_property("given", "a running SD daemon and a client")
    record_property(
        "when",
        "the client offers a service instance that is not configured, offers a configured one twice, stops the offer "
        "twice and offers and stops it again",
    )
    record_property(
        "then",
        "each offer and stop of the configured service instance leads to one routing command for a local service "
        "with the events, fields, major version and local port of the configuration; nothing else is sent to the "
        "routing module",
    )
    run_tester(target, "offer-service")


def test_client_disconnect(target, record_property):
    record_property("lobster-tracing", "SomeipSdDaemon.CR_SdDaemon_ClientDisconnect")
    record_property("given", "a running SD daemon and a client offering a service instance")
    record_property("when", "the client disconnects without stopping the offer, or is killed")
    record_property(
        "then",
        "the SD daemon stops the offer and removes the local service from the routing module, and another client can "
        "offer the service instance",
    )
    run_tester(target, "client-disconnect")


def test_invalid_client_message(target, record_property):
    record_property(
        "lobster-tracing",
        "SomeipSdDaemon.CR_SdDaemon_InvalidClientMessage,SomeipSdDaemon.CR_SdDaemon_ErrorHandling",
    )
    record_property("given", "a running SD daemon and a client")
    record_property(
        "when",
        "the client sends messages with a wrong size, version, opcode or flag and messages with opcodes not sent by "
        "clients",
    )
    record_property(
        "then",
        "the messages are dropped without routing commands, and the client stays connected and can offer a service "
        "instance",
    )
    run_tester(target, "invalid-client-message")


def test_routing_module_unavailable(target, record_property):
    record_property("lobster-tracing", "SomeipSdDaemon.CR_SdDaemon_RoutingModuleUnavailable")
    record_property("given", "an SD daemon started without a routing module")
    record_property(
        "when",
        "a client offers and requests service instances, then the routing module starts and the client offers again",
    )
    record_property(
        "then",
        "the client is served without the routing module, and the routing commands of the offer made after the "
        "routing module started are delivered to it",
    )
    run_tester(target, "routing-module-unavailable")
