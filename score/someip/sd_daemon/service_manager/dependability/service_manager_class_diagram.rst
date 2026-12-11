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

Service Manager Class Design
^^^^^^^^^^^^^^^^^^^^^^^^^^^^

The ``ServiceManager`` unit is the SOME/IP-SD state machine of the SD daemon. It is lg-someip's
``lgsomeip::ServiceManager`` (fetched as ``@lg_someip``, see ``third_party/lg_someip``), used unchanged
except for one bug fix patch. ``ServiceManagerAdapter`` wraps it towards the other units of the SD daemon:

- It implements ``IServiceManager`` (the ``OnMessage`` interface in the architecture), through which
  ``SDFacade`` passes the SOME/IP-SD messages of local clients and reports disconnected clients.
- It does not catch exceptions. lg-someip reports errors with exceptions, S-CORE code does not use exceptions for
  error handling; an exception thrown by lg-someip terminates the process.

.. uml:: service_manager_class_diagram.puml
   :align: center
   :alt: Service Manager Class Overview
   :width: 60%

.. uml:: i_service_manager_class.puml
   :align: center
   :alt: IServiceManager

.. uml:: service_manager_adapter_class.puml
   :align: center
   :alt: ServiceManagerAdapter

Behavior
""""""""

- ``Init()`` initializes the state machine, which initializes its ``ServiceRouter`` (``SDOnlyRouter``: sockets,
  multiplexer). ``Start()`` starts the multiplexer thread and the SD timer, ``Stop()`` stops them.
- ``OnInternalMessage(message)`` passes a SOME/IP-SD message of a local client to the state machine. The client id
  is the client part (upper 16 bits) of the request id. An empty message is rejected.
- ``OnDisconnectedApplication(client_id)`` removes the SOME/IP-SD state of a disconnected client.
- Only ``OnInternalMessage`` reports a failure, by returning ``false`` for an empty message.

Threads
"""""""

The SD daemon runs the SOME/IP-SD state machine without locking it from the outside: all inputs reach it on one
thread, the multiplexer thread of ``SDOnlyRouter``. ``OnInternalMessage`` and ``OnDisconnectedApplication`` are only
called on that thread. The state machine processes received SOME/IP-SD messages and its timer on the same thread, so
all its inputs are serialized. Only route additions run on a worker thread of the state machine (``SomeipSvcConn``),
which lg-someip starts for every new offer; it also sends the internal offer messages that follow a successful route
addition.

The state machine calls back into the ``ServiceRouter`` interface of ``SDOnlyRouter`` to send SOME/IP-SD messages,
to deliver messages to local clients (``send_internal_message``) and to report routes (``add_route``,
``add_subscribe_route``, ...).

.. list-table:: Threads and how access is synchronized
   :header-rows: 1
   :widths: 22 38 40

   * - Thread
     - Runs
     - Consistency
   * - ``score::message_passing`` threads
     - Callbacks of ``SDFacade`` for connect, disconnect and client messages
     - Only decode and ``Post``; the client state is never touched. The table of connections is protected by a
       mutex.
   * - Multiplexer thread
     - Posted tasks, received SD messages, the SD timer, all ``ServiceManager`` callbacks except ``add_route``
     - Single thread: the state machine, the client state of ``SDFacade`` and the reboot detection need no lock.
       Tasks run in the order they were posted.
   * - ``ServiceManager`` worker (``SomeipSvcConn``)
     - ``add_route`` and the internal offer messages after it
     - ``SDOnlyRouter`` protects its route bookkeeping with a mutex. Messages for clients only go through the
       internal message handler, which posts them onto the multiplexer thread.
   * - Any thread
     - ``Post``, ``SetInternalMessageHandler`` and ``RoutingControlClient::Send``
     - Task queue, handler and connection state are protected by their own mutexes. The routing control connection
       is fully ordered: the routing module applies the commands in the order they were sent.

The state machine's own lists (for example the available services, which the worker thread also reads and writes)
are protected by mutexes inside lg-someip.

.. uml:: service_manager_threads_sequence.puml
   :align: center
   :alt: Threads of the SD daemon

For the architecture of lg-someip, its ``ServiceManager`` and its ``Multiplexer``, see the lg-someip repository
(https://github.com/LGE-OSS/lg-someip), in particular ``docs/lgsomeip.md``.
