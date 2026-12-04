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
Module (PEM) into the LG-based SOME/IP-SD daemon. The PEM provides policy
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

The concept covers FindService, OfferService, SubscribeEventgroup, and
SubscribeEventgroupAck, including their stop/negative forms. It also covers
local service requests, offers, subscriptions, and the routing commands
derived from those interactions.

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

   package "S-CORE SOME/IP-SD daemon" as daemon {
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


``SdOnlyRouter::on_message()`` parses the SD message, updates
``RebootDetector``, then calls ``ServiceManager::on_external_message()``.
At the proposed ingress enforcement hook, the SD Daemon passes the sender's
IP address and advertised endpoint information to the registered PEM
interface before reboot tracking or stack processing:

- **OEM-specific PEM registered**: it decides whether those addresses are
  authorized.
- **Allow-all default active**: it returns allow without checking those
  addresses.

The SD Daemon acts on the decision; the optional OEM-specific static library
owns the authorization logic.

``send_external_sd_message()`` currently sends through the unicast endpoint,
using ``target_address`` when supplied and ``multicast_address_`` otherwise.
The boolean multicast parameter is currently unused. PEM must authorize
the **effective destination**, not infer it from that boolean alone.

Availability and subscription callbacks reach
``SdFacade::HandleServiceManagerMessage()`` via ``send_internal_message()``.
PEM checks the incoming messages that generate these callbacks at
``SdOnlyRouter::on_message()``, before stack processing:

- **Availability**: authorize incoming OfferService entries before the stack
  can generate availability callbacks.
- **Subscription**: authorize incoming SubscribeEventgroup and
  SubscribeEventgroupAck entries before the stack can generate subscription
  callbacks.

A denial drops the incoming message and prevents callbacks resulting from
that message. Additional PEM checks occur in ``add_route()`` and
``add_subscribe_route()`` before routing setup, and in
``send_external_sd_message()`` before outgoing SD transmission.

3. Enforcement Points
---------------------


3.1 Local client requests: SdFacade
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~


**Proposed integration snippet**:

.. code-block:: cpp

   void SdFacade::HandleClientMessage(
       const std::uint16_t client_id,
       const sd_control_protocol::Message& message) noexcept
   {
       if ((!sd_control_protocol::IsClientOpcode(message.opcode)) ||
           (message.opcode == Opcode::kRegister))
       {
           score::mw::log::LogWarn(kLogContext)
               << "Unexpected opcode" << static_cast<std::uint32_t>(message.opcode)
               << "from client" << client_id << "dropped";
           return;
       }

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
   }


``policy_`` represents the injected ``IPolicyEnforcedSdFacade`` reference.
``MakeClientCheckContext`` represents a proposed SD Daemon-side context helper
that carries the operation, local consume/provide role, service, and instance,
with no remote IP. It performs no OEM-specific policy evaluation.

.. list-table::
   :header-rows: 1

   * - Client opcode
     - Policy meaning
   * - ``kRequestService``, ``kSubscribe``
     - Local ECU is permitted to consume this service
   * - ``kOfferService``
     - Local ECU is permitted to provide this service
   * - ``kReleaseService``, ``kUnsubscribe``, ``kStopOfferService``
     - Remove an existing interaction owned by this client


Local control messages contain no remote IP; peer authorization takes place
at the network and routing enforcement hooks.

3.2 Network ingress: SdOnlyRouter::on_message
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~


**Proposed integration snippet** inside ``SdOnlyRouter::on_message()``, after
the existing successful SD message parsing:

.. code-block:: cpp

   const auto sender = endpoint->get_sender_address();
   if (sender == nullptr)
   {
       score::mw::log::LogWarn(kLogContext) << "SD message without sender address dropped";
       return;
   }

   for (auto& entry : sd_message->entries())
   {
       const auto context = MakeIngressCheckContext(*sender, entry, *sd_message);
       if (!policy_.AuthorizeNetworkMessage(context))
       {
           score::mw::log::LogWarn(kLogContext)
               << "PEM denied incoming SD message from" << sender->get_ip_address()
               << "service" << entry.get_service_id()
               << "instance" << entry.get_instance_id();
           return;
       }
   }

   const auto session =
       static_cast<std::uint16_t>(sd_message->get_request_id() & 0xFFFFU);
   const bool reboot = reboot_detector_.Update(
       sender->get_ip_address(),
       endpoint->get_socket()->get_src_address()->get_ip_address(),
       sd_message->get_reboot_flag(),
       session);

   // Existing reboot reporting and exception-contained on_external_message() call follow.


``policy_`` is the injected ``IPolicyEnforcedSdFacade`` reference.
``MakeIngressCheckContext`` is a proposed SD Daemon-side helper that extracts
the ingress direction, observed sender IP, entry type, service/instance,
TTL, and advertised endpoints from the entry's associated options. It
performs no OEM-specific policy evaluation.

Authorization is all-or-nothing: one denied entry drops the whole datagram,
including any allowed entries, before reboot tracking or stack processing.
The SD Daemon does not rebuild or partially forward the message.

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


**Proposed integration snippet**:

.. code-block:: cpp

   void SdOnlyRouter::send_external_sd_message(
       std::uint8_t* message,
       const std::size_t message_length,
       std::shared_ptr<lgsomeip::osabstraction::Address> target_address,
       bool)
   {
       if (unicast_endpoint_ == nullptr)
       {
           return;
       }

       const auto destination =
           (target_address != nullptr) ? target_address : multicast_address_;
       if ((destination == nullptr) || (message == nullptr))
       {
           score::mw::log::LogWarn(kLogContext) << "Invalid outgoing SD message or destination";
           return;
       }

       auto sd_message = lgsomeip::MessageBuilder::create<lgsomeip::SOMEIPSD>();
       if (!lgsomeip::MessageBuilder::build_message(
               *sd_message, message, static_cast<std::uint32_t>(message_length)))
       {
           score::mw::log::LogWarn(kLogContext) << "Malformed outgoing SD message dropped";
           return;
       }

       for (auto& entry : sd_message->entries())
       {
           const auto context =
               MakeEgressCheckContext(*destination, entry, *sd_message);
           if (!policy_.AuthorizeNetworkMessage(context))
           {
               score::mw::log::LogWarn(kLogContext)
                   << "PEM denied outgoing SD message to" << destination->get_ip_address()
                   << "service" << entry.get_service_id()
                   << "instance" << entry.get_instance_id();
               return;
           }
       }

       unicast_endpoint_->send_message(message, message_length, destination);
   }


``policy_`` is the injected ``IPolicyEnforcedSdFacade`` reference.
``MakeEgressCheckContext`` is a proposed SD Daemon-side helper that carries the
egress direction, effective destination, entry type, service/instance, TTL,
and associated endpoint information. It distinguishes the configured SD
multicast destination from a unicast peer and performs no OEM-specific
policy evaluation.

Every entry is checked before transmitting the original buffer. One denial
drops the whole datagram. Every outgoing SD message reaching
``send_external_sd_message()`` receives the same PEM check, regardless of why
LG generated it, including:

- Periodic FindService or OfferService messages.
- Retransmissions.
- Subscription acknowledgements.
- StopOfferService or unsubscribe messages.

Automatically generated messages do not bypass PEM. Cleanup messages follow
the cleanup policy described in Section 3.5.

.. list-table::
   :header-rows: 1

   * - Outgoing entry
     - ACL relationship
   * - FindService
     - Local consumption; for unicast, authorize the remote provider
   * - OfferService
     - Local provision; for unicast, authorize the remote consumer
   * - SubscribeEventgroup
     - Authorized remote provider of a consumed service
   * - SubscribeEventgroupAck
     - Authorized remote consumer of a provided service


All outgoing SD messages must pass through the PEM egress check before
network transmission.

3.4 Route creation: SdOnlyRouter callbacks
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~


**Proposed integration snippet** inside ``SdOnlyRouter::add_route()``, before
the existing local/remote service branches:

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

   // Existing branches update local_services_ or remote_services_ and call Forward().


**Proposed integration snippet** inside
``SdOnlyRouter::add_subscribe_route()``, before the existing local/remote
subscription branches:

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
           << "service" << service_id << "instance" << instance_id
           << "event" << event_id << "eventgroup" << event_group_id;
       return;
   }

   // Existing branches compose the subscription command and call Forward().


