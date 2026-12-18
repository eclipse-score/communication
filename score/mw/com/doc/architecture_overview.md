# Communication Repository — Architecture Overview

> **Audience** — a developer who is new to the Eclipse-SCORE `communication`
> repository and wants to understand what every top-level component does,
> how they fit together, and why the SOME/IP gateway is being moved here.
>
> **How to read** — the document is top-down: start with the elevator view,
> then follow the links into the per-subsystem sections. Every file reference
> is a repo-relative path you can open directly.
>
> **Scope** — this is an orientation document, not a specification. Where the
> design is captured elsewhere, the section ends with a "See also" line that
> points to the authoritative document under
> [`score/mw/com/design/`](../design/) or
> [`score/mw/com/dependability/`](../dependability/).

---

## 1. Elevator view

The repository implements **LoLa** (Low Latency) — a safety-critical
inter-process communication (IPC) middleware that is partial-AUTOSAR
Adaptive `ara::com` compatible. It is one of several Eclipse-SCORE modules;
see the project README at [`README.md`](../../../../README.md) for the
one-page summary.

Three facts frame everything else:

1. **One public application API.** `mw::com` (the C++ API under
   [`score/mw/com/`](../)) is the only API applications use for IPC. There is
   also a Rust binding, but it wraps the same semantics.
2. **Pluggable bindings underneath.** The API is binding-neutral. Today three
   bindings exist: **LoLa** (shared memory, production), **mock_binding**
   (tests), and **SOME/IP** (currently a transportless skeleton scaffold,
   being built out — see §8).
3. **Local vs cross-domain IPC are different concerns.** LoLa handles
   intra-ECU communication (processes on the same OS). Crossing domains
   (another SoC, VM, or network) goes through a **gateway** process whose
   job is to translate between LoLa and some foreign transport. The gateway
   is a specialised `mw::com` *user*, not a parallel API.

The ongoing SOME/IP migration (§9) is about completing the SOME/IP binding
and adding a SOME/IP-flavoured gateway so that `mw::com` applications can
talk to SOME/IP peers without ever learning what SOME/IP is.

---

## 2. Repository tour

```
communication/
├── README.md                          # project summary (not detailed)
├── CONTRIBUTING.md                    # how to contribute (process is light)
├── MODULE.bazel                       # root Bazel module
├── BUILD                              # root Bazel targets
├── bazel/                             # build helpers
├── third_party/                       # vendored deps
├── docs/                              # repository-level docs
├── quality/                           # coverage, static analysis, standards
├── module_integration_test/           # cross-module integration tests
└── score/
    └── mw/
        └── com/                       # ← everything of interest is here
```

Inside `score/mw/com/`:

| Path | Role |
|---|---|
| [`types.h`](../types.h) | The umbrella header applications include. |
| [`runtime.{h,cpp}`](../runtime.h) | Process-wide bootstrap. |
| [`com_error_domain.{h,cpp}`](../com_error_domain.h) | `ComErrc` error codes. |
| [`impl/`](../impl/) | Everything behind the public API. §4. |
| [`gateway/`](../gateway/) | Generalised LoLa inter-domain gateway. §7. |
| [`rust/`](../rust/), [`impl/rust/`](../impl/rust/) | Rust binding. |
| [`mocking/`](../mocking/), [`impl/mocking/`](../impl/mocking/) | GMocks for user tests. |
| [`test/bigdata/`](../test/bigdata/) | Sample provider/consumer pair. |
| [`test/`](../test/) | Integration + stress tests (one subdir per scenario). |
| [`performance_benchmarks/`](../performance_benchmarks/) | Micro + macro benchmarks. |
| [`design/`](../design/) | Public SW design description. |
| [`dependability/`](../dependability/) | Safety analysis, assumed system, requirements. |
| [`doc/`](../doc/) | User-facing docs (incl. this file). |
| [`flags/`](../flags/) | Build-time feature flags. |

Full doc inventory: see [`design/README.md`](../design/README.md) and the
subdirectories it links.

---

