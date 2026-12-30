QNX Dispatch Engine Unit Design
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Scope and Responsibility
~~~~~~~~~~~~~~~~~~~~~~~~

This design slice elaborates the existing ``qnx_dispatch_engine`` unit.
It describes observed QNX implementation behavior, not a new decomposition,
public contract, or safety acceptance. The selected scope is ownership,
dispatch-thread lifecycle, resource-manager adapters and native callbacks,
client endpoint/pulse handling and transport, command scheduling, and owner cleanup.

``QnxDispatchEngine`` implements ``ISharedResourceEngine`` for the common
client and provides concrete resource-manager services to the QNX server.
``DispatchChannel``, ``DispatchThreadRunner``, ``BlockingCallLimiter``,
``TimedCommandQueueDriver`` and ``TimedCommandQueue`` remain implementation
classes in this design, not new architectural units. The queue
implementation is also used by the Unix Domain engine. ``QnxResourcePath``
and ``NonAllocatingFuture`` are supporting dependencies; platform factories
and concrete server behavior remain outside this slice.

.. _qnx-dispatch-engine-class-view:

Class View and Ownership
~~~~~~~~~~~~~~~~~~~~~~~~

.. uml:: qnx_dispatch_engine_class_diagram.puml

The class view selects resource ownership and lifecycle/scheduling declarations
rather than the complete C++ API. The engine owns its moved ``OsResources``
adapters, client/server channels, one client runner, a server-runner vector,
blocking limiter, command driver, client timer handle, protocol receive
buffer ``posix_receive_buffer_``, endpoint-index storage and native
callback tables. The caller-supplied memory resource is borrowed and must
outlive the members using it. A ``DispatchChannel`` owns its dispatch handle
and side-channel connection. Each runner borrows a channel and OSAL adapters
and owns only its native dispatch context and thread. All server runners
reference the same server channel; their vector is reserved before startup.

The intrusive endpoint and command lists do not own their entry storage.
Consumers retain their entries and callback captures for the relevant
registration/dispatch lifetime. Owner cleanup removes registrations; it does
not prevent another submission for the same owner.
The nested ``ResourceManagerServer`` retains shared engine ownership on behalf
of a concrete server. Factories and client connections also retain shared
engine ownership; destroying one factory is not engine shutdown.

.. _qnx-dispatch-engine-configuration:

Construction Configuration
~~~~~~~~~~~~~~~~~~~~~~~~~~

``EngineConfig`` carries the borrowed memory resource, logger,
``server_thread_count`` (default 1) and ``client_enabled`` (default true).
The memory/logger overloads delegate using those default role settings.
QNX creates the client channel, timer and worker only when the client flag
is true, and creates the shared server channel and N server workers only
when the count is positive. Disabling both roles logs a fatal error and
terminates. Disabled server attachment returns ``ENOSYS``.

``IsClientEnabled`` reports whether the client channel was initialized.
``QnxDispatchClientFactory`` checks this at construction and logs a fatal error
before terminating if the client role is disabled. Client-only engines remain
valid factory inputs.

These are resource-construction choices, not a uniform disabled-operation
admission layer: client transport and command methods do not all check the
client flag before using their resources. This view does not invent a safe
error result for every unsupported disabled-role call.

The same configuration type is accepted by ``UnixDomainEngine``. That backend
rejects counts greater than 1 and the neither-role configuration, but always
starts one shared poll worker. Its role flags do not supply the QNX channel
separation or general disabled-role entry checks. Both backends use the
command driver without moving client implementation into the engine libraries.

.. _qnx-dispatch-engine-buffers:

Receive Buffer Ownership
~~~~~~~~~~~~~~~~~~~~~~~~

Client and server receive storage are distinct:

* ``posix_receive_buffer_`` belongs to the engine's client transport.
  ``RegisterPosixEndpoint`` grows it to accommodate the endpoint receive bound
  plus the protocol-code byte. ``ReceiveProtocolMessage`` reads into it and
  returns a borrowed payload span after that byte; it does not allocate a
  server receive buffer.
* ``DispatchThreadRunner::Start`` calls ``dispatch_context_alloc`` on its
  borrowed channel and stores the allocation in ``context_pointer_``.
  Each server runner has its own native receive workspace for dispatch and
  resource-manager callbacks. ``InitServerChannel`` configures buffering
  before these allocations. ``AwaitStop`` frees an individual context only
  after joining its worker; shared channel ownership is separate.
* Queued replies and notifications in the concrete server connection are a
  third kind of storage, owned by the server unit. They are neither the
  client receive vector nor the native dispatch receive workspace.

.. _qnx-dispatch-engine-resource-manager:

