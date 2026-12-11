QNX Dispatch Server Factory Unit Design
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Scope and Responsibility
~~~~~~~~~~~~~~~~~~~~~~~~

The existing ``qnx_dispatch_server_factory`` unit constructs listeners backed
by a shared QNX dispatch engine. It contains
``score::message_passing::QnxDispatchServerFactory``. The factory remains a
separate unit even though its C++ implementation shares a library with
``detail::QnxDispatchServer``.

The factory implements ``IServerFactory``. It is neither copyable nor movable
and owns no collection of servers or server connections.

.. _qnx-dispatch-server-factory-ownership:

Factory Ownership
~~~~~~~~~~~~~~~~~

.. uml:: qnx_dispatch_server_factory_class_diagram.puml
   :caption: Factory lifetime: :ref:`qnx-dispatch-server-factory-lifetime`; product creation: :ref:`qnx-dispatch-server-factory-create`.

The only factory member is a const shared engine pointer. ``GetEngine``
returns another shared owner, not a borrowed reference or a replacement for
``engine_``. Client and server factories can therefore share one engine.
Engine resources and workers belong to
:ref:`qnx-dispatch-engine-class-view`, not this factory.

.. _qnx-dispatch-server-factory-lifetime:

Construction and Destruction
~~~~~~~~~~~~~~~~~~~~~~~~~~~~

.. uml:: qnx_dispatch_server_factory_lifetime_activity.puml
   :caption: Product creation: :ref:`qnx-dispatch-server-factory-create`.

The resource constructor defaults to ``get_default_resource`` and calls
``score::cpp::pmr::make_shared<QnxDispatchEngine>(resource, resource)``.
The first resource selects the allocation resource; the second is forwarded
to the engine constructor. Delegation then copies the new shared owner into
``engine_``. Supplying an existing shared engine instead performs only that
ownership copy, without constructing another engine.

A newly constructed engine performs its own native setup and worker startup.
The defaulted factory destructor releases its shared owner; it does not
explicitly stop or destroy previously returned servers. A created server
retains shared engine ownership through its ``ResourceManagerServer`` base.
Other owners can keep the engine alive; releasing the last owner can enter
engine destruction and worker shutdown.

The memory resource is borrowed and must remain valid through the allocations
and deallocations using it. Shared engine ownership is not ownership of the
resource itself or of application callback state.

.. _qnx-dispatch-server-factory-create:

Server Creation
~~~~~~~~~~~~~~~~

.. uml:: qnx_dispatch_server_factory_create_activity.puml
   :caption: Factory ownership: :ref:`qnx-dispatch-server-factory-ownership`.

``Create`` obtains the engine's memory resource and uses it to allocate and
construct ``detail::QnxDispatchServer``. It forwards ``engine_``,
``protocol_config`` and ``server_config`` unchanged, then returns an owning
PMR ``unique_ptr<IServer>``. The factory does not retain those configuration
references or move its own engine owner into the result.

The server copies the identifier, message-size limits and configuration, and
starts with empty application callbacks. ``Create`` does not call
``StartListening``, attach a resource-manager path or preallocate server
connections. Listening and admission belong to
:ref:`qnx-dispatch-server-listening` and
:ref:`qnx-dispatch-server-acceptance`.

Forwarding ``ServerConfig`` is not enforcement of every setting.
``pre_alloc_connections`` and server-side ``max_queued_sends`` do not control
preallocation or an incoming queue in the current server implementation.
The factory also adds no message-size/native-count compatibility check.

.. _qnx-dispatch-server-factory-execution-context:

Execution and Failure Boundaries
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Factory entries execute in their callers. ``Create`` adds no scheduling
handoff, factory mutex or configuration-validation branch. The shared-engine
constructor adds no null check, and ``Create`` dereferences ``engine_``.
The resource constructor relies on the PMR helper's non-null-resource
precondition.

Constructors and ``Create`` are ``noexcept`` and add no allocation-failure
catch or conversion to an expected-error result. This view does not introduce
an error-returning factory protocol, validate arbitrary configuration, or
establish complete allocation containment.

.. _qnx-dispatch-server-factory-operation-inventory:

Operation Inventory
~~~~~~~~~~~~~~~~~~~

.. list-table:: Implemented Operations
   :header-rows: 1
   :widths: 40 60

   * - Operation
     - Description
   * - Resource constructor
     - Allocates a new shared engine using the resource and delegates.
   * - Shared-engine constructor
     - Copies the supplied shared owner without creating another engine.
   * - ``Create``
     - Allocates a server and transfers its exclusive interface owner.
   * - ``GetEngine``
     - Returns a copy of the retained shared pointer.
   * - Destructor
     - Default member/base destruction; releases one engine owner.
   * - Copy/move construction and assignment
     - Deleted; the factory instance cannot be copied or moved.
