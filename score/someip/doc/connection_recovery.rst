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

Connection Recovery Concept
===========================

.. note::
   This is a concept (draft). It describes the current behavior and proposes changes; none of the proposed changes
   is implemented yet.

Scope
-----

The SOME/IP element uses two ``score::message_passing`` connections, named after the protocol they carry:

.. list-table::
   :header-rows: 1
   :widths: 16 28 28 28

   * - Link
     - Client side
     - Server side
     - Service identifier / protocol
   * - SD control link
     - Application: ``SdClient`` in the mw::com SOME/IP binding (``ServiceDiscoveryClient``)
     - SD daemon: ``SdFacade``
     - ``someip_sd``, SD control protocol (``score/someip/sd_control_protocol``)
   * - Routing control link
     - SD daemon: ``RoutingControlClient`` fed by ``SdOnlyRouter``
     - SOME/IP event module: ``RoutingManager`` (Linux process, QNX io-sock module)
     - ``someip_routing_module``, routing control protocol (``score/someip/routing_control_protocol``)

The *SOME/IP event module* is the component implemented in ``score/someip/routing_module`` (named routing module in
the code). On QNX it runs as io-sock module, on Linux as a standalone process.

This concept answers three questions for both links:

#. How do both sides proceed while it is broken?
#. How is consistent state restored afterwards, and can messages (for example service discovery messages) be
   replayed for that?

Three restart scenarios are considered: the restart of an application, of the SD daemon and of the SOME/IP event
module.

Out of scope: loss of the SOME/IP network itself, which SOME/IP-SD covers with TTLs, and the LoLa data path between
applications and the SOME/IP event module, which has its own recovery.

.. uml:: connection_recovery_overview.puml

Fault Model
-----------

.. list-table::
   :header-rows: 1
   :widths: 30 35 35

   * - Fault
     - Example
     - Visible through
   * - Peer process terminates
     - Crash, ``SIGKILL``, restart by the launch manager, io-sock restart on QNX
     - SD control link: application terminates → SD daemon (``SdFacade``) gets ``DisconnectCallback``; SD daemon
       terminates → application (``SdClient``) gets ``kStopping``/``kStopped`` with ``kClosedByPeer``.
       Routing control link: SD daemon terminates → SOME/IP event module (``RoutingManager``) gets
       ``DisconnectCallback``; SOME/IP event module terminates → SD daemon (``RoutingControlClient``) gets
       ``kStopping``/``kStopped`` with ``kClosedByPeer``
   * - Transport error on a live connection
     - Unexpected ``errno``, corrupted framing, ``ENOMEM``; both processes keep running
     - Client side (application ``SdClient``, SD daemon ``RoutingControlClient``): ``kStopped`` with ``kIoError`` or
       ``kClosedByPeer``, ``Send()`` error. Server side (SD daemon ``SdFacade``, SOME/IP event module
       ``RoutingManager``): ``DisconnectCallback``
   * - Message lost without disconnect
     - SD control link: send queue of the application (``SdClient``) full, ``Notify()`` error in the SD daemon
       (``SdFacade``). Routing control link: command queue of the SOME/IP event module (``RoutingManager``,
       ``kCommandQueueCapacity``) full
     - Only a log entry in the component that drops the message today
   * - Connection refused by a running server
     - Routing control link: SOME/IP event module (``RoutingManager``) rejects a second connection of the SD daemon
       (``EBUSY``) while the old one is still registered. SD control link: connection limit of the SD daemon
       (``SdFacade``) reached
     - Client (SD daemon ``RoutingControlClient`` or application ``SdClient``): ``kReady`` followed by ``kStopped``
       right away
   * - Stall of a peer or of message_passing
     - Deadlock in a callback, blocked engine thread, blocked message loop in the application, the SD daemon or the
       SOME/IP event module
     - Not visible on the transport; the connection stays ``kReady`` for both ``SdClient`` and
       ``RoutingControlClient``
   * - Protocol version mismatch
     - Application and SD daemon, or SD daemon and SOME/IP event module, built with a different protocol version
     - SD control link: SD daemon (``SdFacade``) rejects ``kRegister`` of the application (``SdClient``) with
       ``EINVAL``. Routing control link: ``Decode()`` fails in the SOME/IP event module (``RoutingManager``), the
       command is discarded with a log entry
   * - Peer started later than its client
     - SOME/IP event module started after the SD daemon; SD daemon started after the application
     - Routing control link: SD daemon (``RoutingControlClient``) stays in ``kStarting``. SD control link:
       application (``SdClient``) stays in ``kStarting``; its first API call fails after the 1 s wait

``message_passing`` delivers messages reliably and in order while a connection is ``kReady``
(``fully_ordered`` is set on both links). It neither buffers nor replays messages across a reconnect. A connection
that reaches ``kStopped`` can be revived with ``Restart()``; the connect attempt is retried while the server is
missing (``ECONNREFUSED``, ``ENOENT``, ``EAGAIN``) with a delay starting at 50 ms and growing up to 5 s
(``score/message_passing/client_connection.cpp``).

Current Behavior
----------------

SD Control Link: Application and SD Daemon
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

SD daemon side (``SdFacade``):

* Every connection gets a new client id (``next_client_id_``); the ``ClientState`` (available instances,
  subscriptions, offers) is keyed by this id.
* ``OnDisconnect`` posts ``HandleClientDisconnect``: stop offers (TTL 0) are sent for all offers of the client, its
  state is erased and ``ServiceManager::OnDisconnectedApplication`` is called. lg-someip then sends a stop
  subscribe (TTL 0) for the subscriptions of the client and drops its find requests. A terminated application is
  therefore cleaned up.