Resource-Manager Adapters
~~~~~~~~~~~~~~~~~~~~~~~~~

.. uml:: qnx_dispatch_engine_resource_manager_class_diagram.puml
   :caption: Native connection handling: :ref:`qnx-dispatch-engine-native-callbacks`.

The engine's nested abstract classes bridge native QNX handles and concrete
server behavior. They are internal implementation adapters, not additional
public interfaces or architectural units.

``ResourceManagerServer`` privately embeds ``extended_dev_attr_t``, retains a
shared engine, and initializes ``resmgr_id_`` to ``-1``. ``Start`` forwards to
``StartServer`` on its caller's thread. Under the shared server channel mutex, the
engine attaches the path with its connect/I/O tables and the server as the
native handle. An attachment failure returns its OS error. Success records
the attachment ID, then initializes the native attributes with
``S_IFNAM | 0666``. ``Stop`` forwards to ``StopServer``; a non-``-1`` attachment
is detached under the same mutex with ``_RESMGR_DETACH_CLOSE``. A detach failure
logs a fatal error and terminates; the ID is reset only after success.
The base destructor has no implicit ``Stop`` call.
``ProcessConnect`` is supplied by the concrete server.

Successful native detach waits for connection callouts such as ``io_open``,
but outstanding I/O can defer native OCB closure beyond that return.
After releasing the shared attachment mutex, ``StopServer`` waits for this
listener's ``connection_count_`` to reach zero under ``connections_mutex_``
and ``connections_closed_``. The wait also applies to repeated stopping after
the attachment ID has already been reset. It does not hold an attribute lock,
join the engine workers, or serialize their application callbacks.

``ResourceManagerConnection`` privately embeds ``iofunc_ocb_t`` and initializes
its receive ID and select/ping events to zero. ``AttachConnection`` forwards
the supplied connection OCB and server attributes to ``iofunc_ocb_attach``.
It reserves a listener connection count before native publication and rolls
that reservation back on attachment failure. ``io_close_ocb`` releases a count
only after ``ProcessDisconnect`` completes, including concrete destruction and
application disconnect delivery. Notification occurs while the count mutex
is held; releasing that mutex is the close handler's last server access.
This counts OCB lifetimes rather than file descriptors or individual I/O calls.
The engine does not allocate a concrete connection. ``GetServer`` follows the native
OCB attribute binding through ``OcbToServer``, rather than retaining another
shared engine pointer. ``OcbToConnection`` and ``ResmgrHandleToServer`` recover
the other corresponding adapters at native callback entry points.

The inherited ``events_mutex_`` protects ``rcvid_``, ``select_event_`` and
``ping_event_`` through publication and each native event-delivery call.
It is separate from the concrete connection's outgoing FIFO mutex.

The concrete server connection supplies ``ProcessInput``,
``ProcessReadRequest``, ``HasSomethingToRead``, and ``ProcessDisconnect``.
The engine calls these private virtual hooks as the adapter's friend;
connection allocation, reply/notification storage, application callbacks, and
concrete connection lifetime remain in the server unit.

.. _qnx-dispatch-engine-lifecycle:

Engine Construction and Destruction
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

``EngineConfig`` carries the borrowed memory resource, logger,
``max_message_size`` (default 2048 bytes), ``server_thread_count`` (default one)
and ``client_enabled`` (default true). The size describes user-provided
client-to-server payloads, excluding the protocol code and native header.
Legacy memory-resource/logger constructors delegate to the same configuration.
The engine logs and terminates before native setup if adding
``sizeof(io_write_t) + 1`` would exceed the signed 32-bit QNX receive extent.

.. uml:: qnx_dispatch_engine_lifecycle_activity.puml
   :caption: Runner procedures: :ref:`qnx-dispatch-engine-runner-lifecycle`.

Construction initializes the limiter to N-1 holders for a positive server
count, validates enabled roles, and configures the native callback tables.
For an enabled client, it creates the client channel, initializes pulse
bindings and the monotonic timer, then starts the client runner.
For an enabled server, it creates the shared server channel, configures
resource-manager buffering through a null-path attachment, reserves the
runner vector and starts each emplaced runner with its own context.
Channel creation and ``InitClientChannel``/``InitServerChannel`` execute on
the constructing caller. Checked setup failures log and terminate;
there is no recoverable initialization result.

``resmgr_attr.msg_max_size`` is the greater of 2088 bytes (the preserved native
minimum) and ``max_message_size + sizeof(io_write_t) + 1``. It sizes the full
receive workspace before ``dispatch_context_alloc``, not just user payloads.
Configure the engine to cover every server's ``ServiceProtocolConfig.max_send_size``
before construction; subsequent server configuration cannot enlarge this workspace.
This setting is not a new per-service admission check and does not affect client
reply/notification storage or Unix Domain receive sizing.