## 3. Core concepts

The same vocabulary runs through every subsystem.

| Term | Meaning | Reference |
|---|---|---|
| **Service** | A typed collection of events, fields, and methods, identified by a `shortname path`. | [`design/README.md`](../design/README.md) |
| **Instance** | A concrete deployment of a service (one provider, N consumers). | [`impl/configuration/README.md`](../impl/configuration/README.md) |
| **Skeleton** | Provider-side object; offers a service instance. | [`impl/skeleton_base.h`](../impl/skeleton_base.h) |
| **Proxy** | Consumer-side object; discovers and uses a service instance. | [`impl/proxy_base.h`](../impl/proxy_base.h) |
| **Event** | One-way sample stream from skeleton to proxies. | [`impl/bindings/lola/`](../impl/bindings/lola/) |
| **Field** | Event + getter + setter + notifier (optional). | ditto |
| **Method** | Request/response RPC. | [`impl/methods/`](../impl/methods/) |
| **Binding** | A concrete transport (LoLa, SOME/IP, mock). | [`impl/binding_type.h`](../impl/binding_type.h) |
| **InstanceSpecifier** | AUTOSAR port name typed into application code. | [`impl/instance_specifier.h`](../impl/instance_specifier.h) |
| **InstanceIdentifier** | Resolved deployment record (binding + IDs + ASIL). | re-exported from [`types.h:47`](../types.h) |
| **HandleType** | Opaque handle to a *discovered* service instance. | [`types.h:67`](../types.h) |
| **GenericProxy / GenericSkeleton** | Type-erased variants, used by gateways and runtime-dynamic code. | [`impl/generic_proxy.h`](../impl/generic_proxy.h), [`impl/generic_skeleton.h`](../impl/generic_skeleton.h) |
| **SamplePtr / SampleAllocateePtr** | Receive-side / allocate-side zero-copy pointers. | [`impl/plumbing/sample_ptr.h`](../impl/plumbing/sample_ptr.h), [`impl/plumbing/sample_allocatee_ptr.h`](../impl/plumbing/sample_allocatee_ptr.h) (binding-specific versions under `impl/bindings/*/`) |
| **ASIL-B vs QM** | Two safety qualifications; ASIL-B traffic is isolated from QM. | [`dependability/`](../dependability/) |

---

## 4. The public API ([`score/mw/com/`](../))

[`types.h`](../types.h) is the main public **type** umbrella — it re-exports
the user-facing types from the implementation namespace so applications
never include `impl/*` directly. Applications also include a small number of
other public headers such as [`runtime.h`](../runtime.h) and
[`com_error_domain.h`](../com_error_domain.h) directly.

### 4.1 Entry umbrella

- [`types.h:42-165`](../types.h) — single header applications include;
  re-exports every public type from `score::mw::com::impl::` into
  `score::mw::com::`.
- [`com_error_domain.h`](../com_error_domain.h) — `ComErrc` codes returned
  in `score::Result<T>`.

### 4.2 Runtime bootstrap

- [`runtime.h:63-140`](../runtime.h) — free functions in
  `score::mw::com::runtime`:
  - `ResolveInstanceIDs(InstanceSpecifier) → Result<InstanceIdentifierContainer>`
  - `InitializeRuntime(...)` — three overloads; one-shot per process.
  - `AddConfiguration(...)` — layered add-on configs.

### 4.3 Identity and discovery

- [`impl/instance_specifier.h:29`](../impl/instance_specifier.h) —
  `InstanceSpecifier::Create(shortname)` builds the AUTOSAR port name.
- [`impl/find_service_handler.h:41`](../impl/find_service_handler.h) —
  `FindServiceHandler<T> = cpp::callback<void(ServiceHandleContainer<T>,
  FindServiceHandle)>`.
- [`impl/proxy_base.h:70-116`](../impl/proxy_base.h) — `FindService` (sync)
  and `StartFindService` / `StopFindService` (async).

### 4.4 Provider side