* Client ids are taken from a ``std::atomic<std::uint16_t>`` counter starting at ``0x0101`` and are never reused.
* A failing ``Notify()`` (availability, subscription state) is only logged.

Application side (``SdClient``):

* The connection is created lazily by the first API call (``EnsureConnected``) and waits up to 1 s for ``kReady``,
  then registers with a blocking ``SendWaitReply`` without timeout.
* On ``kStopping``/``kStopped`` the connection is dropped and ``registered_`` is cleared. The next API call
  reconnects.

Routing Control Link: SD Daemon and SOME/IP Event Module
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

SOME/IP event module side (``RoutingManager``):

* Only one SD daemon connection is accepted; a second one is rejected with ``EBUSY``.
* ``OnDisconnect`` clears the command queue and enqueues ``RemoveAll``. It distinguishes an announced shutdown
  (``kShutdown``) from an unexpected disconnect only in the log. A restarted SD daemon therefore always starts with an
  empty SOME/IP event module.
* A full command queue discards the command with a log entry.

SD daemon side (``RoutingControlClient``, ``SdOnlyRouter``):

* ``main.cpp`` connects with a 2 s timeout; the connection keeps retrying in ``kStarting`` in the background.
  Commands are dropped until it is ``kReady``.
* Once ``kReady`` was left, "Connection to the routing module lost, routing commands are dropped from now on" is
  logged. ``Restart()`` is never called.
* ``SdOnlyRouter`` keeps only the keys of local services, remote services and local subscribers, not the complete
  commands (endpoints, ports, events, fields). Remote subscriptions are not kept.

Gaps
^^^^

.. list-table::
   :header-rows: 1
   :widths: 8 16 76

   * - ID
     - Link
     - Gap
   * - G1
     - SD control
     - After a reconnect, ``SdClient`` does not send ``kRequestService`` again for active searches. A new search for
       the same target does not send it either, because the target is already searched locally.
   * - G2
     - SD control
     - ``SdClient`` keeps ``available_`` after a disconnect. Search handlers are not told that instances are gone,
       although the SOME/IP event module withdrew the LoLa instances (``RemoveAll``).
   * - G3
     - SD control
     - Offers and subscriptions are not sent again; the subscription state handler is not told that subscriptions are
       lost. ``SdClient`` does not even store offers and subscriptions.
   * - G4
     - SD control
     - The reconnect is only triggered by the next API call; an application that offered and subscribed at startup
       stays disconnected forever.
   * - G5
     - SD control
     - ``SendWaitReply`` for ``kRegister`` has no timeout (TODO in ``sd_client.cpp``) and must not be used from a
       message_passing callback, which blocks a proactive reconnect from the state callback.
   * - G6
     - SD control
     - A failed ``Notify()`` in ``SdFacade`` silently desynchronizes the client.
   * - G7
     - Routing control
     - ``RoutingControlClient`` never reconnects after the SOME/IP event module restarted.
   * - G8
     - Routing control
     - Commands produced while disconnected (also before the first connect) are lost; the daemon cannot replay them,
       because it does not keep the complete commands.
   * - G9
     - Routing control
     - A full ``RoutingManager`` command queue silently desynchronizes both sides.
   * - G10
     - SD control
     - Application restart race: ``OnMessage`` and ``OnDisconnect`` post to the message loop from message_passing
       threads. If the ``kOfferService`` of the restarted instance is handled before the disconnect of the old
       instance, the stop offer sent for the old client id can withdraw the new offer.
   * - G11
     - SD control
     - The client id counter wraps around after 65279 connections (crash loops, reconnects). The ids then collide
       with the lg-someip application ids below ``0x0101`` and with ids still in use; ``connections_`` silently
       overwrites the entry of a live client.
   * - G12
     - SD control
     - ``ServiceManager::on_disconnected_application`` erases the whole service id from its available service list,
       so other instances of the same service offered by other applications are forgotten as well.
   * - G13
     - SD control
     - A broken connection of a running application is handled like its termination: its offers are stopped and its
       subscriptions dropped towards the network, so remote consumers lose their subscriptions although the
       application and its LoLa provider keep running.
   * - G14
     - Routing control
     - Every disconnect triggers ``RemoveAll``. A broken connection with a running SD daemon interrupts the complete
       data path until the resync is done.
   * - G15
     - SD control, Routing control
     - A stall (``kReady`` without progress) is not detected: ``SendWaitReply`` has no timeout and there is no
       liveness check.
   * - G16
     - SD control, Routing control
     - ``Restart()`` resets the connect retry delay to 50 ms. A connection that a running server closes right away
       (``EBUSY``, connection limit) is restarted in a tight loop unless the user adds its own backoff.
   * - G17
     - SD control
     - A protocol version mismatch is retried with every API call instead of being reported as a configuration error.
   * - G18
     - Routing control
     - While the SOME/IP event module is gone, the SD daemon keeps offering local services and subscribing to remote
       eventgroups. Remote consumers stay subscribed to offers whose data path does not exist.
   * - G19
     - SD control, Routing control
     - The state containers (``searches_`` in ``SdClient``, ``ClientState`` in ``SdFacade``, the sets of
       ``SdOnlyRouter``) are unbounded standard containers that allocate at runtime.

Design Principles
-----------------