Destruction calls ``RequestStop`` on every server runner before awaiting any
``AwaitStop`` join. A quit pulse on the shared channel can reach any waiting
worker; no particular runner is selected by the pulse's native handle.
After all server joins, the engine destroys that channel. If the client
channel exists, it destroys the timer, stops/joins the client runner, then
destroys the client channel. Member destruction follows these operations.
Timer destruction and runner/channel teardown OSAL results are unchecked. This view does
not establish a finite destruction deadline or permission to destroy the
engine from one of its own callback threads.

.. _qnx-dispatch-engine-runner-lifecycle:

Runner Caller-Side Lifecycle
~~~~~~~~~~~~~~~~~~~~~~~~~~~~

.. uml:: qnx_dispatch_engine_runner_activity.puml
   :caption: Independently executing worker: :ref:`qnx-dispatch-engine-runner-dispatch`.

Every action in this view runs on the startup or stopping caller, not on the
worker thread. The borrowed channel must already be created.
``Start`` holds ``thread_mutex_`` across the non-null-context duplicate-start
check, native context allocation and worker creation.
Creating ``std::thread`` launches the separate worker activity; it is not an
inline call to ``RunOnThread``. The caller restores its signal mask, releases
the startup mutex, and returns without waiting for dispatch work.

Startup temporarily blocks SIGTERM in the creating thread so the worker
inherits the blocked mask, then restores the creator's old mask. The signal
setup calls have unchecked results. Dispatch setup failures handled by
``ValueOrTerminate`` or ``IfUnexpectedTerminate`` log and terminate.

``RequestStop`` sends one quit pulse through the borrowed channel if this
runner has a context, without joining. ``AwaitStop`` joins an initialized
runner, frees its context/workspace and clears ``context_pointer_``; it does
not send another pulse. ``Stop`` composes those two procedures, and the
runner destructor calls ``Stop``. None destroys the channel or takes the
startup mutex for stopping, and no join timeout is supplied. Duplicate active
startup is guarded; concurrent stopping and restart after stopping remain
unqualified.

``DispatchChannel::Create`` uses its own mutex for a duplicate-handle check,
dispatch creation, side connection and quit-pulse attachment. The quit
callback's handle is null because the calling runner is identified through
thread-local state. ``SendQuitPulse`` has no result check or join.
``Destroy`` is a no-op for a null handle; otherwise it detaches the side
connection, destroys the handle and clears the pointer without checking OS
results. Its caller must already have joined every referencing runner.
The handle/coid query accessors are const lvalue-qualified in C++, and
mutable mutex access is lvalue-only.

.. _qnx-dispatch-engine-runner-dispatch:

Runner Worker-Thread Dispatch
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

.. uml:: qnx_dispatch_engine_dispatch_activity.puml
   :caption: Caller-side lifecycle: :ref:`qnx-dispatch-engine-runner-lifecycle`; server request handlers: :ref:`qnx-dispatch-engine-native-callbacks`; client pulse handlers: :ref:`qnx-dispatch-engine-client-pulses`.

This view begins in the newly created thread's lambda. The worker acquires and
releases ``thread_mutex_`` before entering ``RunOnThread``; startup's lock makes
the assignment of ``thread_`` precede dispatch. ``RunOnThread`` sets the
thread-local ``t_current_runner_`` to this runner. The loop retries a failed
``dispatch_block`` and invokes ``dispatch_handler`` after a successful block,
using that runner's ``context_pointer_``. The handler result is unchecked.

Dispatch invokes registered callbacks on this worker. The quit-pulse callback
uses the thread-local runner, not a native handle naming another worker,
to set its ``quit_flag_``. The loop exits and the worker returns, allowing
``AwaitStop`` to complete. Client-runner
callbacks handle timer, select, and connection-death pulses. Server-runner
callbacks handle resource-manager requests through the engine's native tables.
This worker-dispatch path does not move callbacks to the thread that called
``Start`` or ``Stop``.

.. _qnx-dispatch-engine-native-callbacks:

Native Resource-Manager Callbacks
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

.. uml:: qnx_dispatch_engine_connection_callbacks_activity.puml
   :caption: Worker context: :ref:`qnx-dispatch-engine-runner-dispatch`; adapter definitions: :ref:`qnx-dispatch-engine-resource-manager`.

``SetupResourceManagerCallbacks`` initializes native default tables and
overrides the following five entries. The server attachment passes those tables
to native dispatch; callbacks receive the server dispatch context's message
workspace, not ``posix_receive_buffer_``.