``policy_`` is the injected ``IPolicyEnforcedSdFacade`` reference.
``MakeRouteCheckContext`` and ``MakeSubscriptionRouteCheckContext`` are proposed
SD Daemon-side helpers that carry the route operation, local consume/provide
role, service/instance, and available endpoints/ports. The application ID is
used by the helpers to determine the role, not passed as an OEM policy input.
They perform no OEM-specific policy evaluation.

.. list-table::
   :header-rows: 1

   * - Callback branch / command
     - Required authorization
   * - ``add_route``, ``app_id != 0`` / ``kAddLocalService``
     - Local provision and configured local data port
   * - ``add_route``, ``app_id == 0`` / ``kAddRemoteService``
     - Remote provider IP/data port for a consumed service
   * - ``add_subscribe_route``, local app, no address / ``kAddLocalSubscription``
     - Local consumption plus the previously authorized remote service
   * - ``add_subscribe_route``, remote address / ``kAddRemoteSubscription``
     - Remote consumer IP/data port for a provided service


For local subscriptions, the callback supplies no remote address. The
SD Daemon provides the remote service endpoint in the policy context passed
to ``AuthorizeRoute()``.

The snippets place authorization before route-state updates and command
forwarding. The ``return false`` in ``add_route()`` is a proposed rejection
signal whose handling must be confirmed against LG's callback contract.
Because ``add_subscribe_route()`` returns void, a late denial also requires
consistent stack/client rejection handling; suppressing the command alone
must not result in a successful subscription notification or ACK.

3.5 Cleanup and notifications
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~


Do not apply add-operation ACL rules blindly to cleanup. Allow an owning
local client to release/unsubscribe/stop its previously accepted state;
allow expiry, disconnect cleanup, route removals, and ``kShutdown`` to remove
existing state even if a new-operation check would deny it.

Network stop/NACK entries still require an authorized peer/service
relationship; unauthorised senders must not remove another peer's state.
Outgoing cleanup is tied to previously authorized interactions.

Ingress denial must prevent availability notifications, subscription ACKs,
and automatic subscriptions derived from the denied message. A late route
denial needs consistent client/stack state, not just a dropped IPC command.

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
implementation. Its authorization methods return allow without checking
senders, endpoints, or OEM-specific policy. This preserves existing behavior
when no OEM implementation is selected.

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
implementation must be safe for policy calls from both the multiplexer
thread and the ServiceManager worker thread used by ``add_route()``.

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