- [`impl/skeleton_base.h:45-83`](../impl/skeleton_base.h) — `SkeletonBase`
  with `OfferService()` / `StopOfferService()` and name-keyed maps of
  `SkeletonEventBase`, `SkeletonFieldBase`, `SkeletonMethodBase`.
- Generated typed skeletons derive from `SkeletonBase`.

### 4.5 Consumer side

- [`impl/proxy_base.h:39-116`](../impl/proxy_base.h) — `ProxyBase` and the
  `(Start|Stop)FindService` family.
- Generated typed proxies hold typed `ProxyEvent<T>` / `ProxyField<T>` /
  `ProxyMethod<...>` members.

### 4.6 Type-erased variants

Used by the LoLa gateway (and the future SOME/IP gateway) because the
gateway has no compile-time knowledge of application IDL types.

- [`impl/generic_proxy.h:51`](../impl/generic_proxy.h) — `GenericProxy`,
  `Create(HandleType)`, `GetEvents() → EventMapView`.
- [`impl/generic_proxy_event.h:76-122`](../impl/generic_proxy_event.h) —
  `GenericProxyEvent`, templated `GetNewSamples(fn, max_num_samples)`.
- [`impl/generic_skeleton.h:48-80`](../impl/generic_skeleton.h) —
  `GenericSkeleton::Create(instance, GenericSkeletonServiceElementInfo)`;
  requires explicit `EventInfo { name, DataTypeMetaInfo }` metadata.
- [`impl/generic_skeleton_event.h:30-51`](../impl/generic_skeleton_event.h) —
  `GenericSkeletonEvent::Allocate()`, `Send()`, `Notify()`, and the gateway
  extension `SetReceiveHandlerRegistrationChangedHandler(cb)` that fires
  when the first local subscriber appears or the last disappears.

### 4.7 Typical application flow (intra-ECU today)

```
Provider process                    Consumer process
----------------                    ----------------
runtime::InitializeRuntime(argv)    runtime::InitializeRuntime(argv)
Skeleton skel{instance_id, ...}     ProxyBase::StartFindService(cb, spec)
skel.OfferService()                       ↓ (cb fires when offer visible)
  ↓                                 Proxy p{handle};
e = skel.event.Allocate()           p.event.Subscribe(max_samples)
*e = payload                              ↓
skel.event.Send(std::move(e))       p.event.GetNewSamples([](SamplePtr&lt;T&gt; s){...})
...                                 p.event.Unsubscribe()
skel.StopOfferService()             (destroy proxy)
```

See [`doc/tutorial/README.md`](tutorial/README.md) for the hand-held
version, and [`test/bigdata/`](../test/bigdata/) for
runnable code.

---

## 5. Behind the API — [`impl/`](../impl/)