.. list-table:: Native Callback Routing and Guards
   :header-rows: 1
   :widths: 24 76

   * - Table entry and handler
     - Observed engine behavior
   * - ``connect_funcs_.open`` / ``io_open``
     - Recover the server from its native handle and lock its attributes.
       An ``iofunc_open`` error unlocks and returns immediately. Otherwise call
       ``ProcessConnect`` under that lock, unlock, and return its result.
       The concrete callback can use ``AttachConnection`` to bind an OCB.
   * - ``io_funcs_.write`` / ``io_write``
     - Propagate ``iofunc_write_verify`` errors; reject unsupported xtype
       with ``ENOSYS``, an absent protocol-code byte with ``EBADMSG``, and a
       payload exceeding the received message portion with ``EMSGSIZE``.
       With multiple server workers, release the server-wide attribute lock
       around ``ProcessInput`` and reacquire it afterward. With one worker,
       retain it to serialize input against detach-triggered disconnects for
       other connections of the same listener. Pass the code and borrowed payload in that call. Its boolean
       result is ignored; the handler acknowledges the byte count with ``EOK``.
   * - ``io_funcs_.read`` / ``io_read``
     - Propagate ``iofunc_read_verify`` errors and reject unsupported xtype
       with ``ENOSYS``. A zero-byte request returns zero read bytes and
       ``_RESMGR_NPARTS(0)``. Other requests delegate to ``ProcessReadRequest``
       and return its result.
   * - ``io_funcs_.msg`` / ``io_msg``
     - Accept only the private sticky-select manager ID, otherwise ``ENOSYS``.
       Fetch the event-registration message with ``resmgr_msgget``; log and
       return a fetch error or ``EBADMSG`` for a short message. Store receive
       ID and select/ping events under ``events_mutex_``, release that mutex,
       then query ``HasSomethingToRead``. If data is pending, take the event
       mutex again through select-event delivery. Publishing before the FIFO
       query prevents a lost wakeup; not holding the event mutex across that
       query avoids inversion with the concrete send mutex. Delivery is unchecked.
   * - ``io_funcs_.close_ocb`` / ``io_close_ocb``
     - Attempt a select-event delivery under the event mutex, release it,
       lock attributes, detach the OCB,
       unlock, and call ``ProcessDisconnect``. Then release the listener's
       connection count and notify closure waiters under its mutex before
       returning ``EOK``. No OCB access follows ``ProcessDisconnect``.
       Event delivery, attribute-lock/unlock, and detach results are unchecked.

The open/close activity elaborates connection dispatch. The other three
handlers' guards and delegation are described in the table rather than
separate activities. An engine-level callback return does not imply a new
application delivery or disconnection guarantee.

.. _qnx-dispatch-engine-native-concurrency:

Native I/O and Close Concurrency
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The tested QNX SDK keeps a native binding use for the complete I/O group,
including its synthesized ``lock_ocb``/``unlock_ocb`` callouts. For the same
OCB, ``io_close_ocb`` does not enter while a read, write or message group is
live. This also covers entry before attribute locking and the tail after
attribute unlocking. Attribute locking is not that lifetime reference.
The close callout may destroy its OCB; no later native I/O use is admitted.

Different OCBs have independent lifetimes. Detach can invoke an idle OCB's
close callout on its own caller while another OCB's input callback is active.
That overlap is permitted with multiple workers. Native attribute mutations
remain protected by the shared attribute lock, and event/FIFO state belongs
to the respective connections. Applications must synchronize shared callback
captures; no general multiworker callback order is promised.
For a one-worker listener, retaining the input attribute lock makes the other
OCB's native detach wait before invoking its disconnect hook. This preserves
callback serialization for that listener, not engine-wide serialization
across different listeners.

Read or message groups can overlap a write callback for the same OCB while
multiworker input has released its attribute lock. Native binding lifetime
still excludes close, but does not serialize those I/O groups. Event
publication and ``Reply``/``Notify`` signaling therefore share
``events_mutex_``. The event-publication cases below distinguish ordinary client
ordering from unsolicited signaling and accepted re-registration.
These data locks do not establish arbitrary application-held pointer lifetime
or resolve the independent single-reply-record reuse question.

These are SDK-specific native runtime observations and implementation
synchronization, not complete scheduling qualification or QNX unit analysis.

.. _qnx-dispatch-engine-event-publication:

Event Publication and Signaling
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

``events_mutex_`` serializes publication of ``rcvid_``, ``select_event_`` and
``ping_event_`` with their use by ``Reply``, ``Notify`` and the native close
wakeup. It protects more than ``sigev_notify != SIGEV_NONE`` checks: the receive
ID and complete stored event must remain consistent through ``MsgDeliverEvent``,
which borrows an event pointer. Otherwise registration can overwrite that buffer
while delivery reads it, or pair a receive ID from one registration with an event
from another.