P1 - Detect with the transport, no protocol heartbeat
   Termination of a peer is reported by the OS (socket EOF on Linux, peer closed on QNX) and surfaces as
   ``kClosedByPeer`` or ``DisconnectCallback``. Both links are local IPC between processes of the same ECU, so a
   heartbeat adds no detection capability for crashes. A stall of a peer or of message_passing itself is not visible
   on the transport; it is detected by the platform health monitoring of the supervised process, optionally
   supported by a liveness probe (see `message_passing Failures`_).

P2 - Reconcile state instead of replaying a message log
   All messages on both links are add/remove pairs of state (offer, search, subscription, route). After a reconnect
   the client side sends the *current* state as a snapshot of add messages. The snapshot is bounded by the
   configuration, idempotent and free of obsolete add/remove pairs, while a message log grows without bound and
   carries stale client ids.

P3 - The client side owns the intent and re-applies it
   The server side of each link derives its state from its client and drops it on disconnect (already implemented
   on both links). The client side keeps the intent independent of the connection state and replays it on every new
   connection: the application on the SD control link, the SD daemon on the routing control link. When the owner of
   the intent restarts itself, the intent is lost with the process; the server side only cleans up, and the new
   instance builds the intent again by its normal startup.

P4 - Fail loud
   A message that cannot be delivered while the connection is ``kReady`` converts into a connection break
   (``Stop()`` on the client, ``RequestDisconnect()`` on the server). The break is then repaired by the regular resync
   path, so no separate repair path for silent loss is needed and no sequence numbers are required.

P5 - Fail safe towards consumers
   While the state is unknown, remote service instances are reported as not available and subscriptions as lost.
   This matches the data path: the SOME/IP event module withdraws all LoLa instances when the SD daemon disconnects.

message_passing Failures
------------------------

message_passing can fail while both processes keep running. The transport does not tell a broken connection apart
from a terminated peer, and some failures do not surface at all. This section defines how each failure is detected
and classified; the reactions per link follow in the link sections.

Detection and Classification
^^^^^^^^^^^^^^^^^^^^^^^^^^^^

.. list-table::
   :header-rows: 1
   :widths: 30 30 12 28

   * - Failure
     - Detected by
     - Class
     - Reaction
   * - Peer process terminated: the process at the other end of the link has exited (crash, ``SIGKILL``, restart by
       the launch manager, io-sock restart on QNX). SD control link: the application or the SD daemon. Routing
       control link: the SD daemon or the SOME/IP event module
     - Client side (``SdClient``, ``RoutingControlClient``): ``kStopping``/``kStopped`` with ``kClosedByPeer``.
       Server side (``SdFacade``, ``RoutingManager``): ``DisconnectCallback``. The pid check shows that the peer
       process no longer exists
     - Crash
     - Restart scenario: immediate cleanup on the server side, reconnect and resync on the client side
   * - Connection broken, peer running: message_passing closes the connection although both processes are still
       alive, for example after an unexpected ``errno``, corrupted framing or ``ENOMEM`` in the client or server
       connection of either link
     - Client side (``SdClient``, ``RoutingControlClient``): ``kStopped`` with ``kClosedByPeer`` or ``kIoError``.
       Server side (``SdFacade``, ``RoutingManager``): ``DisconnectCallback``. The pid check shows that the peer
       process still exists
     - IPC break
     - Reconnect with own backoff and resync; optionally keep the state for a grace period (Option B of each link)
   * - Message not delivered while ``kReady``: the connection stays up but a single message is lost. SD control
       link: send queue of ``SdClient`` full (16 queued sends), ``Notify()`` of ``SdFacade`` fails. Routing control
       link: send queue of ``RoutingControlClient`` full (64 queued sends), command queue of ``RoutingManager`` full
       (``kCommandQueueCapacity``)
     - ``Send()`` error in ``SdClient`` or ``RoutingControlClient``; error passed to the reply callback of
       ``SdClient``; ``Notify()`` error in ``SdFacade``; full command queue in ``RoutingManager``
     - IPC break (P4)
     - ``Stop()`` on the client, ``RequestDisconnect()`` on the server, then as above
   * - Connection refused by a running server: the server accepts the transport connection and closes it right
       away. Routing control link: ``RoutingManager`` rejects a second connection of the SD daemon with ``EBUSY``
       while the old one is still registered. Either link: connection limit of ``SdFacade`` or ``RoutingManager``
       reached
     - Client side (``SdClient``, ``RoutingControlClient``): ``kStopped`` right after ``kReady``
     - Transient
     - Own backoff before ``Restart()`` (fixes G16), escalation after ``T_escalate``
   * - Server not reachable: the server process is not started yet or does not listen on its service identifier.
       SD control link: SD daemon missing (``someip_sd``). Routing control link: SOME/IP event module missing
       (``someip_routing_module``)
     - Client side (``SdClient``, ``RoutingControlClient``) stays in ``kStarting``; message_passing retries the
       connect on ``ECONNREFUSED``, ``ENOENT`` or ``EAGAIN``
     - Peer not started or not listening
     - message_passing connect retry; escalation after ``T_escalate``
   * - Permission or protocol version mismatch: the client is not allowed to connect, or both sides were built with a
       different protocol version. SD control link: application and SD daemon. Routing control link: SD daemon and
       SOME/IP event module
     - Permission: client side (``SdClient``, ``RoutingControlClient``) gets ``kStopped`` with ``kPermission``.
       Version, SD control link: ``SdFacade`` rejects ``kRegister`` with ``EINVAL``. Version, routing control link:
       ``Decode()`` error in ``RoutingManager``
     - Configuration error
     - ``Failed``: no retry, error reported (fixes G17)
   * - Stall: a process stops making progress while its connections stay ``kReady``, for example a deadlock in a
       message_passing callback, a blocked engine thread of message_passing, or a blocked message loop of the SD
       daemon or poll loop of the SOME/IP event module
     - Missed health monitoring checkpoint of the stalled process; optional liveness probe (``SdClient`` towards
       ``SdFacade``, ``RoutingControlClient`` towards ``RoutingManager``) without answer within ``T_probe``
     - Stall
     - ``Stop()`` and reconnect; the health monitoring restarts the stalled process

