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

SOME/IP LoLa Configuration
==========================

Goal
----

Design a generator that produces the LoLa configuration of the mw::someip stack from the ECU model and a set of
general configuration parameters.

Requirements
------------

* The generator produces one consolidated configuration for the routing module (io-sock module) and one separate
  configuration for each application.
* The LoLa transport inside the SOME/IP stack is hidden from the mw::someip user.
* The LoLa configuration JSON is generated automatically from the ECU model and the other required sources.
* The generated application configuration coexists with an IPC LoLa configuration provided by the application
  developer.

Configuration Sources and Generated Artifacts
---------------------------------------------

.. uml:: someip_lola_configuration_sources.puml

Parameter Mapping
-----------------

IDs are written as four-digit lowercase hex in names (``lola_mapping.h``) and as decimal numbers in ID fields.
Tx: the application provides the event and the routing module sends it to the network. Rx: the routing module provides
the event received from the network; N is the number of local applications with a ``require`` port for the instance.
Examples are taken from ``score/someip/test/config_concept``.

.. list-table::
   :header-rows: 1
   :widths: 22 22 18 38

   * - LoLa JSON field
     - Source
     - Rule
     - Example
   * - ``serviceTypes[].serviceTypeName``
     - | ECU_Model
       | ``SomeIpServiceID``
     - ``/someip/<service>``
     - | ``SomeIpServiceID = 4097``
       | ``"serviceTypeName": "/someip/1001"``
   * - ``serviceTypes[].version``, ``serviceInstances[].version``
     - | ECU_Model
       | ``version``
     - copied
     - | ``version { major 1 minor 0 }``
       | ``"version": {"major": 1, "minor": 0}``
   * - ``bindings[].binding``, ``instances[].binding``
     - –
     - ``const "SHM"``
     - ``"binding": "SHM"``
   * - ``bindings[].serviceId``
     - | ECU_Model
       | ``SomeIpServiceID``
     - copied
     - | ``SomeIpServiceID = 4097``
       | ``"serviceId": 4097``
   * - ``bindings[].events[].eventName``
     - | ECU_Model
       | ``SomeIpEventID`` (broadcast) or ``SomeIpNotifierID`` (attribute)
     - ``event_<event>``; attributes are carried as LoLa events
     - | ``SomeIpEventID = 32769``
       | ``"eventName": "event_8001"``
   * - ``bindings[].events[].eventId``
     - | ECU_Model
       | ``SomeIpEventID`` order within the service
     - index 1..n, only used inside LoLa
     - ``"eventId": 1``
   * - ``serviceInstances[].instanceSpecifier``
     - | ECU_Model
       | ``SomeIpServiceID`` and ``SomeIpInstanceID`` (provide) or ``RequiredSomeIpInstanceID`` (require)
     - ``someip/<service>/<instance>``
     - | ``SomeIpInstanceID = 1``
       | ``"instanceSpecifier": "someip/1001/0001"``
   * - ``instances[].instanceId``
     - | ECU_Model
       | ``SomeIpInstanceID`` or ``RequiredSomeIpInstanceID``
     - copied
     - | ``RequiredSomeIpInstanceID = 1``
       | ``"instanceId": 1``
   * - ``instances[].asil-level``, ``global.asil-level``
     - | someip_config
       | ``kAsilLevel``
     - copied
     - | ``kAsilLevel{"QM"}``
       | ``"asil-level": "QM"``
   * - ``instances[].events[].numberOfSampleSlots`` (provider only)
     - | someip_config
       | Tx: ``kRoutingModuleMaxSamples``; Rx: ``kAppMaxSamples``
       | ECU_Model
       | Rx: N = ``require`` ports of the instance
     - Tx: ``kRoutingModuleMaxSamples + 1``; Rx: ``kAppMaxSamples * N + 1``
     - | Tx event_A: ``kRoutingModuleMaxSamples{3U}``
       | ``"numberOfSampleSlots": 4``
       | Rx event_B: ``kAppMaxSamples{1U}``, N = 2
       | ``"numberOfSampleSlots": 3``
   * - ``instances[].events[].maxSubscribers`` (provider only)
     - | ECU_Model
       | Rx: N = ``require`` ports of the instance
     - Tx: ``const 1``; Rx: ``N``
     - | Tx event_A: ``"maxSubscribers": 1``
       | Rx event_B, N = 2: ``"maxSubscribers": 2``
   * - ``instances[].events[].enforceMaxSamples`` (provider only)
     - | someip_config
       | ``kEnforceMaxSamples``
     - copied
     - | ``kEnforceMaxSamples{true}``
       | ``"enforceMaxSamples": true``
   * - ``allowedConsumer``, ``allowedProvider``
     - | someip_config
       | ``kRoutingModuleUid``
       | ECU_Model
       | application UID
     - not generated yet
     - | ``kRoutingModuleUid{33U}``
       | ``"allowedConsumer": {"QM": [33]}``
   * - Base ``serviceTypes[0]``
     - | someip_config
       | ``kBaseServiceTypeName``, ``kBaseServiceId``
     - copied, no events
     - | ``kBaseServiceId{0xFFFFU}``
       | ``"serviceTypeName": "/someip/base", "serviceId": 65535``

