..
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

SD Only Router Class Design
^^^^^^^^^^^^^^^^^^^^^^^^^^^

``SdOnlyRouter`` implements lg-someip's ``lgsomeip::ServiceRouter`` interface (``ServiceRouterApi`` in the
architecture) for the ``ServiceManager``. Unlike lg-someip's own ``PacketRouterHost`` it handles SOME/IP-SD only:

- It owns the multiplexer thread and the SD UDP endpoints (multicast group and unicast address, both on the SD
  port) and sends the SD messages of the ``ServiceManager``.
- It filters received SD messages (well-formed, from the SD port, not sent by itself), detects reboots of remote
  nodes with ``RebootDetector`` and passes the messages to the ``ServiceManager``.
- It translates the routing callbacks of the ``ServiceManager`` into routing commands of the routing control
  protocol and sends them to the routing module through ``IRoutingCommandSender``, which ``RoutingControlClient``
  implements over ``score::message_passing``.
- It implements ``IMessageLoop`` for ``SDFacade``: ``Post`` runs a task on the multiplexer thread, and
  ``send_internal_message`` passes the messages of the ``ServiceManager`` for local clients to the handler set
  with ``SetInternalMessageHandler``.

.. uml:: sd_only_router_class_diagram.puml
   :align: center
   :alt: SD Only Router Class Overview
   :width: 60%

.. uml:: sd_only_router_class.puml
   :align: center
   :alt: SdOnlyRouter

.. uml:: routing_control_client_class.puml
   :align: center
   :alt: RoutingControlClient

.. uml:: reboot_detector_class.puml
   :align: center
   :alt: RebootDetector

.. uml:: i_routing_command_sender_class.puml
   :align: center
   :alt: IRoutingCommandSender

.. uml:: i_message_loop_class.puml
   :align: center
   :alt: IMessageLoop

``SdOnlyRouter`` additionally implements all other ``lgsomeip::ServiceRouter`` operations (``add_route``,
``add_subscribe_route``, ``remove_subscribe_route``, ``send_internal_message``, ``send_external_sd_message``,
endpoint and multiplexer getters, ``on_message`` for its UDP endpoints and, on QNX, the message passing timers).
The free functions ``ParseIpv4`` and ``IsAcceptedSdSender`` implement the IPv4 address parsing and the SD
sender filter.

Routing commands
""""""""""""""""

.. list-table::
   :header-rows: 1
   :widths: 40 25 35

   * - ServiceManager callback
     - Routing command
     - Content
   * - ``add_route``, ``app_id`` 0 (remote offer found)
     - ``kAddRemoteService``
     - local UDP port, remote IPv4 UDP endpoint, configured events
   * - ``add_route``, ``app_id`` of a client (local offer)
     - ``kAddLocalService``
     - local UDP port, configured major version, events and fields
   * - ``remove_route``
     - ``kRemoveRemoteService`` or ``kRemoveLocalService``
     - as added before; nothing if the route was never forwarded
   * - ``add_subscribe_route``, client, no address
     - ``kAddLocalSubscription``
     - event
   * - ``add_subscribe_route``, ``app_id`` 0, IPv4 UDP address
     - ``kAddRemoteSubscription``
     - event, remote IPv4 UDP endpoint; repeated on every renewal
   * - ``remove_subscribe_route``
     - ``kRemoveLocalSubscription`` or ``kRemoveRemoteSubscription``
     - as above; a local subscription is only removed when the last subscribed application unsubscribed
   * - ``AnnounceShutdown()``
     - ``kShutdown``
     - none

Events are sorted in ascending order. Service instances without configuration, without UDP port, with more than
``kMaxEvents`` events, or with other than IPv4 UDP endpoints (TCP, IPv6, multicast eventgroups) are logged and not
forwarded. ``remove_route`` carries no direction, so ``SdOnlyRouter`` remembers the remote and local service
instances it forwarded.

The routing module has a single local subscription per event, whereas several local applications can subscribe to the
same event. ``SdOnlyRouter`` therefore remembers the application ids that subscribed to each event and forwards
``kRemoveLocalSubscription`` only when the last of them unsubscribed. The subscribers of a service instance are
forgotten when its route is removed. A remote subscription is removed by the endpoint of the subscriber, so other
remote subscribers of the event are not affected.

Error handling
""""""""""""""

No method throws and the router does not catch exceptions. ``init()`` logs failures of the network setup and leaves
``IsInitialized()`` ``false``; ``start()`` and ``stop()`` do nothing then. A routing command that
``RoutingControlClient`` cannot deliver (not connected, connection lost, invalid command, transport error) is dropped
and logged; service discovery continues.

Threads
"""""""

- Multiplexer thread: received SD messages, posted tasks (client requests and messages of ``SDFacade``, timers on
  QNX), and all ``ServiceManager`` callbacks except ``add_route``.
- ``ServiceManager`` worker thread: ``add_route``. The bookkeeping of forwarded routes is protected by a mutex;
  ``RoutingControlClient::Send`` may be called from any thread.
- Any thread: ``Post`` and ``SetInternalMessageHandler``.

Sequence
""""""""

.. uml:: sd_only_router_remote_offer_sequence.puml
   :align: center
   :alt: Received remote offer