Crash or IPC Break
^^^^^^^^^^^^^^^^^^

The server side classifies a disconnect by checking whether the peer process still exists, using the pid from
``IServerConnection::GetClientIdentity()`` (``kill(pid, 0)`` on Linux, the process entry on QNX). Within the short
grace period a pid reuse is not relevant. Without such a check, the reconnect within the grace period is the
signal: a peer that does not reconnect in time is treated as terminated.

Backoff and Escalation
^^^^^^^^^^^^^^^^^^^^^^

* ``Restart()`` resets the connect retry delay to 50 ms. The client therefore keeps its own backoff for restarts after
  a connection that was closed right after ``kReady`` (50 ms, growing up to 5 s), reset only after a successful
  resync.
* If a link is not synchronized again within ``T_escalate`` or breaks more than ``N_breaks`` times per minute, the
  client reports it to the platform health monitoring. On the routing control link, the SD daemon terminates only if
  the SOME/IP event module is reachable but the synchronization keeps failing, so the launch manager restarts it
  (SD daemon restart scenario). If the SOME/IP event module is not reachable, a restart of the SD daemon does not
  help: it stays suspended (see `SOME/IP Event Module Crash`_) and reports. ``SdClient`` cannot restart the SD
  daemon; it reports the error and stays in ``Lost``.

Stall Detection
^^^^^^^^^^^^^^^

* The SD daemon reports health monitoring checkpoints from its message loop and from the message_passing callbacks;
  the SOME/IP event module from its poll loop. A missed checkpoint restarts the process.
* Optional liveness probe, only while the link is idle:

  * SD control link: new request ``kPing`` sent with ``SendWithCallback``; ``SdClient`` needs a timer for
    ``T_probe``, because message_passing has no reply timeout.
  * Routing control link: the protocol has no replies (``RoutingManager`` rejects requests with ``ENOTSUP``).
    The SD daemon sends ``kPing`` and the SOME/IP event module answers with a ``Notify()``, which the existing
    notify callback of ``RoutingControlClient`` receives.

.. uml:: connection_recovery_ipc_failure_client_activity.puml

.. uml:: connection_recovery_ipc_failure_server_activity.puml

SD Control Link: Application and SD Daemon
------------------------------------------

Detection
^^^^^^^^^

``SdClient`` evaluates the state callback: ``kStopping``/``kStopped`` with ``kClosedByPeer`` or ``kIoError``, or a
failing ``Send()`` (P4), enter the state ``Lost``. ``kPermission`` and ``kShutdown`` enter ``Failed`` without retry.
On the daemon side, the existing ``OnDisconnect`` handling remains unchanged.

Session State Machine of SdClient
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

.. uml:: connection_recovery_sd_client_states.puml

* ``SdClient`` gets an *intent registry*: the searches (exists as ``searches_``), the offers and the subscriptions.
  API calls update the registry first; they are sent only while ``Synced``.
* In ``Lost``, ``available_`` is cleared, every search handler is called with its remaining (empty) instances and the
  subscription state handler is called with ``acknowledged == false`` for every subscription (fixes G2, P5).
* ``Restart()`` is called from the ``kStopped`` callback as long as the registry is not empty (fixes G4). The
  message_passing connect retry provides the backoff while the daemon is missing; after a connection that was closed
  right after ``kReady``, ``SdClient`` waits its own backoff before ``Restart()`` (fixes G16).
* Registration uses ``SendWithCallback`` (``max_async_replies`` is already 1), so it can run from the ``kReady``
  callback and never blocks (fixes G5).
* The resync is done in the registration reply callback while holding the intent mutex, in this order: offers,
  searches, subscriptions (fixes G1, G3). Offers come first so that remote consumers see them as early as possible.
  The order of searches and subscriptions does not matter, because ``SdFacade`` keeps a subscription pending until
  the service instance is available.
* API calls during ``Connecting``, ``Registering`` and ``Resyncing`` succeed once the registry is updated and are
  delivered by the resync (*accept and record*).

Sequence: SD Daemon Restart
^^^^^^^^^^^^^^^^^^^^^^^^^^^

The termination of the SD daemon breaks the SD control link and the routing control link at the same time. The
routing control link needs no replay in this case, because both the restarted daemon and the SOME/IP event module
start with empty state. The network side recovers through SOME/IP-SD itself.

.. uml:: connection_recovery_sd_daemon_restart_sequence.puml

SD Daemon Side
^^^^^^^^^^^^^^

* ``kRequestService`` for an instance that the ServiceManager already knows as available shall be answered with
  ``kAvailability`` immediately, so a resync after a client-only reconnect does not wait for the next cyclic offer.
* A failing ``Notify()`` calls ``RequestDisconnect()`` on the connection (P4, fixes G6). The client resyncs and
  receives the current availability again.

Protocol Changes
^^^^^^^^^^^^^^^^

None are required. Optional, for diagnostics: the ``kRegister`` reply carries a daemon epoch (for example a random
value drawn at daemon start) in the otherwise unused ``minor`` field, so the application can log whether it
reconnected to a restarted daemon or to the same one.

Reaction to an IPC Break
^^^^^^^^^^^^^^^^^^^^^^^^

