..
   *******************************************************************************
   Copyright (c) 2026 Contributors to the Eclipse Foundation

   See the NOTICE file(s) distributed with this work for additional
   information regarding copyright ownership.

   This program and the accompanying materials are made available under the
   terms of the Apache License Version 2.0 which is available at
   https://www.apache.org/licenses/LICENSE-2.0

   SPDX-License-Identifier: Apache-2.0
   *******************************************************************************


Policy Enforcement Module Integration with the LG SOME/IP Stack
===============================================================

Concept & Architecture Design
-----------------------------


**Target Repository**: `eclipse-score/communication <https://github.com/eclipse-score/communication/tree/main/score/someip>`_ (``score/someip``)

----


Executive Summary
-----------------


This document outlines a concept for integrating the Policy Enforcement
Module (PEM) into the LG-based SOME/IP-SD Daemon. The PEM provides policy
checks for local client interactions, incoming and outgoing SOME/IP-SD
messages, and the routes and subscriptions derived from those interactions.

**Key design principle**: Enforce policy at the SD Daemon's interception points,
before client or routing state changes, before incoming SD messages reach the
stack, and before outgoing SD messages are transmitted. The three enforcement
layers are:

1. Local client requests in ``SdFacade``, before client state changes.
2. Network ingress **and egress** in ``SdOnlyRouter``, before stack processing
   or socket transmission.
3. Route and subscription creation in ``SdOnlyRouter``, before routing state
   is recorded or commands are forwarded.

**Delivery model**: The SD Daemon core owns the ``IPolicyEnforcedSdFacade``
interface, enforcement hooks, and an allow-all
``DefaultPolicyEnforcedSdFacade``, which is active by default. An optional
OEM-specific static library provides a policy implementation that replaces
the default when explicitly registered during initialization. The SD Daemon
remains independent of that library; linking it alone does not enable its
policy checks.

1. Scope and Requirements
-------------------------


An optional PEM static library supplies the OEM-specific implementation of
``IPolicyEnforcedSdFacade``. The SD Daemon provides service ID, instance ID,
remote IP address where available, and operation context to that interface.
Allowed interactions proceed; denied interactions are dropped and reported.

This document defines only the SD Daemon integration contract. The OEM-specific
policy logic, configuration format, ACL handling, internal classes, and
implementation of the static library are outside its scope.

The concept covers ingress and egress FindService, OfferService,
SubscribeEventgroup, and SubscribeEventgroupAck entries, including their
stop/negative forms. It also covers local service requests, offers,
subscriptions, and the routing commands derived from those interactions.

Default behavior without the PEM static library
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~


When the optional OEM-specific PEM static library is not linked, the SD Daemon
builds and runs independently using the SD Daemon-owned
``DefaultPolicyEnforcedSdFacade``. Its ``AuthorizeClientMessage``,
``AuthorizeNetworkMessage``, and ``AuthorizeRoute`` methods all return allow.
No ACL file is required or loaded, and no ACL-based filtering is performed.
Local requests, network ingress/egress, and routing commands retain their
existing behavior. Only OEM-specific policy authorization is disabled;
existing protocol validation continues to reject malformed or invalid
SD/control messages.

The SD Daemon reports that ACL enforcement is disabled when the default is
active. If the OEM-specific library is provided and its implementation is
registered during initialization, it overrides the default and policy
decisions follow that implementation's logic. Otherwise, the allow-all
default remains active. Linking the library alone does not override it.

2. Existing someip SD module Architecture
-----------------------------------------


Components and responsibilities
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~


.. list-table::
   :header-rows: 1

   * - Existing element
     - Responsibility relevant to PEM
   * - ``main.cpp``
     - Creates routing client, injected router, LG ServiceManager, adapter, and facade; initializes and starts SD
   * - ``SdFacade``
     - Decodes the 16-byte SD control protocol; manages local clients; composes LG SD entries; emits availability/subscription notifications
   * - ``ServiceManagerAdapter`` / ``IServiceManager``
     - Wraps ``init/start/stop``, ``on_internal_message``, and disconnected-application handling
   * - ``lgsomeip::ServiceManager``
     - Implements SD protocol state and timers; invokes the injected ServiceRouter
   * - ``SdOnlyRouter``
     - Owns multicast/unicast endpoints and message loop; receives/sends SD; translates route/subscription callbacks
   * - ``RoutingControlClient`` / ``IRoutingCommandSender``
     - Sends routing-control commands over ``score::message_passing``
   * - Routing module
     - Creates notification data paths from received commands; does not implement SD policy


