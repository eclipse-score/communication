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

Routing Bridge
^^^^^^^^^^^^^^

The routing bridge connects the C UDP transport with the C++ routing module. It implements the
``someip_routing_*`` functions and contains no routing logic of its own.

``RoutingBridge`` owns ``RxHandler``, ``TxHandler`` and ``RoutingManager``. Routing commands arrive on
message_passing threads and only wake the data-path thread through ``someip_transport_wakeup()``. ``Poll()`` applies
them and then lets ``TxHandler`` send the pending LoLa samples; ``OnUdpDatagram()`` passes received datagrams to
``RxHandler``. Both run on the data-path thread, so routing state needs no locking.

``RoutingBridge`` implements ``IRoutingCommandHandler``, through which ``RoutingManager`` applies the routing commands.
It forwards the commands of the RX direction to ``RxHandler`` and those of the TX direction to ``TxHandler``;
``RemoveAll()`` reaches both. The interface lets ``RoutingManager`` be tested without network or LoLa.

``someip_routing_release_payload()`` may be called on any thread. It forwards to ``TxHandler::OnPayloadReleased()``
without accessing the bridge.

``someip_routing_stop()`` destroys the bridge when Linux stops or QNX cannot create the kernel thread.

.. uml:: routing_bridge_class.puml
   :align: center

.. uml:: routing_bridge_sequence.puml
   :align: center