The application and the SD daemon keep running; only their connection is broken.

Option A - Treat it like a restart (baseline)
   ``SdFacade`` cleans up as for a terminated application, ``SdClient`` enters ``Lost``, reconnects and resyncs.
   Simple, no protocol change, but the offers flap towards the network and remote consumers have to subscribe again
   (G13).

Option B - Grace period and resume (proposed)
   * ``SdFacade`` checks whether the client process still exists. If it does, it keeps the ``ClientState`` and the
     SOME/IP-SD state for ``T_linger``, shorter than the offer and subscription TTLs (for example 1 s).
   * ``SdClient`` enters ``Suspect`` instead of ``Lost``: availability is kept, no handler is called. It reconnects
     and sends ``kRegister`` with its previous client id and the daemon epoch.
   * If the daemon still holds that client id with the same epoch, it replies with the same id and ``flag`` 1
     (resumed). The daemon marks all entries of the client as unconfirmed, the client sends its intent registry,
     followed by the new request ``kResyncDone``. The daemon withdraws the unconfirmed entries, notifies the current
     availability and subscription states and replies to ``kResyncDone``; the client then drops the availability
     that was not confirmed. The order of ``Notify()`` before ``Reply()`` on one connection has to be verified.
   * Otherwise (new id, other epoch, ``T_linger`` expired) the client runs ``Lost`` and the normal resync.
   * Fixes G13: no flapping towards the network for an IPC break shorter than ``T_linger``.

Protocol extension for Option B: ``kRegister`` request with ``client_id`` (previous id, 0 for new) and ``minor``
(daemon epoch), reply with ``flag`` (1 = resumed); new opcodes ``kResyncDone`` and, for the optional probe,
``kPing``.

Application Restart
-------------------

The restart of an application (crash, termination, update) breaks only its own SD control link. Unlike the SD daemon
restart, the owner of the intent is gone: there is nothing to resync. The SD daemon cleans up and the new instance
connects with a fresh ``SdClient``, gets a new client id and offers, searches and subscribes again by its normal
startup.

Cleanup
^^^^^^^

The existing cleanup on ``OnDisconnect`` covers the SOME/IP side:

* Offers: stop offer (TTL 0) to the network and ``kRemoveLocalService`` to the SOME/IP event module, which releases
  held samples, unsubscribes and destroys its ``GenericProxy`` on the provider skeleton. Remote consumers drop their
  subscriptions.
* Subscriptions: stop subscribe (TTL 0) and ``kRemoveLocalSubscription`` when the application was the last local
  subscriber. The LoLa instance of the remote service stays offered as long as the remote service is available.
* Searches: the find requests of the client are removed.

The LoLa data path between the application and the SOME/IP event module recovers through LoLa itself.

An offer is withdrawn immediately, not after a grace period: during the restart the LoLa provider is gone, so a
remote consumer could not receive notifications anyway (P5).

.. uml:: connection_recovery_application_restart_sequence.puml

Proposed Changes
^^^^^^^^^^^^^^^^

* ``SdFacade`` keeps the owning client id per offered service instance. ``HandleClientDisconnect`` and
  ``kStopOfferService`` stop an offer only while the client still owns it (fixes G10). A second offer of an
  instance that is owned by another client is rejected and logged.
* Client ids are allocated as the lowest free id from ``0x0101`` and released in ``HandleClientDisconnect``. When no
  id is free, ``OnConnect`` rejects the connection (fixes G11).
* ``on_disconnected_application`` removes only the instances provided by the application (fix in lg-someip,
  fixes G12).

Routing Control Link: SD Daemon and SOME/IP Event Module
--------------------------------------------------------

Detection
^^^^^^^^^

* SOME/IP event module: unchanged, ``OnDisconnect`` triggers ``RemoveAll``.
* SD daemon: ``RoutingControlClient`` reports ``kStopped`` with ``kClosedByPeer`` or ``kIoError``, or a failing
  ``Send()`` (P4), to ``SdOnlyRouter`` by posting a task to the message loop and calls ``Restart()`` (fixes G7). It
  does not restart after ``kShutdown`` or after the daemon requested its own shutdown.

Route Table
^^^^^^^^^^^

``SdOnlyRouter`` keeps the complete last add command per key, updated by ``add_route``, ``remove_route``,
``add_subscribe_route`` and ``remove_subscribe_route`` independent of the connection state (fixes G8):

.. list-table::
   :header-rows: 1
   :widths: 30 35 35

   * - Entry
     - Key
     - Stored command
   * - Local service
     - service, instance
     - ``kAddLocalService`` with local port, events, fields, major
   * - Remote service
     - service, instance
     - ``kAddRemoteService`` with remote endpoint, local port, events
   * - Local subscription
     - service, instance, event (with the set of subscribed client ids)
     - ``kAddLocalSubscription``
   * - Remote subscription
     - service, instance, event, remote endpoint
     - ``kAddRemoteSubscription``

Removing a service also removes its subscriptions, mirroring the SOME/IP event module. The table size is bounded by
the configured service instances and ``kMaxEvents``.

Resync
^^^^^^

On ``kReady`` the resync task runs on the message loop thread and sends the snapshot in dependency order: local
services, remote services, local subscriptions, remote subscriptions. Live commands are produced on the same thread,
so they always follow the snapshot. With Option A below, no reset command is needed: a new connection always meets an
empty SOME/IP event module, because the SOME/IP event module runs ``RemoveAll`` on every disconnect. This matters
because ``AddLocalService`` for an existing instance is rejected by ``TxHandler``.

Sequence: SOME/IP Event Module Restart
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