The ordering and overlap cases are distinct:

* With ordinary asynchronous client startup and one registration per OCB,
  registration completes before client data traffic. Replies and notifications
  produced only inside subsequent input callbacks do not race initial publication
  on that path.
* An unsolicited ``Notify`` on another application thread need not wait for the
  client's first send. It can overlap initial registration, including ping/select
  state inspection and delivery, even with one server worker.
* ``io_msg`` currently accepts repeated registration messages for the same OCB;
  it does not enforce a one-shot handshake. A custom or misbehaving client can
  replace events during signaling. The native event-buffer regression deliberately
  exercises re-registration, rather than the ordinary one-registration
  request/reply path.

Registration-before-first-send is not an unconditional client guarantee.
When ``sync_first_connect`` runs outside client callback context, the client
queues registration and then publishes ``kReady`` without waiting for that command.
Direct transport sends can therefore precede registration completion.
With multiple workers, releasing attributes around input permits registration
to overlap callback signaling when client ordering does not prevent it.
A single worker still serializes ordinary native handlers, not external API calls.

Producers take the send mutex before the event mutex. Registration publishes
first, releases the event mutex before querying the FIFO, and reacquires it only
for delivery. Thus producers either see the new events or the FIFO query sees
their queued record, without lost wakeups or send/event lock inversion.
The event mutex does not validate client-supplied events, authorize delivery,
establish callback sequencing, or retain an arbitrarily held connection pointer.

.. _qnx-dispatch-engine-endpoint-registration:

Client Endpoint Registration
~~~~~~~~~~~~~~~~~~~~~~~~~~~~

.. uml:: qnx_dispatch_engine_register_endpoint_activity.puml
   :caption: Pulse delivery: :ref:`qnx-dispatch-engine-client-pulses`; shared removal: :ref:`qnx-dispatch-engine-endpoint-removal`.

``RegisterPosixEndpoint`` asserts ``IsOnClientCallbackThread``; it does not queue
itself when called elsewhere. That predicate recognizes only this engine's
client worker, not its server pool or another engine's client worker.
The method grows the shared client receive vector when needed, adds the
borrowed endpoint to ``posix_endpoint_list_``, and assigns it a poll slot.
It reuses the first null slot and increments its 16-bit nonce, or appends a
slot with nonce zero. The ``UINT32_MAX`` new-index guard returns before native
registration, without removing the already-inserted intrusive-list entry.

The private sticky-select request contains new-data and ping events. Each
event targets the client channel's side connection with ``kSelectPulseCode``.
The pulse value encodes a 32-bit slot index in bits 0..31, a 16-bit signal in
bits 32..47, and a 16-bit slot nonce in bits 48..63.
``PackSelectPulseValue`` and ``UnpackSelectPulseValue`` implement this layout.
The locally constructed signals are ``kSignalNewData`` (0) and
``kSignalPing`` (1); they are distinct from the native pulse code.

The engine attempts ``MsgRegisterEvent`` for both events, stores each returned
event and its registration-success flag in the poll slot, then attempts ``MsgSend``
of the event-registration request. The server-side private-message handler
is described in :ref:`qnx-dispatch-engine-native-callbacks`. Event-registration
and send failures are logged, but do not roll back list/slot state or prevent
the remaining attempts. This ``void`` operation reports no failure result and
does not close the descriptor.

.. _qnx-dispatch-engine-endpoint-removal:

Client Endpoint Removal
~~~~~~~~~~~~~~~~~~~~~~~

.. uml:: qnx_dispatch_engine_unselect_endpoint_activity.puml
   :caption: Owner-cleanup caller: :ref:`qnx-dispatch-engine-cleanup`.

Public ``UnregisterPosixEndpoint`` asserts client-worker context, erases the
supplied endpoint's intrusive-list entry, and calls ``UnselectEndpoint``.
Owner cleanup also calls that helper for its matching entries. The helper
does not perform the callers' list removal itself.

``UnselectEndpoint`` finds the poll slot by endpoint address and clears its
endpoint pointer before native unregistration. It skips events not marked
registered, clears each active flag before the attempt and passes the exact
stored, handle-carrying event to ``MsgUnregisterEvent``. Failures are logged
without restoring the flag or adding retries. Removal retains the nonce;
later reuse increments it. A non-empty disconnect callback is invoked even
when no poll slot was found. This helper's not-found branch does not make
the public wrapper's intrusive-list erase an idempotent operation.
Neither method directly closes the descriptor; callback and connection
lifecycle behavior remain separate.

