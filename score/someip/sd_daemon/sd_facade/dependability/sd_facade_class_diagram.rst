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

SD Facade Class Design
^^^^^^^^^^^^^^^^^^^^^^

``SdFacade`` serves the local clients of the SD daemon. It accepts their connections over
``score::message_passing`` (SD control protocol, service identifier ``someip_sd``), translates their requests
into SOME/IP-SD messages for the ``ServiceManager`` and translates the SOME/IP-SD messages of the
``ServiceManager`` for a client into notifications. It depends on the ``IServiceManager`` interface of the
``ServiceManager`` unit and on the ``IMessageLoop`` interface of ``SDOnlyRouter``, so that it is tested without
network or lg-someip state machine.

.. uml:: sd_facade_class_diagram.puml
   :align: center
   :alt: SD Facade Class Overview
   :width: 40%

.. uml:: sd_facade_class.puml
   :align: center
   :alt: SdFacade

``SdFacade::Start()`` returns ``score::cpp::expected_blank<score::os::Error>``.

Clients
"""""""

Every connection gets a client id, counting up from ``0x0101``, which is also the lg-someip application id: it is
the client part (upper 16 bits) of the request id of the SOME/IP-SD messages exchanged with the ``ServiceManager``.
A client learns its id with a ``kRegister`` request; any other request with reply is rejected. Messages that cannot
be decoded and notification opcodes sent by a client are logged and dropped; the connection is kept.

Per client, ``SdFacade`` keeps the available service instances, the requested subscriptions (with a flag whether
the subscribe was passed to the ``ServiceManager``) and the offered service instances with their version.

Behavior
""""""""

.. list-table::
   :header-rows: 1
   :widths: 30 70

   * - Input
     - Reaction
   * - ``kRequestService``
     - find service (TTL on)
   * - ``kReleaseService``
     - end the passed subscriptions of the instance (TTL 0), forget them, stop the find service (TTL 0)
   * - ``kSubscribe``
     - record the subscription; subscribe (TTL on) if the instance is available
   * - ``kUnsubscribe``
     - end the subscription (TTL 0) if it was passed, forget it
   * - ``kOfferService``
     - offer (TTL on) once per instance
   * - ``kStopOfferService``
     - stop the offer (TTL 0) with the offered version, only for own offers
   * - offer from the ``ServiceManager``
     - notify ``kAvailability``; when available, pass pending subscriptions; when unavailable, mark passed
       subscriptions as pending again and notify ``kSubscriptionState`` with flag 0
   * - subscribe acknowledgement from the ``ServiceManager``
     - notify ``kSubscriptionState`` (flag 1, or 0 for TTL 0)
   * - remote subscribe from the ``ServiceManager``
     - acknowledge it on behalf of the client if the client offers the instance
   * - client disconnect
     - stop all offers of the client, forget its state, report it to the ``ServiceManager``

Threads
"""""""

The ``score::message_passing`` callbacks only decode and post to the ``IMessageLoop``; the client state is only
accessed on the message loop (multiplexer) thread, on which also all calls to the ``ServiceManager`` happen. The
``ServiceManager`` calls the internal message handler synchronously from within its own processing; ``SdFacade``
posts the message again, so that it does not re-enter the ``ServiceManager``. Notifications are sent under the
lock that protects the connection table, so a disconnecting client is never notified.

Sequence
""""""""

.. uml:: sd_facade_subscribe_sequence.puml
   :align: center
   :alt: Subscription of a client