.. uml:: connection_recovery_event_module_restart_sequence.puml

Flow Control
^^^^^^^^^^^^

The snapshot may exceed the client send queue (``max_queued_sends`` 64) or the SOME/IP event module command queue
(``kCommandQueueCapacity`` 256).

* Both queues shall be dimensioned for the worst-case snapshot of the configuration; the SD daemon checks this when
  it loads the configuration.
* The resync is paced: it sends at most a chunk of the client queue size and continues in a later message loop task.
* A full SOME/IP event module queue calls ``RequestDisconnect()`` instead of discarding the command (P4, fixes G9).
  The SD daemon then resyncs again after the connect retry delay, which avoids a tight loop.

Reaction to an IPC Break
^^^^^^^^^^^^^^^^^^^^^^^^

The SD daemon and the SOME/IP event module keep running; only their connection is broken. The SOME/IP-SD state
towards the network is not affected, only the data path depends on the reaction.

Option A - Treat it like a restart (baseline)
   ``RemoveAll`` on disconnect, reconnect and full replay of the route table. No protocol change, but the data path
   is interrupted and the LoLa instances of remote services are withdrawn until the resync is done (G14).

Option B - Grace period and mark and sweep (proposed)
   * On a disconnect without ``kShutdown``, ``RoutingManager`` keeps all routes for ``T_grace`` (for example 1 s) and
     keeps forwarding. If no new connection is synchronized within ``T_grace``, it runs ``RemoveAll``. The pid check
     only shortens this for a terminated SD daemon.
   * The SD daemon starts every connection with the new command ``kSyncBegin``, sends the route table snapshot and
     ends it with ``kSyncEnd``.
   * ``kSyncBegin`` marks all routes as unconfirmed. An add command for an existing route with the same parameters
     confirms it without touching LoLa (no new skeleton, no new proxy); with other parameters it replaces it.
     ``kSyncEnd`` removes the routes that are still unconfirmed.
   * A restarted SD daemon sends an empty or smaller snapshot, so stale routes are removed by the sweep; a fresh
     SOME/IP event module is empty, so the sweep does nothing.
   * Fixes G14: no interruption of the data path for an IPC break shorter than ``T_grace``.

Reconnect while the old connection is still registered: ``RoutingManager`` accepts only one connection and rejects
the new one with ``EBUSY`` until it processed the old disconnect. It shall replace the old connection when the new
client has the same pid, and ``RoutingControlClient`` uses its own backoff (fixes G16).

Protocol extension for Option B: new opcodes ``kSyncBegin``, ``kSyncEnd`` and, for the optional probe, ``kPing``
answered by a ``Notify()``.

Effects on the Data Path
^^^^^^^^^^^^^^^^^^^^^^^^

* While the SOME/IP event module is gone, LoLa consumers see the remote service instances as not offered and no
  SOME/IP notifications are sent or received.
* SOME/IP-SD towards remote peers is not interrupted for an outage shorter than ``T_grace``; remote consumers only
  see a gap in the notifications. A longer outage suspends the SOME/IP side (see `SOME/IP Event Module Crash`_).
* After the resync, remote subscriptions to fields receive the initial value again.

SD Daemon Crash
^^^^^^^^^^^^^^^

Detection:

.. list-table::
   :header-rows: 1
   :widths: 30 70

   * - Who
     - How
   * - Launch manager
     - Process exit (signal or exit code), restart according to its recovery action
   * - SOME/IP event module
     - ``DisconnectCallback`` without a preceding ``kShutdown``; the SD daemon pid no longer exists
   * - Applications
     - ``SdClient``: ``kClosedByPeer`` on the SD control link
   * - Remote peers
     - No more cyclic offers and subscription renewals, expiry of the TTLs; after the restart reboot flag and
       restarted session id

Reaction:

* SOME/IP event module: ``RemoveAll`` immediately for a terminated pid; without a pid check after ``T_grace``. LoLa
  instances of remote services are withdrawn and the TX paths stopped, so LoLa consumers see the services as not
  available (P5). Keeping the data path longer is of no use: the restarted daemon announces its reboot, and remote
  peers drop their subscriptions anyway.
* Applications: ``Lost``, reconnect and resync on the SD control link.
* Restarted SD daemon: starts with empty state, connects to the SOME/IP event module (with Option B: ``kSyncBegin``,
  empty snapshot, ``kSyncEnd``), and fills its route table again from the resync of the applications and the
  offers of remote peers.
* Remote peers: detect the reboot, drop the old state, find and subscribe again.
* Crash loop: restart policy of the launch manager; ``SdClient`` reports after ``T_escalate``.

The complete flow is shown in `Sequence: SD Daemon Restart`_.

SOME/IP Event Module Crash
^^^^^^^^^^^^^^^^^^^^^^^^^^

Detection:

.. list-table::
   :header-rows: 1
   :widths: 30 70

   * - Who
     - How
   * - Launch manager
     - Linux: process exit; QNX: exit of io-sock (see below)
   * - SD daemon
     - ``RoutingControlClient``: ``kClosedByPeer``; on QNX additionally errors on its SOME/IP-SD UDP sockets
   * - Applications as LoLa consumers
     - The LoLa provider of the remote service instances (the SOME/IP event module) is gone
   * - Applications as LoLa providers
     - The LoLa consumer (``GenericProxy`` of the SOME/IP event module) is gone; LoLa releases its resources
   * - Remote peers
     - Nothing on the SOME/IP-SD level; only the notifications of local providers are missing