.. _qnx-dispatch-engine-client-pulses:

Client Pulse Dispatch
~~~~~~~~~~~~~~~~~~~~~

.. uml:: qnx_dispatch_engine_client_pulses_activity.puml
   :caption: Registration and pulse encoding: :ref:`qnx-dispatch-engine-endpoint-registration`; input transport: :ref:`qnx-dispatch-engine-client-transport`.

Both pulse callbacks are attached to the client runner and execute on its
worker thread. ``SelectPulseCallback`` decodes the index, signal and nonce.
An out-of-range index, a nonce mismatch or a null endpoint drops the pulse.
For a valid slot, the ping signal invokes ``ping``; every other signal uses
``input``. The latter branch relies on local registration constructing only
new-data and ping values, rather than an additional signal-validation check.
The callback returns zero after either delivery or rejection.

``CoidDeathPulseCallback`` reads a connection ID from the pulse integer
value, not the packed select-event layout. A successful ``ConnectServerInfo``
returning that same ID identifies an obsolete death pulse, which is logged
and ignored. A failed lookup or a different returned ID instead leads to a
search for a non-null poll endpoint with the matching descriptor. If found,
the engine logs that path and invokes its ``input`` callback; otherwise no
endpoint callback runs. It returns zero in either case.

The death-pulse handler does not itself call ``disconnect``, unregister an
endpoint, or close a descriptor. The consumer's input/receive-error and
connection-lifecycle handling determine subsequent cleanup.

.. _qnx-dispatch-engine-client-transport:

Client Transport Behavior
~~~~~~~~~~~~~~~~~~~~~~~~~

These methods execute in their callers. They do not add a worker handoff,
readiness/size validation, a timeout, or transport interruption.

.. list-table:: Transport Operations
   :header-rows: 1
   :widths: 30 70

   * - Operation
     - Observed behavior
   * - ``TryOpenClientConnection``
     - Format the identifier with ``QnxResourcePath`` and open it read/write
       with close-on-exec. Return the OS descriptor or open error. Path-format
       preconditions belong to the supporting resource-path implementation.
   * - ``CloseClientConnection``
     - Call ``close`` on the supplied descriptor and ignore its result.
       This method does not remove endpoint registrations.
   * - ``SendProtocolMessage``
     - Supply ``writev`` with two vectors: the one-byte code and the borrowed
       payload. Propagate an OS error; any successful ``writev`` result is
       returned as success without comparing its byte count.
   * - ``ReceiveProtocolMessage``
     - Read into ``posix_receive_buffer_``. Propagate an OS error, map a
       non-positive successful result to ``EPIPE``, otherwise extract the
       first byte as the code and return a span over the remaining bytes.
       A code-only result therefore has an empty payload.

The receive span borrows the engine's client buffer. A later read can overwrite
its content, and buffer growth can invalidate its address. No payload copy or
independently owned result is introduced. Common-client validation, queueing,
and lifetime policy are outside these thin transport operations.

.. _qnx-dispatch-engine-scheduling:

Command Scheduling and Timer Dispatch
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

.. uml:: qnx_dispatch_engine_commands_activity.puml
   :caption: Owner cancellation: :ref:`qnx-dispatch-engine-cleanup`.

``EnqueueCommand`` delegates to ``TimedCommandQueueDriver::Enqueue``.
The driver registers a timed entry, then invokes the engine wakeup callback
to send a timer pulse through the client channel. Raw queue registration
assigns the borrowed entry's deadline, owner key,
and callback before locking the queue for insertion. Entries are inserted
before the first strictly later deadline, retaining FIFO order at equal
deadlines. ``RegisterImmediateEntry`` uses the same operation with
``TimePoint{}``. This describes use of an available entry, not permission to
register an already-linked entry or concurrently rewrite its callback.

``TimerPulseCallback`` invokes ``ProcessTimerQueue`` on the client thread.
``ProcessQueue`` uses one ``now`` snapshot for that invocation. It unlinks a
due entry, moves its callback to a local, unlocks, invokes the callback with
that snapshot, and destroys the local callback before relocking. This permits
callback rescheduling of the same unlinked entry. Both callback invocation and
capture destruction occur outside the queue mutex.

A non-due front entry returns its deadline to the driver, which converts it
to an optional duration ``then - Clock::now()``. The engine converts its
nanosecond count to ``uint64_t`` before adding ``1U`` using unsigned arithmetic,
then requests a one-shot timer. No clamping or timer-error recovery is added.
An empty raw queue returns ``TimePoint{}``, mapped to an empty optional, and the engine
neither rearms nor explicitly disarms the timer on that path. Pulse-send and
timer-set results are unchecked. The queue ordering and rearm sequence do not
add an exact wakeup-latency or bounded command-completion guarantee.

