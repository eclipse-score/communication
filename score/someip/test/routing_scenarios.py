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

"""Shared UDP routing scenarios for Linux and QNX."""


def test_local_event_is_forwarded_to_udp(loaded_module, record_property):
    record_property(
        "lobster-tracing",
        "RoutingModule.CR_RoutingModule_NotificationFanout,RoutingModule.CR_RoutingModule_TransmitHeader",
    )
    record_property("given", "a local LoLa provider and a remote UDP subscriber")
    record_property("when", "the provider publishes a sample")
    record_property("then", "the subscriber receives its SOME/IP notification header and payload")
    exit_code, output = loaded_module.execute("timeout -s TERM 20 /opt/someip_routing/bin/routing_probe tx-basic")
    assert exit_code == 0, output.decode(errors="replace")


def test_tx_field_replay_and_fanout(loaded_module, record_property):
    record_property(
        "lobster-tracing",
        "RoutingModule.CR_RoutingModule_InitialFieldValue,RoutingModule.CR_RoutingModule_SubscriptionRenewal,"
        "RoutingModule.CR_RoutingModule_NotificationFanout,RoutingModule.CR_RoutingModule_TransmitSessionId,"
        "RoutingModule.CR_RoutingModule_EmptyPayload,RoutingModule.CR_RoutingModule_PayloadCapacity,"
        "RoutingModule.CR_RoutingModule_OversizedPayload,RoutingModule.CR_RoutingModule_RemoteSubscriptions,"
        "RoutingModule.CR_RoutingModule_RemoteSubscriberLimit",
    )
    record_property("given", "a local field provider and a remote UDP subscriber")
    record_property(
        "when",
        "the field is published, another subscriber is added beyond the limit, then replaces the first one, is "
        "renewed and removed",
    )
    record_property(
        "then",
        "the subscriber beyond the limit is ignored, replay and valid notifications reach the current subscriber, and "
        "an oversized sample is dropped",
    )
    exit_code, output = loaded_module.execute("timeout -s TERM 20 /opt/someip_routing/bin/routing_probe tx-field")
    assert exit_code == 0, output.decode(errors="replace")


def test_tx_service_and_provider_restart(loaded_module, record_property):
    record_property(
        "lobster-tracing",
        "RoutingModule.CR_RoutingModule_RemoveLocalService,RoutingModule.CR_RoutingModule_LocalProviderAvailability,"
        "RoutingModule.CR_RoutingModule_TransmitSessionId,RoutingModule.CR_RoutingModule_ControllerLoss",
    )
    record_property("given", "a local provider and a connected routing controller")
    record_property(
        "when", "the service is removed and re-registered, the provider re-offers, and the controller reconnects"
    )
    record_property("then", "TX resumes after each lifecycle transition with a reset session after registration")
    for scenario in ("tx-lifecycle", "tx-basic"):
        exit_code, output = loaded_module.execute(
            f"timeout -s TERM 20 /opt/someip_routing/bin/routing_probe {scenario}"
        )
        assert exit_code == 0, output.decode(errors="replace")


def test_simultaneous_rx_and_tx(loaded_module, record_property):
    record_property(
        "lobster-tracing",
        "RoutingModule.CR_RoutingModule_NotificationFanout,RoutingModule.CR_RoutingModule_ReceiveRouteMatch",
    )
    record_property("given", "a local provider and a remote service on the same UDP port")
    record_property("when", "the local provider publishes while UDP notifications arrive")
    record_property("then", "TX reaches the remote subscriber and RX reaches the local LoLa subscriber")
    exit_code, output = loaded_module.execute("timeout -s TERM 20 /opt/someip_routing/bin/routing_probe tx-rx")
    assert exit_code == 0, output.decode(errors="replace")


def test_tx_payload_crosses_page_boundary(loaded_module, record_property):
    record_property("lobster-tracing", "RoutingModule.CR_RoutingModule_TransmitAttachment")
    record_property("given", "a LoLa event sample whose payload crosses a memory page boundary")
    record_property("when", "the provider publishes a maximum-sized payload")
    record_property("then", "the remote subscriber receives the complete notification payload")
    exit_code, output = loaded_module.execute(
        "timeout -s TERM 20 /opt/someip_routing/bin/routing_probe tx-page-crossing"
    )
    assert exit_code == 0, output.decode(errors="replace")


def test_basic_udp_notification(loaded_module, record_property):
    record_property("lobster-tracing", "RoutingModule.CR_RoutingModule_UdpTransport")
    record_property("given", "a started routing module and a configured LoLa event")
    record_property("when", "a routed UDP notification is sent")
    record_property("then", "its metadata and payload are published in LoLa")
    exit_code, output = loaded_module.execute("timeout -s TERM 20 /opt/someip_routing/bin/routing_probe")
    assert exit_code == 0, output.decode(errors="replace")


def test_unknown_event_is_not_forwarded(loaded_module, record_property):
    record_property("lobster-tracing", "RoutingModule.CR_RoutingModule_ReceiveRouteMatch")
    record_property("given", "an active receive route and a subscribed LoLa event")
    record_property("when", "a notification for an unknown event is sent")
    record_property("then", "no LoLa sample is delivered for that notification")
    exit_code, output = loaded_module.execute("timeout -s TERM 20 /opt/someip_routing/bin/routing_probe wrong-event")
    assert exit_code == 0, output.decode(errors="replace")