The client side cannot tell a crash from an IPC break (``IClientConnection`` exposes no peer pid) and does not need
to: reconnect and resync work for an empty SOME/IP event module and, with Option B, for one that kept its routes.

Reaction (Linux):

* The launch manager restarts the SOME/IP event module.
* ``RoutingControlClient`` restarts with its own backoff; ``SdOnlyRouter`` keeps updating the route table and replays
  it on ``kReady`` (`Sequence: SOME/IP Event Module Restart`_).
* Data path gating (fixes G18): if the routing control link is not synchronized within ``T_grace``, the SD daemon
  suspends its SOME/IP side. It stops its local offers (TTL 0), withdraws its subscriptions to remote eventgroups and
  reports remote instances as not available and subscriptions as lost to the applications. The intents of the
  applications and the route table are kept. After the resync the SD daemon offers and subscribes again. This way
  the SD daemon announces only what the data path can serve.

Reaction (QNX): the SOME/IP event module runs inside the address space of io-sock, so its crash terminates io-sock
with all sockets of all processes. The SD daemon treats the fatal errors on its UDP sockets as a reason to terminate.
The launch manager restarts io-sock with the module and the SD daemon, which leads to the SD daemon restart scenario;
remote peers detect the reboot.

Escalation: if the SOME/IP event module is not back within ``T_escalate``, the SD daemon reports it to the platform
health monitoring and stays suspended.

Can Service Discovery Messages Be Replayed?
-------------------------------------------

Yes, but the useful form of replay is the replay of the current state, not of a message history.

.. list-table::
   :header-rows: 1
   :widths: 25 45 30

   * - Option
     - Assessment
     - Decision
   * - Replay of a message log (journal of all sent messages)
     - Unbounded growth or complex compaction, replays obsolete add/remove pairs, client ids change with every
       connection, duplicates are rejected (``AddLocalService``).
     - Rejected
   * - Replay of a state snapshot (intent registry, route table)
     - Bounded by the configuration, idempotent towards a server that starts empty, simple to test.
     - Proposed for the SD control link and the routing control link
   * - SOME/IP-SD towards the network
     - Soft state by design: offers are repeated cyclically, subscriptions are renewed before their TTL expires, a
       ``FindService`` is answered with a unicast offer. A restarted SD daemon announces the reboot with the reboot
       flag and a restarted session id; remote peers drop their old state, and ``RebootDetector`` does the same for
       remote peers. Persisting SD state across a daemon restart would contradict the reboot semantics.
     - No replay needed, nothing persisted
   * - Record and replay of SD traffic for tests and diagnostics
     - Captured SOME/IP-SD traffic (for example pcap) injected into the SD daemon reproduces field issues in the SD
       end-to-end tests.
     - Optional, test tooling only

Replay Buffer
^^^^^^^^^^^^^

The client side of each link buffers what it replays. The buffer holds state, not messages, and its size is limited
for memory and replay time.

* Coalescing: one entry per key. An add overwrites the entry (for example a remote subscription renewed every TTL
  cycle), a remove deletes it, an add and a remove while disconnected cancel out. The size depends on the
  configuration, not on the outage duration or the message rate.
* No message queue while disconnected: only the table changes; the replay is generated from it after the reconnect.
* Fixed capacity, preallocated at startup from the configuration; no allocation at runtime or on the replay path
  (fixes G19). The capacity is checked when the configuration is loaded.

.. list-table::
   :header-rows: 1
   :widths: 20 15 45 20

   * - Buffer
     - Where
     - Upper bound of entries
     - Entry size (wire)
   * - Intent registry
     - ``SdClient``
     - Offers, searches and subscriptions of the application, limited by ``kMaxIntents`` per client
     - 16 bytes
   * - ``ClientState``
     - ``SdFacade``
     - ``kMaxIntents`` times the maximum number of clients (64 in ``ServerConfig``)
     - 16 bytes
   * - Route table
     - ``SdOnlyRouter``
     - Configured service instances; local subscriptions: events of the subscribed remote services; remote
       subscriptions: events of the local services times ``kMaxRemoteSubscribers``
     - 22 bytes plus 2 bytes per event and field, at most 278 bytes

* Overflow: the new entry is rejected and reported (API error, subscribe NACK to a remote subscriber, log entry and
  counter). An existing entry is never evicted, because that would silently lose state.
* Pacing: the replay sends at most ``N_chunk`` entries per message loop iteration, limited by the free space of the
  transport queues (``SdClient`` 16, ``RoutingControlClient`` 64 queued sends, ``RoutingManager`` 256). A cursor over
  the ordered table avoids a second buffer: live changes update the table; changes behind the cursor are sent at
  once, the ones ahead of it are covered by the replay.
* Budget: the worst-case replay time (entries divided by ``N_chunk``, times the loop cycle) must stay below
  ``T_grace`` for Option B; this limits the table size in the configuration.
* SD daemon to application: notifications are not buffered while an application is disconnected; after the resume
  the SD daemon sends the current availability and subscription states from its tables.

Timing
------

.. list-table::
   :header-rows: 1
   :widths: 40 60

   * - Phase
     - Duration
   * - Detection of a terminated peer
     - Immediately when the OS reports the closed connection
   * - Reconnect
     - Restart of the peer plus the connect retry delay (50 ms, growing up to 5 s)
   * - Resync
     - Proportional to the snapshot size; local IPC only
   * - Remote availability after an SD daemon restart
     - Unicast answer to ``FindService``, at the latest the next cyclic offer of the remote peer
   * - Remote subscriptions after an SD daemon restart
     - After the remote peer received the offer of the restarted daemon and subscribed again
   * - Remote subscriptions after an application restart
     - After the restarted provider offered again and the remote consumer subscribed to the new offer
   * - SOME/IP side suspended after an event module crash
     - ``T_grace`` after the loss of the routing control link
   * - Data path after an event module restart (Linux)
     - Restart of the module plus connect retry plus resync; remote consumers subscribe again if the SOME/IP side was
       suspended