Which file gets which entry:

* **Application, provide port (Tx):** service type and a provider instance with slots and subscribers.
* **Application, require port (Rx):** service type and a consumer instance with event names only; LoLa checks
  subscriptions against the provider's values.
* **Routing module:** a consumer instance for every locally provided instance and a provider instance for every
  required remote instance.

Proof of Concept Design
-----------------------

``score/someip/test/config_concept`` writes the generated artifacts by hand: App1 uses SOME/IP only, App2 also provides
an IPC event from the developer's own configuration. ``sd_stand_in`` replaces the SD daemon with hardcoded routes.

.. uml:: someip_lola_configuration.puml

.. list-table::
   :header-rows: 1
   :widths: 25 35 40

   * - Artifact
     - Content
     - Loaded with
   * - ``someip_lola_config_json.h`` per application
     - ``constexpr std::string_view`` holding the application's SOME/IP service types and instances
     - ``AddConfiguration(score::json::Any)`` after ``InitializeRuntime()``
   * - ``someip_lola_config_json_base.json`` (SOME/IP-only applications)
     - ``global`` section and one SHM service type; LoLa creates its binding runtime only if the base has one
     - ``InitializeRuntime(path)``
   * - Developer's ``mw_com_config.json`` (applications with own IPC services)
     - The application's IPC services; it is the base instead of ``someip_lola_config_json_base.json``
     - ``InitializeRuntime(path)``
   * - Routing module ``mw_com_config.json``
     - All SOME/IP service types and instances routed on the ECU
     - ``InitializeRuntime(path)`` in the routing module

``AddConfiguration()`` only adds entries. A duplicate service type or instance specifier terminates the process, so
the generated names use the ``/someip/`` and ``someip/`` prefixes.

.. list-table::
   :header-rows: 1
   :widths: 30 25 20 25

   * - Event
     - Provider
     - ``numberOfSampleSlots``
     - ``maxSubscribers``
   * - event_A, Tx (``0x1001`` / ``0x8001``)
     - App1
     - 3 + 1 = 4
     - 1
   * - event_B, Rx (``0x2002`` / ``0x8002``)
     - routing module
     - 1 * 2 + 1 = 3
     - 2
   * - event_D, IPC
     - App2, developer's configuration
     - 2
     - 1

Not covered yet:

* Generator from the ECU model.
* ``InitializeRuntime()`` from an in-memory string, so the base can also be a ``constexpr`` header.
* The SOME/IP binding rejects ``Subscribe(n)`` with ``n > kAppMaxSamples``.
* Access lists from application UIDs.