def run_scenario(target, record_property, scenario, requirements, when, then):
    record_property("lobster-tracing", requirements)
    record_property("given", "an active UDP receive route and a subscribed LoLa event")
    record_property("when", when)
    record_property("then", then)
    exit_code, output = target.execute(f"timeout -s TERM 20 /opt/someip_routing/bin/routing_probe {scenario}")
    assert exit_code == 0, output.decode(errors="replace")


def test_wrong_sender_port_is_not_forwarded(loaded_module, record_property):
    run_scenario(
        loaded_module,
        record_property,
        "wrong-sender",
        "RoutingModule.CR_RoutingModule_ReceiveRouteMatch",
        "a notification arrives from a different UDP source port",
        "it is not delivered into LoLa",
    )


def test_wrong_local_port_is_not_forwarded(loaded_module, record_property):
    run_scenario(
        loaded_module,
        record_property,
        "wrong-port",
        "RoutingModule.CR_RoutingModule_ReceiveRouteMatch",
        "a notification arrives on another open UDP port",
        "it is not delivered to the first instance",
    )


def test_wrong_service_is_not_forwarded(loaded_module, record_property):
    run_scenario(
        loaded_module,
        record_property,
        "wrong-service",
        "RoutingModule.CR_RoutingModule_ReceiveRouteMatch",
        "a notification for another service arrives",
        "it is not delivered into LoLa",
    )


def test_non_notification_is_not_forwarded(loaded_module, record_property):
    run_scenario(
        loaded_module,
        record_property,
        "wrong-type",
        "RoutingModule.CR_RoutingModule_NotificationOnly",
        "a SOME/IP response arrives",
        "it is not delivered into LoLa",
    )


def test_malformed_notification_is_not_forwarded(loaded_module, record_property):
    run_scenario(
        loaded_module,
        record_property,
        "malformed",
        "RoutingModule.CR_RoutingModule_InvalidFraming",
        "a notification with an invalid length arrives",
        "it is not delivered into LoLa",
    )


def test_oversized_notification_is_not_forwarded(loaded_module, record_property):
    run_scenario(
        loaded_module,
        record_property,
        "oversized",
        "RoutingModule.CR_RoutingModule_OversizedPayload",
        "a notification with a 1401-byte payload arrives",
        "it is not delivered into LoLa",
    )


def test_concatenated_notifications_are_delivered_in_order(loaded_module, record_property):
    run_scenario(
        loaded_module,
        record_property,
        "concatenated",
        "RoutingModule.CR_RoutingModule_ConcatenatedMessages,RoutingModule.CR_RoutingModule_EmptyPayload,"
        "RoutingModule.CR_RoutingModule_PayloadCapacity",
        "one UDP datagram contains notifications with empty, maximum and short payloads",
        "all three notifications and their metadata are delivered in order",
    )


def test_removed_subscription_stops_delivery(loaded_module, record_property):
    run_scenario(
        loaded_module,
        record_property,
        "remove-subscription",
        "RoutingModule.CR_RoutingModule_LocalSubscriptions",
        "the local subscription is removed and a notification arrives",
        "no sample is delivered",
    )


def test_removed_remote_service_stops_delivery(loaded_module, record_property):
    run_scenario(
        loaded_module,
        record_property,
        "remove-service",
        "RoutingModule.CR_RoutingModule_RemoveRemoteService",
        "the remote service is removed and a notification arrives",
        "its LoLa offer remains stopped",
    )


def test_controller_disconnect_removes_routing_state(loaded_module, record_property):
    run_scenario(
        loaded_module,
        record_property,
        "disconnect",
        "RoutingModule.CR_RoutingModule_ControllerLoss",
        "the routing controller disconnects and a notification arrives",
        "the LoLa offer remains stopped",
    )


def test_service_removal_then_controller_reconnect(loaded_module, record_property):
    record_property(
        "lobster-tracing",
        "RoutingModule.CR_RoutingModule_RemoveRemoteService,RoutingModule.CR_RoutingModule_ControllerLoss",
    )
    record_property("given", "a routing module with a remote service and a subscribed LoLa event")
    record_property(
        "when", "the service is removed and a new controller disconnects before another controller connects"
    )
    record_property("then", "each controller can route a notification after reconnecting")
    for scenario in ("remove-service", "disconnect", "basic"):
        exit_code, output = loaded_module.execute(
            f"timeout -s TERM 20 /opt/someip_routing/bin/routing_probe {scenario}"
        )
        assert exit_code == 0, output.decode(errors="replace")


def test_application_requests_its_configuration(loaded_module, record_property):
    record_property("given", "a routing module with its build-time mw::com configuration and an SD daemon stand-in")
    record_property(
        "when",
        "an application with a service-free base configuration requests an unknown and then its own application ID",
    )
    record_property(
        "then",
        "the unknown ID is rejected, the own service deployments are merged and notifications reach the application",
    )
    exit_code, output = loaded_module.execute("timeout -s TERM 20 /opt/someip_routing/bin/routing_probe app-config")
    assert exit_code == 0, output.decode(errors="replace")