.. uml::

   @startuml
   left to right direction

   rectangle "Local application" as app
   rectangle "Remote ECU" as remote

   package "S-CORE SOME/IP-SD Daemon" as daemon {
       component "SdFacade" as facade
       component "ServiceManagerAdapter" as adapter
       component "LG ServiceManager" as manager
       component "SdOnlyRouter" as router
       component "RoutingControlClient" as routing_client
   }

   component "Routing module" as routing
   component "IPolicyEnforcedSdFacade\nallow-all default or registered OEM implementation" as policy

   app --> facade : SD control requests
   facade --> adapter : posted client requests
   adapter --> manager : on_internal_message

   remote <--> router : SOME/IP-SD over UDP
   router --> manager : on_external_message
   manager --> router : ServiceRouter callbacks

   manager --> adapter : internal messages
   adapter --> facade : send_internal_message
   facade --> app : availability and subscription notifications

   router --> routing_client : routing commands
   routing_client --> routing : message_passing

   facade ..> policy : AuthorizeClientMessage
   router ..> policy : AuthorizeNetworkMessage: ingress and egress
   router ..> policy : AuthorizeRoute: routes and subscriptions
   @enduml


``SdOnlyRouter::on_message()`` parses the SD message and calls
``AuthorizeNetworkMessage()`` with the sender's IP address and advertised
endpoint information before reboot tracking or stack processing:

- **OEM-specific PEM registered**: it decides whether those addresses are
  authorized.
- **Allow-all default active**: it returns allow without checking the
  message against OEM policy.

The SD Daemon acts on the decision; the optional OEM-specific static library
owns the authorization logic.

``send_external_sd_message()`` currently sends through the unicast endpoint,
using ``target_address`` when supplied and ``multicast_address_`` otherwise.
The boolean multicast parameter is currently unused. For egress
authorization, the SD Daemon passes the effective destination to the policy
library; the library decides the authorization result.

Availability and subscription callbacks reach
``SdFacade::HandleServiceManagerMessage()`` via ``send_internal_message()``.
PEM checks the incoming messages that generate these callbacks at
``SdOnlyRouter::on_message()``, before stack processing:

- **Availability**: authorize incoming OfferService entries before the stack
  can generate availability callbacks.
- **Subscription**: authorize incoming SubscribeEventgroup and
  SubscribeEventgroupAck entries before the stack can generate subscription
  callbacks.

A denial drops only the affected entry and prevents callbacks resulting from
that entry; other authorized entries in the same datagram can still be
processed. Additional PEM checks occur in ``add_route()`` and
``add_subscribe_route()`` before routing setup, and in
``send_external_sd_message()`` before outgoing SD transmission.

3. Enforcement Points
---------------------


Authorization flow at a glance
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The runtime branches below are independent enforcement paths, not sequential
steps for a single request.

.. uml::

   @startuml
   title PEM authorization flow

   start
   :Composition root starts initialization;
   if (OEM implementation available and explicitly selected?) then (Yes)
     :Select OEM policy implementation;
   else (No)
     :Select allow-all default;
   endif
   :Inject the same selected policy into SdFacade and SdOnlyRouter;
   :Call service_discovery.Init();

   fork
     :Local client - application sends SD request;
     :SdFacade calls AuthorizeClientMessage;
     if (Allowed?) then (Yes)
       :Continue existing handling and update client state;
     else (No)
       :Drop request and report denial;
     endif
   fork again
     :Network ingress - receive and parse SD datagram;
     :Derive sender context;
     :Call AuthorizeNetworkMessage for each entry;
     :Remove denied entries and report each denial;
     if (All entries denied?) then (Yes)
       :Drop datagram;
     else (No)
       :Update reboot tracking and process authorized entries in LG ServiceManager;
     endif
   fork again
     :Network egress - LG ServiceManager prepares SD datagram;
     :Call AuthorizeNetworkMessage for each entry and destination;
     :Remove denied entries and report each denial;
     if (All entries denied?) then (Yes)
       :Drop datagram;
     else (No)
       :Transmit authorized entries;
     endif
   fork again
     :Route or subscription - LG ServiceManager emits callback;
     :SdOnlyRouter calls AuthorizeRoute;
     if (Allowed?) then (Yes)
       :Update route state and forward routing command;
     else (No)
       :Do not update state or forward command;
       :Reject or roll back interaction; prevent success notification;
     endif
   end fork
   stop
   @enduml

Cleanup remains subject to existing ownership and state rules: accepted local
state can be released, and expiry, disconnect, route removal, and shutdown
cleanup must remain possible. Incoming stop/NACK entries still require an
authorized peer/service relationship; outgoing cleanup messages follow the
egress authorization path.