Requirement Candidates
----------------------

#. ``SdClient`` shall keep offers, searches and subscriptions independent of the connection state.
#. ``SdClient`` shall report all remote instances as not available and all subscriptions as lost when the connection
   to the SD daemon is lost.
#. ``SdClient`` shall reconnect without an API call as long as it holds an offer, search or subscription.
#. ``SdClient`` shall send all offers, searches and subscriptions after every successful registration.
#. ``SdFacade`` shall close a client connection whose notification cannot be delivered.
#. ``RoutingControlClient`` shall reconnect after an unexpected loss of the connection to the SOME/IP event module.
#. ``SdOnlyRouter`` shall keep the complete routing state independent of the connection state and send it after every
   connect.
#. ``RoutingManager`` shall close the connection instead of discarding a command when its queue is full.
#. ``SdFacade`` shall stop an offer only while the client that sends the stop or disconnects still owns it.
#. ``SdFacade`` shall never assign a client id that is in use or below ``0x0101``.
#. Both clients shall wait an own, growing backoff before ``Restart()`` after a connection closed right after
   ``kReady``.
#. Both clients shall report a link that is not synchronized within ``T_escalate`` to the platform health monitoring.
#. ``SdClient`` shall enter ``Failed`` on a protocol version mismatch.
#. ``SdFacade`` and ``RoutingManager`` shall keep the state of a disconnected but running peer for a grace period and
   reconcile it with the following resync (Option B).
#. The SD daemon and the SOME/IP event module shall report health monitoring checkpoints from their message loops.
#. The SD daemon shall suspend its offers and subscriptions towards the network while the routing control link is not
   synchronized for longer than ``T_grace`` and resume them after the resync.
#. The SD daemon shall terminate on fatal errors of its SOME/IP-SD sockets.
#. The SOME/IP event module shall remove all routes immediately when the SD daemon terminated without ``kShutdown``.
#. All replay buffers shall have a fixed capacity derived from the configuration, reject new entries on overflow and
   be replayed in chunks of at most ``N_chunk``.

Verification
------------

* Unit tests with fake message_passing connections: resync order and content for ``SdClient`` and ``SdOnlyRouter``,
  notifications in ``Lost``, no restart after ``kPermission``, closing on queue overflow, offer ownership with a
  disconnect handled after the offer of the next instance, client id reuse after many connections.
* SD end-to-end tests (``//score/someip/test:linux_sd_e2e_test``, ``//score/someip/test:qnx_sd_e2e_test``): terminate
  a providing and a consuming application, the SD daemon and the SOME/IP event module during active offers and
  subscriptions (``kill -9`` on Linux, ``slay -f`` on QNX), restart them and check that remote services are found
  again and notifications flow again in both directions. Restart the applications also immediately and repeatedly.
* Fault injection for message_passing failures with both processes running: close the connection socket inside the
  process (Linux, for example with ``gdb`` or a test hook), make ``Send()``/``Notify()`` fail, block the message loop
  or a callback to provoke a stall, and use a mismatching protocol version. Check classification, backoff,
  escalation, grace period and that no offer flaps towards the network for an IPC break shorter than the grace
  period.
* SOME/IP event module crash: kill the module on Linux and check that the SD daemon suspends its offers and
  subscriptions after ``T_grace`` and resumes them after the restart; terminate io-sock on QNX (QEMU) and check that
  the SD daemon terminates and the system recovers through the SD daemon restart scenario.
* Buffer limits: fill all tables to their capacity, check the rejection on overflow and measure the worst-case
  replay time against ``T_grace`` and the memory use.

Open Points
-----------

* Verify that lg-someip answers an internal ``FindService`` for a known remote offer immediately.
* Verify that the SD daemon sets the reboot flag and restarts the session id after its own restart.
* Verify that lg-someip calls ``remove_subscribe_route`` with the id of a disconnected application, so
  ``SdOnlyRouter`` drops it from its local subscribers; otherwise ``kRemoveLocalSubscription`` is never sent after the
  restarted instance unsubscribes.
* Verify whether a stop subscribe of one application in ``on_disconnected_application`` also unsubscribes the
  eventgroup towards the network while other local applications are still subscribed.
* Decide whether *accept and record* replaces the current *fail fast* result of ``SdClient`` API calls when the SD
  daemon is not reachable.
* Check the SD daemon behavior on fatal socket errors after an io-sock restart on QNX.
* Verify that a crash of the SOME/IP event module terminates io-sock on QNX, and how the launch manager restarts
  io-sock with the module and the SD daemon in the right order.
* Verify the LoLa behavior when the SOME/IP event module crashes as provider (proxies of the applications) and as
  consumer (resources of the provider skeletons of the applications).
* Check how the SOME/IP event module can check the pid of the SD daemon inside io-sock on QNX.
* Define ``T_linger``, ``T_grace``, ``T_probe``, ``T_escalate`` and ``N_breaks`` relative to the configured SOME/IP-SD
  TTLs and the health monitoring cycle.
* Define ``kMaxIntents``, ``kMaxRemoteSubscribers`` and ``N_chunk`` and the memory budget of the SD daemon and the
  io-sock module.
* Decide whether Option A or Option B is implemented first; Option A is a subset of Option B.