.. _qnx-dispatch-engine-cleanup:

Owner Cleanup and Acknowledgement
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

.. uml:: qnx_dispatch_engine_cleanup_activity.puml
   :caption: Queued continuation dispatch: :ref:`qnx-dispatch-engine-scheduling`; endpoint removal: :ref:`qnx-dispatch-engine-endpoint-removal`.

The engine delegates to the command driver with
``IsOnClientCallbackThread`` as its context flag. ``CleanUpOwner(nullptr)``
is still a no-op. A non-null owner's cleanup runs inline only on this engine's
client worker. Server workers and foreign callers take the queued path:
the driver creates a stack command and ``NonAllocatingFuture``, registers
an immediate continuation with that owner, wakes the client worker and waits.
The continuation calls the driver's ``ProcessCleanup`` before marking the
future ready. Its synchronization belongs to the driver's ``cleanup_mutex_``
and ``cleanup_condition_``; readiness preceding the wait is also handled.

Driver ``ProcessCleanup`` first invokes the engine's
``RemoveCommandsByOwner`` callback, which removes matching endpoints and calls
``UnselectEndpoint`` for each, as described in
:ref:`qnx-dispatch-engine-endpoint-removal`. It then cleans matching queued
commands. Each matching command is
unlinked before its callback is reset outside the queue mutex; captures are
destroyed without invoking the command. The queue helper treats a null key
like any other key, unlike the engine's null-owner early return.

The external-thread return acknowledges this cleanup continuation. There is
no timeout and no admission gate preventing concurrent or reentrant work for
the same owner. This is not a general quiescence proof, an interruption of
blocked QNX transport, or a bounded shutdown guarantee.

.. _qnx-dispatch-engine-blocking-admission:

Blocking Admission and Release
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

.. uml:: qnx_dispatch_engine_blocking_activity.puml
   :caption: Caller contexts: :ref:`qnx-dispatch-engine-execution-context`.

``TryBeginBlockingCall`` first rejects native connect-callback execution with
``EDEADLK``. ``io_open`` retains the listener's attribute lock and saves/restores
the thread-local ``t_in_connect_callback_`` state around ``ProcessConnect``.
This restriction applies across outgoing engines and takes no permit; safe
native attribute unlocking remains deferred.

Outside that context it queries ``DispatchThreadRunner::GetCurrent`` and its
owner engine. A foreign caller without an owner is permitted without taking
a pool permit. A client worker is rejected with ``EDEADLK``. A server worker
uses its owner's limiter, even when this outgoing connection uses another
engine. Exhausting that owner's N-1 configured capacity logs a warning and
returns ``EDEADLK``; otherwise admission succeeds.

``BlockingCallLimiter::TryAcquire`` loads the atomic holder count and retries
weak compare/exchange while the observed count is below ``max_holders_``.
A successful exchange increments it once. ``EndBlockingCall`` releases the
calling owner's server permit; untracked callers have no counter to release.
Release asserts a positive count before atomic decrement. Default atomic
memory ordering is used, and successful admission must be paired on the
same caller after helper completion.

The common client's :ref:`client-connection-send-wait-reply` scope supplies
that pairing and retained engine ownership. The limiter is not descriptor
retirement, a count of every other blocking operation, or an arbitrary-recursion
and deadlock-freedom guarantee. Application/protocol dependencies and native
callback locks remain distinct concerns.

.. _qnx-dispatch-engine-execution-context:

Execution Context and Lock Boundaries
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