The implementation tree is the biggest part of the repo. Everything here
is in `score::mw::com::impl::` and must not be depended on by applications
(enforced by Bazel visibility and the API checker from
[PR #715](https://github.com/eclipse-score/communication/pull/715)).

| Subdir | Role |
|---|---|
| [`impl/bindings/`](../impl/bindings/) | Concrete bindings: `lola/`, `mock_binding/`, `someip/`. §6, §8. |
| [`impl/plumbing/`](../impl/plumbing/) | Binding-neutral factories and the type-erased sample pointers. §5.1. |
| [`impl/configuration/`](../impl/configuration/) | Deployment types parsed from `mw_com_config.json`. §5.2. |
| [`impl/methods/`](../impl/methods/) | Method invocation infrastructure. |
| [`impl/tracing/`](../impl/tracing/) | Binding-agnostic IPC tracing. |
| [`impl/mocking/`](../impl/mocking/) | GMocks of internal interfaces. |
| [`impl/util/`](../impl/util/) | Small utilities. |
| [`impl/rust/`](../impl/rust/) | Rust bridge. |
| [`impl/test/`](../impl/test/) | Internal integration tests. |
| [`impl/dependability/`](../impl/dependability/) | Safety architecture bodies co-located with code. |

### 5.1 Plumbing — how a binding is picked

The dispatch is a `std::visit` over the deployment variant carried by the
`InstanceIdentifier`.

- [`impl/binding_type.h`](../impl/binding_type.h) — enum
  `BindingType { kLoLa=0, kFake=1, kSomeIp=2 }`.
- [`impl/plumbing/binding_runtime_factory.cpp:59`](../impl/plumbing/binding_runtime_factory.cpp) —
  creates a `someip::Runtime` next to the `lola::Runtime` only when the
  parsed configuration contains SOME/IP deployments; otherwise the SOME/IP
  runtime is not instantiated.
- [`impl/plumbing/skeleton_binding_factory_impl.cpp:73-77`](../impl/plumbing/skeleton_binding_factory_impl.cpp) —
  visitor arm for `SomeIpServiceInstanceDeployment` →
  `someip::Skeleton::Create(identifier)`.
- Equivalents for events, fields, methods, and the proxy side live in
  sibling files. SOME/IP proxy and method arms are currently
  `// TODO(someip-...)`.

### 5.2 Configuration

- [`impl/configuration/`](../impl/configuration/) carries the parsed form
  of `mw_com_config.json`.
- LoLa family: `lola_service_instance_deployment.*`,
  `lola_service_type_deployment.*`, ...
- SOME/IP family (**already landed**):
  [`someip_service_instance_deployment.*`](../impl/configuration/someip_service_instance_deployment.h),
  `someip_service_type_deployment.*`, `someip_service_instance_id.*`,
  `someip_service_id.*`, `someip_service_element_id.*`, `someip_event_id.*`,
  `someip_event_instance_deployment.*`, `someip_field_id.*`,
  `someip_field_instance_deployment.*`, `someip_method_id.*`.

See also: [`impl/configuration/README.md`](../impl/configuration/README.md).

---

## 6. The LoLa binding
([`impl/bindings/lola/`](../impl/bindings/lola/))

LoLa is the production shared-memory binding. It is what makes `mw::com`
"low latency". Design: [`score/memory/shared/`](../../../memory/shared/),
[`service-discov/README.md`](../dependability/software_architectural_design/service-discov/README.md),
[`partial_restart/README.md`](../dependability/software_architectural_design/partial_restart/README.md).

### 6.1 Shared-memory layout

Per service instance LoLa opens up to **three** shared-memory objects
whose paths come from
[`i_shm_path_builder.h`](../impl/bindings/lola/i_shm_path_builder.h):

| Role | Anchor | Contents |
|---|---|---|
| **Data** | `lola::ServiceDataStorage` | per-event `EventDataStorage` (type-erased slot bytes), event metainfo, provider PID. |
| **Control QM** | `lola::ServiceDataControl` | per-event `EventControl` + application-id/PID mapping. |
| **Control ASIL-B** *(optional)* | `lola::ServiceDataControl` | same shape, partitioned so a QM process cannot forge ASIL-B. |

Each `EventControl` aggregates:

- [`EventDataControl`](../impl/bindings/lola/event_data_control.h) — a
  `DynamicArray<ControlSlotType>` of per-slot 64-bit status words.
- [`EventSubscriptionControl`](../impl/bindings/lola/event_subscription_control.h) —
  one atomic packing (slots-subscribed, subscriber-count).
- `TransactionLogSet` — for restart recovery.

### 6.2 Slot ring

[`event_slot_status.h:158`](../impl/bindings/lola/event_slot_status.h)
asserts the 64-bit slot word fits in `std::atomic`. Encoding:

- high 32 bits — strictly monotonic timestamp (0 = INVALID);
- low 32 bits — subscriber refcount;
- sentinel `kInWriting = 0xFFFFFFFF` reserves a slot for the producer.

Producer path (`lola::SkeletonEvent::Send`):

1. CAS a slot whose refcount == 0 into `kInWriting`.
2. Write bytes into the matching `EventDataStorage` slot (bounds-checked at
   [`event_data_storage.h:72`](../impl/bindings/lola/event_data_storage.h)).
3. Atomically publish (new timestamp, 0 refcount).

Consumer path (`lola::ProxyEvent::GetNewSamples`):

1. Scan slots for `IsTimeStampBetween(min, max)`; CAS refcount++.
2. Return `SamplePtr` holding the slot index; destructor CAS'es refcount--.

Hot-path optimisation: `OffsetPtr`s are resolved once at offer/subscribe
into local views
([`provider_event_data_control_local_view.h`](../impl/bindings/lola/provider_event_data_control_local_view.h),
[`consumer_event_data_control_local_view.h`](../impl/bindings/lola/consumer_event_data_control_local_view.h)).

### 6.3 Service discovery

Code: [`impl/bindings/lola/service_discovery/`](../impl/bindings/lola/service_discovery/).

- Registry = filesystem tree `<sd>/mw_com_lola/<service_id>/<instance_id>/`.
- Offer = create flag file `<PID>_<asil>_<unique_seed>`.
- Separate flag files per ASIL level allow per-quality stop-offer.
- [`ServiceDiscoveryClient`](../impl/bindings/lola/service_discovery/client/service_discovery_client.h)
  runs one worker thread that waits on `inotify`, drains search-request
  queues, walks the filesystem for pre-watch state, and invokes
  `FindServiceHandler`s under a mutex.
- QNX quirk: inotify events are polled by `fsevmgr`; latency depends on
  `io-blk fse-period=msecs`.

### 6.4 Partial restart

Design: [`partial_restart/README.md`](../dependability/software_architectural_design/partial_restart/README.md).
Paths from
[`i_partial_restart_path_builder.h`](../impl/bindings/lola/i_partial_restart_path_builder.h).

- One `TransactionLog` per `ProxyEvent`/`ProxyField`/`ProxyMethod`, held in
  `TransactionLogSet` on the provider's `EventControl`.
- `TransactionLogId` = configured `applicationID` or fallback uid.
- Registration is lock-free; recovery rolls back the first matching log,
  then resubscribes.

### 6.5 Message-passing side-channel

Shared memory carries data; a side-channel carries notifications
(event-update, subscription state, method calls).

- Interface:
  [`impl/bindings/lola/messaging/i_message_passing_service.h`](../impl/bindings/lola/messaging/i_message_passing_service.h).
- Backend: [`score/message_passing/`](../../../message_passing/) — n-to-1
  queues with POSIX (`unix_domain/`) and QNX (`qnx_dispatch/`)
  implementations.
- Separate `asil_specific_cfg.*` channels isolate ASIL-B from QM traffic.
- **Known limitation:** nested synchronous method call from inside a method
  callback is rejected to prevent deadlock
  ([communication #767](https://github.com/eclipse-score/communication/issues/767)).

---

## 7. The LoLa inter-domain gateway
([`score/mw/com/gateway/`](../gateway/))

This is the already-merged **cross-domain** gateway (PCIe, hypervisor
guest↔guest, guest↔host). It is a `mw::com` *user*, not a parallel API —
one gateway process per LoLa domain, with a transport layer bridging them.
See [`gateway/README.md`](../gateway/README.md) for the walkthrough.

### 7.1 Core library

[`gateway/gateway_application/`](../gateway/gateway_application/):

- [`gateway_application.{h,cpp}`](../gateway/gateway_application/gateway_application.h) —
  `GatewayApplication` is both the source-side orchestrator and the
  destination-side `GatewayCore` implementor; two maps (`proxies_`,
  `skeletons_`) hold each role's data.
- [`gateway_core.h`](../gateway/gateway_application/gateway_core.h) —
  pure-virtual interface the transport layer calls on the destination side.
- [`gateway_error.h`](../gateway/gateway_application/gateway_error.h) —
  nine `GatewayErrorc` codes.
- [`configuration/`](../gateway/gateway_application/configuration/) —
  parsed `mw_com_gateway_config.json` (`forwarded_services`,
  `received_services`, `transport_layer_id`, `transport_config_path`).

Exact `mw::com` calls `GatewayApplication` makes (file-line references):

- `GenericProxy::StartFindService` — `gateway_application.cpp:110`
- `GenericProxy::Create` — `:152`
- `GenericProxyEvent::Subscribe(1)` with `kGatewaySubscribeSamples = 1U` —
  `:35, 481`
- `GenericProxyEvent::SetReceiveHandler` — `:504` (fires
  `transport_->NotifyUpdate`).
- `GenericSkeleton::Create` — `:378-380`
- `GenericSkeleton::OfferService` / `StopOfferService` — `:400, 427, 444`
- `GenericSkeletonEvent::SetReceiveHandlerRegistrationChangedHandler` —
  `:244` (destination → source "please notify me" propagation).

### 7.2 Transport layer

[`gateway/transport_layer/`](../gateway/transport_layer/):

- [`transport.h`](../gateway/transport_layer/transport.h) — nine virtuals:
  `IsMemorySharingSupported`, `Setup`, `Shutdown`, `ProvideService`,
  `OfferService`, `StopOfferService`, `NotifyUpdate`,
  `RegisterUpdateNotification`, `UnregisterUpdateNotification`.
- [`transport_factory.cpp:58-77`](../gateway/transport_layer/transport_factory.cpp) —
  hard-coded string switch picks `sample_hypervisor` or `qemu_hypervisor`.
  Adding a transport means editing the factory.
- [`sample/`](../gateway/transport_layer/sample/) — reference TCP-socket
  implementation.
- [`qemu/`](../gateway/transport_layer/qemu/) — QEMU hypervisor transport
  using ivshmem BAR mapping for zero-copy data.

### 7.3 Copying vs memory-sharing

- `IsMemorySharingSupported() == false` → transport serialises payloads
  into its own messages; destination `GenericSkeleton` creates its own shm.
- `IsMemorySharingSupported() == true` → transport makes source shm
  visible on the destination before `GatewayCore::ProvideService` returns;
  destination `GenericSkeleton` just references them. QEMU does this with
  ivshmem.

### 7.4 What this gateway is **not**

Three things it deliberately does not do, which the SOME/IP migration must
add:

1. **No daemons.** `GatewayApplication` is a library class; users wire
   their own `main`.
2. **No SOME/IP wire support anywhere.**
3. **No methods, E2E, or serializer boundary.** `GatewayCore` and
   `Transport` cover events only; adding anything new means extending both.

See also:
[`dependability/software_architectural_design/generalized_gateway/README.md`](../dependability/software_architectural_design/generalized_gateway/README.md).

---

## 8. The SOME/IP binding — what is actually on disk today
([`impl/bindings/someip/`](../impl/bindings/someip/))

This is often misreported as "future work". It is partially merged. A
**transportless skeleton scaffold** compiles, is registered in the
plumbing, and returns clean errors instead of aborting. There is no wire
transport, no loopback path, and no proxy side yet.

### 8.1 Already landed

| File | Role |
|---|---|
| [`runtime.h`](../impl/bindings/someip/runtime.h) | `someip::Runtime : IBindingRuntime`; `GetBindingType() → kSomeIp`; tracing stubbed. |
| [`service_discovery_client.{h,cpp}`](../impl/bindings/someip/service_discovery_client.h) | `OfferService` is a no-op; `StartFindService` et al. return `ComErrc::kInvalidBindingInformation` so misconfigured consumers stay diagnosable. |
| [`skeleton.{h,cpp}`](../impl/bindings/someip/skeleton.h) | `someip::Skeleton : SkeletonBinding`. The skeleton-level `PrepareOffer()` succeeds, but its event-level `PrepareOffer()` fails because there is no transport to actually offer on; it registers one `EventDataStorage` per element so `Allocate()` can succeed locally. |
| [`skeleton_event.{h,cpp}`](../impl/bindings/someip/skeleton_event.h) | `Allocate()` works and returns a `SampleAllocateePtr` backed by local heap storage. `Send()` returns `ComErrc::kBindingFailure` (see [`skeleton_event.cpp:39`](../impl/bindings/someip/skeleton_event.cpp)). |
| [`skeleton_event_properties.h`](../impl/bindings/someip/skeleton_event_properties.h) | POD properties. |
| [`element_fq_id.{h,cpp}`](../impl/bindings/someip/element_fq_id.h) | SOME/IP-local fully-qualified element id. |
| [`event_data_storage.{h,cpp}`](../impl/bindings/someip/event_data_storage.h) | Heap-allocated, type-erased ring of slots. |
| [`sample_allocatee_ptr.{h,cpp}`](../impl/bindings/someip/sample_allocatee_ptr.h) | Writer-side handle; releases slot on destruction. |
| [`slot_allocation_control.{h,cpp}`](../impl/bindings/someip/slot_allocation_control.h) | Minimal free list. |
| [`BUILD`](../impl/bindings/someip/BUILD) | Every target: `visibility = ["//score/mw/com/impl:__subpackages__"]`, `tags = ["FFI"]`. |

### 8.2 What is still missing

| Area | State |
|---|---|
| **Proxy** binding (`someip::Proxy`, `ProxyEvent`, `ProxyField`) | `// TODO(someip-proxy)` in [`impl/plumbing/proxy_binding_factory_impl.cpp:58`](../impl/plumbing/proxy_binding_factory_impl.cpp). |
| **Methods** (skeleton + proxy) | `// TODO(someip-skeleton-method)` in [`impl/plumbing/skeleton_method_binding_factory_impl.cpp:73`](../impl/plumbing/skeleton_method_binding_factory_impl.cpp); blocked on comm#767. |
| **Consumer-side service discovery** | `ServiceDiscoveryClient` returns `ComErrc::kInvalidBindingInformation`. |
| **Actual send** | `Send()` returns an error — no wire transport exists. |
| **`gatewayd` / `someipd` daemons** | Not present; no `score/mw/com/gateway/someip/` tree. |
| **Serializer boundary + null_serializer** | Not present. |
| **SOME/IP wire SD, E2E** | Not present. |
| **Tracing runtime** | Stubbed. |

In short: the SOME/IP **deployment model** and the **initial skeleton
factory slice** of the recommendation's Wave 2 are landed. The complete
Wave 2 scope is not — proxy, proxy-event, proxy-method, skeleton-method,
and generic-skeleton-event/field factory paths still carry SOME/IP
`TODO`s. Waves 3-8 (comm-protocol, proxy runtime, methods, daemons,
serializer, E2E, wire SD) are the remaining work.

---

## 9. Why move SOME/IP into this repository?

SOME/IP has been developed historically in a separate incubator
(`inc_someip_gateway`). Pulling it into `communication` is a deliberate
architectural choice. The reasoning, summarized below, is tracked by
[score issue #914](https://github.com/eclipse-score/score/issues/914):

### 9.1 Keep one application-facing API

Applications must not know whether their peer is on the same host, another
VM, another SoC, or across a SOME/IP network. If SOME/IP introduced its
own high-level API (as the closed
[PR #854](https://github.com/eclipse-score/communication/pull/854) did
with "SoCom"), applications would face **two frontends** and the project
would own two overlapping lifecycle/concurrency/discovery stacks.

Keeping SOME/IP under `impl/bindings/someip/` means the binding selection
is a deployment decision, not an API decision.

### 9.2 Reuse the already-merged gateway architecture

The generalised LoLa gateway (§7) already solves the hard problem:
"forward one `mw::com` service to another domain via a pluggable
transport, including the subtle shared-memory lifetime story and
subscription back-propagation". A SOME/IP gateway is a **specialisation**
of this architecture; the daemons sit under `score/mw/com/gateway/someip/`
and reuse `GenericProxy` / `GenericSkeleton` for the local boundary.

### 9.3 Reuse the generic binding infrastructure

Because the binding factories, deployment types, type-erased sample
pointers, service discovery abstractions, and runtime bootstrap are
**already binding-neutral**, adding SOME/IP has nowhere to grow a parallel
spine. The already-landed skeleton (§8) is proof: it compiles, is picked
by the normal visitor, and participates in the normal `Runtime` without
touching LoLa code.

### 9.4 Shared quality, safety, and build infrastructure

- Same ASIL-B/QM boundary rules
  ([`dependability/`](../dependability/)).
- Same clang-tidy / coverage / static-analysis pipeline
  ([`quality/`](../../../../quality/)).
- Same CI, same Bazel module, same release train
  ([`CI.md`](../../../../CI.md), [`RELEASING.md`](../../../../RELEASING.md)).
- Same safety analysis format (TRLC under
  `dependability/safety_analysis/`).
- Same contribution rules
  ([`CONTRIBUTING.md`](../../../../CONTRIBUTING.md)).

Keeping the SOME/IP work outside would mean rebuilding each of these.

### 9.5 Shared verification evidence

The verification matrix in
The migration verification model depends on the same generic-storage tests
([communication #379](https://github.com/eclipse-score/communication/pull/379),
[#512](https://github.com/eclipse-score/communication/issues/512))
that already guard `GenericSkeleton`. Living in the same repo means a
SOME/IP regression is caught by the same CI that caught the LoLa one.

### 9.6 Advantages — summary

| Advantage | Mechanism |
|---|---|
| One application-facing API | SOME/IP enters as `BindingType::kSomeIp`, not as a sibling frontend. |
| Zero application churn when switching transports | `InstanceSpecifier` resolves to a binding at config load; code is unchanged. |
| Reuse of the type-erased gateway boundary | `GenericProxy` / `GenericSkeleton` are already the right abstraction. |
| Reuse of shared-memory lifetime, SD, partial-restart machinery | Already debugged in LoLa; new binding inherits it. |
| Single safety argument | ASIL-B/QM allocation is reasoned in one place. |
| Single CI pipeline, single release train | Co-located tests, benchmarks, lint. |
| Smaller cognitive surface for contributors | One repository, one build. |
| Enforced visibility (`//visibility:private`) | Bazel prevents accidental public dependencies on SOME/IP internals (per [PR #715](https://github.com/eclipse-score/communication/pull/715)). |

---

## 10. The migration plan

The SOME/IP migration is governed by the following planning layers:

| Document | Role |
|---|---|
| Recommendation | **Decision record.** |
| Proposal | **Architectural contract** — protocol invariants, ownership rules, result-class model, verification matrix. |
| Delivery plan | **Delivery contract** — reviewable PR waves. |
| Evidence history | Facts and status behind every claim in the plan. |

The recommendation supersedes PR #1036's monolithic shape. v0.10 is the
integration target. Design-baseline sign-off is owned by @lurtz and
@NEOatNHNG, with @LittleHuba as secondary architecture reviewer.

---

## 11. Reading paths

Pick one depending on your goal:

| Goal | Start with | Then |
|---|---|---|
| Write a `mw::com` app | [`doc/tutorial/README.md`](tutorial/README.md) | [`test/bigdata/`](../test/bigdata/) |
| Understand the public API | §4 of this doc | [`design/README.md`](../design/README.md) |
| Understand how LoLa works | §6 of this doc | [`score/memory/shared/`](../../../memory/shared/), [`service-discov/README.md`](../dependability/software_architectural_design/service-discov/README.md) |
| Understand the gateway | §7 of this doc | [`gateway/README.md`](../gateway/README.md), [`dependability/software_architectural_design/generalized_gateway/README.md`](../dependability/software_architectural_design/generalized_gateway/README.md) |
| Understand SOME/IP today | §8 of this doc | [`impl/bindings/someip/`](../impl/bindings/someip/) |
| Understand the migration | §9-§10 of this doc | the three design docs above |
| Contribute | [`CONTRIBUTING.md`](../../../../CONTRIBUTING.md) | [`CI.md`](../../../../CI.md), [`RELEASING.md`](../../../../RELEASING.md) |
| Safety analysis | [`dependability/`](../dependability/) | the TRLC files under `dependability/safety_analysis/` |
