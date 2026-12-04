QNX Dispatch Client Factory Unit Design
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Scope and Responsibility
~~~~~~~~~~~~~~~~~~~~~~~~

The existing ``qnx_dispatch_client_factory`` unit constructs common client
connections backed by a shared QNX dispatch engine. It contains
``score::message_passing::QnxDispatchClientFactory``; engine internals and
``detail::ClientConnection`` remain in their existing units.

The factory implements ``IClientFactory`` without extending its contract.
It is neither copyable nor movable and retains no collection of its products.

.. _qnx-dispatch-client-factory-ownership:

Factory Ownership
~~~~~~~~~~~~~~~~~

.. uml:: qnx_dispatch_client_factory_class_diagram.puml
   :caption: Factory lifetime: :ref:`qnx-dispatch-client-factory-lifetime`; product creation: :ref:`qnx-dispatch-client-factory-create`.

The only factory member is a const shared engine pointer. ``GetEngine``
returns another shared owner, not a borrowed reference or a replacement for
``engine_``. That owner can be supplied to another QNX client or server
factory without creating another engine.

The engine and base-interface declarations are context, not definitions of
additional factory-owned units. Engine resources and workers belong to
:ref:`qnx-dispatch-engine-class-view`.

.. _qnx-dispatch-client-factory-lifetime:

Construction and Destruction
~~~~~~~~~~~~~~~~~~~~~~~~~~~~

.. uml:: qnx_dispatch_client_factory_lifetime_activity.puml
   :caption: Product creation: :ref:`qnx-dispatch-client-factory-create`.

The resource constructor defaults to ``get_default_resource`` when its
argument is omitted. It calls
``score::cpp::pmr::make_shared<QnxDispatchEngine>(resource, resource)``:
the first resource selects the allocation resource, while the second is
forwarded to the engine constructor. It delegates to the shared-engine
constructor, which copies the shared pointer into ``engine_``.

Constructing a new engine also enters that engine's native setup and worker
startup; the shared-engine constructor does not repeat those operations.
The defaulted destructor releases the factory's shared owner. Other owners,
including created connections and values returned by ``GetEngine``, can keep
the engine alive. Releasing the last owner can enter engine destruction and
worker shutdown; this is not a separate factory shutdown procedure.

``IClientFactory`` requires the factory to outlive active connections produced
by it. Shared engine ownership does not waive that public lifetime contract.
The memory resource is borrowed and must remain valid for the allocations
and later deallocations that use it.

.. _qnx-dispatch-client-factory-create:

Client Creation
~~~~~~~~~~~~~~~~

.. uml:: qnx_dispatch_client_factory_create_activity.puml
   :caption: Factory ownership: :ref:`qnx-dispatch-client-factory-ownership`.

``Create`` obtains the engine's memory resource and uses it to allocate and
construct ``detail::ClientConnection``. It forwards ``engine_``,
``protocol_config`` and ``client_config`` unchanged, then returns an owning
PMR ``unique_ptr<IClientConnection>``. It does not move the factory's engine
owner into the result or retain the configuration references.

The connection retains its own shared engine owner, copies its identifier and
configuration, and initializes ``kStopped`` with stop reason ``kInit``.
The factory does not call ``Start``. Connection storage and subsequent
startup belong to :ref:`client-connection-object-lifetime` and
:ref:`client-connection-establishment`.

.. _qnx-dispatch-client-factory-execution-context:

Execution and Failure Boundaries
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Factory entries execute in their callers; ``Create`` is not dispatched onto an
engine worker. The factory adds no synchronization or configuration-validation
branch. The shared-engine constructor adds no null check, and ``Create``
dereferences ``engine_`` to obtain its resource. The resource constructor
relies on the PMR helper's non-null-resource precondition.

Constructors and ``Create`` are ``noexcept`` and add no allocation-failure
catch or conversion to an expected-error result. This description does not
establish support for null inputs, a bounded completion time, or complete
allocation containment.

.. _qnx-dispatch-client-factory-operation-inventory:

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
     - Allocates a common client connection and transfers its exclusive owner.
   * - ``GetEngine``
     - Returns a copy of the retained shared pointer.
   * - Destructor
     - Default member/base destruction; releases one engine owner.
   * - Copy/move construction and assignment
     - Deleted; the factory instance cannot be copied or moved.