.. list-table:: Contexts in This Slice
   :header-rows: 1
   :widths: 32 68

   * - Entry or resource
     - Observed context and synchronization
   * - Construction and runner initialization
     - Constructing caller; channel creation uses the channel mutex, while
       individual context allocation/startup uses the runner mutex.
   * - Timer queue processing
     - Client dispatch thread; the queue mutex protects list operations, not
       execution or destruction of callbacks.
   * - Client select/death pulse delivery
     - Client dispatch thread; endpoint callbacks execute in that call.
       A death pulse requests input rather than directly disconnecting.
   * - Native resource-manager request dispatch
     - A server-pool worker, using its own allocated dispatch context and native
       receive workspace. Concrete adapter hooks execute in that same call.
   * - ``IsOnClientCallbackThread``
     - Recognizes this engine's client runner only; thread-local current-runner
       identity is not a general callback serialization mechanism.
   * - Owner cleanup
     - Inline on this engine's client worker only, otherwise dispatched to
       the client thread with a blocking acknowledgement.
   * - Client runner mutex
     - Used for startup only; not held
       throughout the dispatch loop.
   * - Shared server channel mutex
     - Guards ``StartServer``/``StopServer`` attachment operations for
       the QNX dispatch attachment thread-safety workaround.
   * - Listener connection mutex/condition
     - Track native OCB lifetimes through completed disconnect hooks.
       ``StopServer`` waits after releasing the shared channel mutex;
       no callback-execution mutex or worker join is added.
   * - Connection event mutex
     - Protects receive-ID/select/ping publication and native delivery.
       Producers acquire send then event; registration releases event
       before the FIFO query. No application callback runs under this mutex.
   * - Driver cleanup mutex/condition
     - Protect future readiness/wait acknowledgement, separately from runner
       startup and raw-queue membership synchronization.
   * - Blocking admission
     - Calling worker and engine; atomic N-1 server-permit bound and
       client-worker/connect-callback refusal, not a handoff of the outgoing call.
   * - Endpoint indexes and client receive buffer
     - Not protected by the timed queue's mutex. Their calling-context and
       cross-thread interleavings need separate review.
   * - Native dispatch contexts
     - Allocated during caller-side startup, used by their respective workers,
       and freed by the stopping caller only after the join.
   * - Runner stopping
     - Executes in its caller and joins the worker; callback-thread
       destruction and finite completion are not established.

.. _qnx-dispatch-engine-operation-inventory:

Operation Inventory and Deliberate Limits
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

.. list-table:: Implementation Coverage
   :header-rows: 1
   :widths: 48 52

   * - Operations
     - Coverage in this slice
   * - Engine construction/destruction, ``InitClientChannel``,
       ``InitServerChannel``, ``SetupResourceManagerCallbacks``
     - Lifecycle activity and the setup descriptions above.
   * - Channel construction/destruction, ``Create``, ``Destroy``, ``SendQuitPulse``
     - Ownership view and caller-side channel lifetime descriptions.
   * - Runner construction/destruction, ``Start``, ``RunOnThread``,
       ``RequestStop``, ``AwaitStop``, ``Stop``,
       ``QuitPulseCallback``
     - Separate caller-side lifecycle and worker-dispatch activities.
   * - ``EnqueueCommand``, ``WakeUpCommandQueue``, ``TimerPulseCallback``,
       ``ProcessTimerQueue``; queue registration and processing
     - Scheduling activity, including the expanded queue algorithm.
   * - ``CleanUpOwner``, ``RemoveCommandsByOwner``; driver ``ProcessCleanup``
     - Cleanup activity and acknowledgement/lock descriptions.
   * - ``TryBeginBlockingCall``, ``EndBlockingCall``, ``GetOwnerOfCurrentThread``;
       limiter ``TryAcquire``/``Release``
     - Caller-owned blocking admission activity and atomic capacity description.
   * - Driver construction, ``Enqueue``, ``ProcessQueue``, ``CleanUpOwner``
     - Shared queue/wakeup orchestration, optional wait conversion and cleanup
       acknowledgement; no additional architectural unit.
   * - Engine resource/logger accessors, ``GetDefaultOsResources``,
       ``IsOnClientCallbackThread``, ``IsClientEnabled``; channel/runner identity/handle/mutex accessors
     - Ownership and context inventory; no separate activity. Default
       adapter acquisition is not an allocation-free execution claim.
   * - ``TryOpenClientConnection``, ``CloseClientConnection``,
       ``SendProtocolMessage``, ``ReceiveProtocolMessage``, resource paths
     - Transport behavior table, error mapping, framing, and borrowed receive
       storage described without separate thin-wrapper activities.
   * - ``RegisterPosixEndpoint``, ``UnregisterPosixEndpoint``,
       ``UnselectEndpoint``, ``SelectPulseCallback``,
       ``CoidDeathPulseCallback``, pulse packing/unpacking
     - Registration, shared removal and client pulse activities; slot/nonce
       identity, event encoding, stale-pulse checks, callback contexts and
       peer-death input dispatch described.
   * - ``StartServer``, ``StopServer``, ``AttachConnection``, resource-manager
       server/connection adapters and conversion helpers
     - Adapter class view, initialization, attachment/detachment, shared-engine
       ownership, native OCB binding, and concrete-server delegation described.
   * - ``io_open``, ``io_write``, ``io_read``, ``io_msg``, ``io_close_ocb``
     - Native callback routing and guard table; open/close activity on the
       server worker or, for native close, a detach caller.
       Read/write/private-message paths have prose coverage.

The inventory describes implemented control flow and resource boundaries.
It does not add thread serialization, callback-lifetime permissions, transport
interruption, or a finite completion deadline.