3.1 Local client requests: SdFacade
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

**Proposed integration snippet**:

.. code-block:: cpp

   const auto context = MakeClientCheckContext(message);
   if (!policy_.AuthorizeClientMessage(context))
   {
       score::mw::log::LogWarn(kLogContext)
           << "PEM denied client" << client_id
           << "opcode" << static_cast<std::uint32_t>(message.opcode)
           << "service" << message.service << "instance" << message.instance;
       return;
   }

   auto& client = clients_[client_id];
   // Existing client-state handling and opcode switch continue here.

``MakeClientCheckContext`` carries the operation, local consume/provide role,
service, and instance; local client messages contain no remote IP.

3.2 Network ingress: SdOnlyRouter::on_message
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~


**Proposed integration flow** inside ``SdOnlyRouter::on_message()``, after
the existing successful SD message parsing (pseudocode):

.. code-block:: text

   if sender address is unavailable:
       log and drop the datagram

   for each entry in the parsed SD message:
       context = MakeIngressCheckContext(sender, entry, SD message)
       if policy_.AuthorizeNetworkMessage(context) allows the entry:
           retain the entry
       else:
           log the sender, service, instance, and denied entry type

   if at least one entry was denied and no entries remain:
       drop the datagram before reboot tracking or stack processing

   if any entries were denied:
       rebuild the SD message with only retained entries
       if rebuilding fails:
           log the error and drop the datagram

   update reboot tracking and pass the authorized message to the stack


``policy_`` is the injected ``IPolicyEnforcedSdFacade`` reference.
``MakeIngressCheckContext`` is a proposed SD Daemon-side helper that extracts
the ingress direction, observed sender IP, entry type, service/instance,
TTL, and advertised endpoints from the entry's associated options. It
performs no OEM-specific policy evaluation.

Authorization applies to each entry, not to the entire datagram or every
entry with the same service ID. A denied entry must not reach the stack;
authorized entries in the same datagram continue through normal processing.
If every entry is allowed, the original message can be used unchanged.
Rebuilding must preserve the message header and valid option references for
retained entries, including shared options, and update the encoded lengths.
Protocol validation still applies to the complete incoming datagram before
authorization.

.. list-table::
   :header-rows: 1

   * - Incoming entry
     - ACL relationship
   * - FindService
     - Remote consumer of a locally provided service
   * - OfferService, including TTL zero
     - Remote provider of a locally consumed service
   * - SubscribeEventgroup, including TTL zero
     - Remote consumer of a locally provided service
   * - SubscribeEventgroupAck, including TTL zero/NACK
     - Remote provider of a locally consumed service


The context distinguishes the observed sender from advertised endpoints so
the OEM-specific implementation can authorize both.

This concept assumes that the LG parser rejects unknown entry types and
unsupported options before the PEM hook. Valid wildcard FindService
identifiers are passed explicitly in the policy context and remain subject
to the registered PEM's authorization decision.

3.3 Network egress: SdOnlyRouter::send_external_sd_message
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~


Before transmitting, ``send_external_sd_message()`` applies the following
flow to each outgoing SD entry (pseudocode):

.. code-block:: text

   for each entry in the SD message:
       context = MakeEgressCheckContext(destination, entry, SD message)
       if policy_.AuthorizeNetworkMessage(context) allows the entry:
           retain the entry
       else:
           log the destination, service, instance, and denied entry type

   if at least one entry was denied and no entries remain:
       drop the datagram

   if any entries were denied:
       rebuild the SD message with only retained entries
       if rebuilding fails:
           log the error and drop the datagram

   transmit the authorized message

``MakeEgressCheckContext`` carries the egress direction, effective
destination, entry type, service/instance, TTL, and associated endpoint
information. For unicast, the effective destination is the peer; the
multicast destination is not treated as a peer. The selected policy
implementation decides whether to allow or deny each entry. Denied entries
are removed without suppressing authorized entries in the same datagram.
As on ingress, rebuilding must preserve the header and valid option references
for retained entries, including shared options, and update encoded lengths.
If every entry is allowed, transmit the original datagram unchanged. This
applies to periodic messages, retransmissions, acknowledgements, and cleanup
messages. The allow-all default permits them when no OEM implementation is
selected.

3.4 Route creation: SdOnlyRouter callbacks
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~


Before updating route state or forwarding routing commands, ``add_route()``
and ``add_subscribe_route()`` call the policy contract:

.. code-block:: cpp

   const auto context = MakeRouteCheckContext(
       service_id,
       instance_id,
       app_id,
       remote_tcp_address,
       local_tcp_port,
       remote_udp_address,
       local_udp_port);
   if (!policy_.AuthorizeRoute(context))
   {
       score::mw::log::LogWarn(kLogContext)
           << "PEM denied service route for app" << app_id
           << "service" << service_id << "instance" << instance_id;
       return false;
   }

Subscription callbacks use a subscription context and the same method:

.. code-block:: cpp

   const auto context = MakeSubscriptionRouteCheckContext(
       service_id,
       instance_id,
       app_id,
       address);
   if (!policy_.AuthorizeRoute(context))
   {
       score::mw::log::LogWarn(kLogContext)
           << "PEM denied subscription route for app" << app_id
           << "service" << service_id << "instance" << instance_id;
       return;
   }

``AuthorizeRoute`` is called before route-state updates or command forwarding.
Denial must also prevent a successful client/stack notification.

3.5 Cleanup and notifications
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~


Do not apply add-operation ACL rules blindly to cleanup. Allow an owning
local client to release/unsubscribe/stop its previously accepted state;
allow expiry, disconnect cleanup, route removals, and ``kShutdown`` to remove
existing state even if a new-operation check would deny it.

Incoming stop/NACK entries must still match an authorized peer/service
relationship; unauthorised senders must not remove another peer's state.
Outgoing cleanup messages are subject to the same egress policy decision;
existing SD Daemon state and ownership rules continue to govern cleanup.

Ingress denial must prevent availability notifications, subscription ACKs,
and automatic subscriptions derived from the denied entry, without
preventing processing of other authorized entries in the datagram.

4. Pluggable Policy and Static Library
--------------------------------------


Policy interface
~~~~~~~~~~~~~~~~


This document defines ``IPolicyEnforcedSdFacade`` as the SD Daemon-side policy
contract. The interface belongs to the
SD Daemon core and is declared in namespace ``score::someip::sd_daemon``.
“Facade” is part of its name: it is **not** a base class, replacement, or
wrapper for the LG ``SdFacade``. Instead, ``SdFacade`` and ``SdOnlyRouter`` call
this policy contract at their respective enforcement points. Its context is
stack-independent; the interface does not expose LG message or router types
to the OEM library.

The contract separates authorization by interaction type:

.. list-table::
   :header-rows: 1

   * - Method
     - Called by
     - Authorization point
   * - ``AuthorizeClientMessage(context)``
     - ``SdFacade``
     - Local client request, before client state changes
   * - ``AuthorizeNetworkMessage(context)``
     - ``SdOnlyRouter``
     - Network ingress before stack processing, and egress before transmission
   * - ``AuthorizeRoute(context)``
     - ``SdOnlyRouter``
     - Route or subscription setup, before state changes or command forwarding


Each method receives a typed policy context and returns whether the
interaction may proceed. The context must provide:

- Service and instance IDs.
- Explicit operation and ingress/egress/local/route direction.
- Local consume/provide role.
- Remote IP address, where available.
- Local/remote data ports where available, separate from the SD port.

Default implementation and initialization
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~


The SD Daemon core provides ``DefaultPolicyEnforcedSdFacade`` as the allow-all
implementation. Its ingress and egress authorization calls return allow
without checking senders, endpoints, or OEM-specific policy. This preserves
existing behavior when no OEM implementation is selected.

During initialization, the composition root selects exactly one policy
implementation: the default, or an OEM implementation when one is available
and explicitly selected. It passes a reference to that same instance to
``SdFacade`` and ``SdOnlyRouter`` before ``service_discovery.Init()``, because
initialization may itself invoke callbacks. Any use of the name
``RegisterPolicyEnforcedSdFacade()`` for this step means initialization-time
selection and injection; it does not imply a mutable global registry or
policy lookup on message paths. Linking an OEM library alone does not select
or activate its implementation.

The selected policy instance must outlive all facade/router processing,
including worker callbacks, and is not replaced after initialization. Its
implementation must be safe for concurrent policy calls from ingress and
egress processing and route callbacks.

Optional OEM-specific static library
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~


The SD Daemon owns the ``IPolicyEnforcedSdFacade`` contract, its allow-all default,
and the enforcement hooks. The OEM supplies an optional static library that
implements the contract; this concept does not prescribe that library's
internal structure or policy logic.

The SD Daemon core depends only on its contract and default implementation, not
on the OEM library. To enable OEM policy, the executable or composition
target links that library and the composition root explicitly selects and
injects its implementation during initialization. If it is not linked or
selected, the allow-all default remains active.


----
