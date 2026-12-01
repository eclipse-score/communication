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
- It catches every exception thrown by lg-someip, logs it and reports a failure instead. lg-someip reports errors
  with exceptions, S-CORE code does not use exceptions for error handling.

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
- All functions return ``false`` (``Stop()``: logs only) if lg-someip threw an exception.

Threads
"""""""

``OnInternalMessage`` and ``OnDisconnectedApplication`` are only called on the multiplexer thread of
``SDOnlyRouter``. The state machine processes received SOME/IP-SD messages and its timer on the same thread, so all
its inputs are serialized. Only route additions run on a worker thread of the state machine (``SomeipSvcConn``).

The state machine calls back into the ``ServiceRouter`` interface of ``SDOnlyRouter`` to send SOME/IP-SD messages,
to deliver messages to local clients (``send_internal_message``) and to report routes (``add_route``,
``add_subscribe_route``, ...).
