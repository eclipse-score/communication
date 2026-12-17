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

SOME/IP
========

.. note::
   The SOME/IP element is in ``development`` maturity with integrity level QM.

Overview
--------

The SOME/IP element connects LoLa (mw::com) applications to SOME/IP networks.
Local applications use the regular mw::com API; SOME/IP event notifications received from the network are offered as LoLa events and LoLa events of local providers are sent as SOME/IP notifications.

Service discovery and event forwarding are handled by separate components:

* **SD Daemon**: Performs SOME/IP service discovery (SOME/IP-SD) based on the ``ServiceManager`` of `lg-someip <https://github.com/LGE-OSS/lg-someip>`__.
  Local clients talk to it via ``score::message_passing``.
* **SD Client**: Application-side client that communicates with the SD daemon over ``score::message_passing`` to search for remote services, offer local services, send event-group subscribe and unsubscribe requests, and deliver service availability and subscription-state notifications.
* **Routing Module**: Receives and sends SOME/IP notifications over UDP and maps them onto LoLa services.
  It runs as a standalone process on Linux and as an io-sock module on QNX.
* **Routing Control Protocol**: Message protocol used by the SD daemon to configure routes and subscriptions in the routing module.
* **SD Control**: Message protocol between local applications and the SD daemon.

Architecture
------------

.. uml::

   @startuml
   node "Local applications" as apps
   package "SOME/IP element" {
     component "SD Daemon" as sd
     component "Routing Module" as rm
   }
   cloud "SOME/IP network" as net

   apps --> sd : SD control\n(message_passing)
   sd --> rm : routing control\n(message_passing)
   apps <--> rm : events\n(LoLa / mw::com)
   sd <--> net : SOME/IP-SD (UDP)
   rm <--> net : SOME/IP notifications (UDP)
   @enduml

* The SD daemon only handles service discovery.
  Remote offers and subscriptions are translated into routing commands for the routing module.
* The routing module offers one LoLa service instance per remote SOME/IP service instance while the remote service is available and forwards subscribed notifications.
* For locally provided services, the routing module consumes the provider's LoLa events and sends them as SOME/IP notifications to all remote subscribers.

Current Limitations
-------------------

* UDP and IPv4 only.
* No SOME/IP-TP and no multicast eventgroups.
* No methods; events and fields only.

Dependable Element
------------------

The requirements, architectural design, component and unit documentation are generated from the ``someip`` dependable element.

.. include:: dependable_element_link.inc

.. include:: dependable_element_toctree.inc
