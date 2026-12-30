# Serialization Infrastructure – Detailed Design

This document details the **infrastructure** part of the serialization framework: the binary contract
between `mw::com` and a dynamically loaded serializer library, the loader that verifies and opens such a
library, and the type-safe wrapper handed to the binding-independent layer. It refines the
[serialization design](README.md).

The format-specific **transformation** part (e.g. the SOME/IP wire format) is out of scope.
Tracing, fields and methods are not supported for serialized events for now.

## Scope and Location

| Unit | Location | Responsibility |
|---|---|---|
| `serializer` | `score/mw/com/impl/serialization/serializer.h` | `ISerializer` interface, `SerializerErrc` error domain |
| `serializer_abi` | `score/mw/com/impl/serialization/serializer_abi.h` | Binary contract: entry point signatures/names, `SerializerAbiInfo` descriptor, `CreateSerializerOf` |
| `serializer_library` | `score/mw/com/impl/serialization/serializer_library.h` | `SerializerLibrary` (load + verify, create `SerializerPtr`), error translation, lifetime |
| `serializer_registry` | `score/mw/com/impl/serialization/serializer_registry.h` | `SerializerRegistry`: opens the configured library at startup via `SerializerLibrary`, owns a `SerializerContext` per serializer created from it, keyed by (`StructuralHash`, attribute hash) |
| `serializer_context` | `score/mw/com/impl/serialization/serializer_context.h` | `SerializerContext` (owns one serializer), `TypedSerializerContext<Sample>` (per skeleton event, source buffer pool), `TypedDeserializerContext<Sample>` (per proxy event, sample pool) |
| Generated library | e.g. `libmwcom_serializer_someip.so` | Concrete `ISerializer` implementations and exported factory functions |

```plantuml
@startuml
title "Serialization Infrastructure - Static View"

package "mw::com (binding independent)" as host {
  component "serializer" as serializer <<unit>>
  component "serializer_abi" as serializer_abi <<unit>>
  component "serializer_library" as serializer_library <<unit>>
  component "serializer_registry" as serializer_registry <<unit>>
  component "Runtime" as runtime
}

package "Generated library (libmwcom_serializer_<binding>.so)" as lib {
  component "Concrete serializers" as concrete
  component "Exported entry points" as entry
}

package "score_baselibs" as baselibs {
  component "score/os:dlfcn" as dlfcn
}

serializer_abi --> serializer : uses
serializer_library --> serializer_abi : uses
serializer_library --> serializer : uses
serializer_library --> dlfcn : uses
serializer_registry --> serializer_library : uses
serializer_registry --> serializer_context : owns
serializer_context --> serializer : uses
runtime --> serializer_registry : owns one instance per binding
concrete --> serializer : implements ISerializer
entry --> serializer_abi : uses
serializer_library ..> entry : dlopen / dlsym (via Dlfcn)
@enduml
```

Both sides depend on `serializer` and `serializer_abi`; only the host depends on `serializer_library`, `serializer_registry`
and `serializer_context`.
`SerializerRegistry` is binding-independent; what is binding-specific is only the set of libraries an instance
is created from (e.g. the SOME/IP wire-format libraries for the SOME/IP binding).

## Class Design

See [serialization_infrastructure_classes.puml](serialization_infrastructure_classes.puml).

`SerializerLibrary` accesses the dynamic loader only through the injectable `score::os::Dlfcn`, so loading,
ABI verification and symbol lookup are unit-tested with `DlfcnMock` without a real shared library.
`Open` is not thread-safe (`DlfcnImpl` keeps internal state); the `Runtime` singleton creates its registries during startup.

### SerializerRegistry

The registry is binding-independent; the `Runtime` singleton owns one instance per binding, created from that
binding's configured library path (currently one instance for SOME/IP). `Create` opens the library once via
`SerializerLibrary::Open` (forwarding `dlfcn`); a failure aborts `Create`.

The registry owns every serializer created from the library in `serializer_contexts_`, keyed by `SerializerKey`, the
pair of `StructuralHash` and attribute hash
(see [Structural Hash in the Service Interface](#structural-hash-in-the-service-interface) and
[Attribute Hash](#attribute-hash)). The map holds the
type-erased `SerializerContext`, because `TypedSerializerContext<Sample>` and `TypedDeserializerContext<Sample>` differ
per `Sample`.

`GetSerializerContext(hash, attribute_hash)`:

- returns the existing entry if the key is known; otherwise
- builds the symbol suffix `<structural-hash>_<attribute-hash>` from the key itself, calls
  `SerializerLibrary::CreateSerializer` and inserts the result. Callers cannot pass a suffix that contradicts the key.
- returns a reference to the `SerializerContext` of the entry.

Each serializer is therefore created at most once per key, and all users of a key share one instance. The lookup and
insertion are guarded by `mutex_`. A failed creation is not cached; the error (`kCreationFailed`) is returned and the
next call retries. All `dlopen`/`dlsym` and ABI checks stay in `SerializerLibrary`.

Constraints:

- A `TypedSerializerContext` or `TypedDeserializerContext` must not outlive the registry. This holds because the
  `Runtime` singleton owns the registry and outlives every proxy and skeleton.
- Generated serializers are shared between threads, so they must be stateless (all `ISerializer` methods are
  `const`).

### SerializerContext

`SerializerContext` is the map value of the registry: it owns the `SerializerPtr` and forwards the type-erased
`Serialize`, `Deserialize` and `GetMaxSerializedSize`.

`TypedSerializerContext<Sample>` (skeleton) and `TypedDeserializerContext<Sample>` (proxy) are created only by events
on the SOME/IP binding and held in a `std::optional`; LoLa events leave it empty and use their binding as today. Both
are not thread-safe (AoU) and query `GetMaxSerializedSize()` at creation to bound the payload span.

`TypedSerializerContext<Sample>` is created from the `SerializerContext` returned by the registry, the event's
`numberOfSampleSlots` and its binding. It creates the source buffer pool with `numberOfSampleSlots` entries, which
lives as long as the `TypedSerializerContext`.

`TypedDeserializerContext<Sample>` is created from the `SerializerContext` only. Its sample pool is created in
`Subscribe` (see [Receive Side](#receive-side)).

### Slot Sizing

The event calls `GetMaxSerializedSize()` on the `SerializerContext` (the result must be bounded) and creates its
binding with the serialized payload size `DataTypeSizeInfo{max_serialized_size, 1}`. No sample exceeds this upper
limit. The binding adds its header and E2E size to the slot and takes care of the offset, so `get()` of `Allocate`
and of received slots points to the payload. The binding needs the actual serialized length (e.g. for the SOME/IP
Length field): `Serialize` returns the number of bytes written, and the event passes it to the new binding interface
`Send(sample, serialized_length)`. The existing `Send(sample, trace_callback)` is unchanged.

## Buffer Handling

See [serialization_skeleton_buffer_handling.puml](serialization_skeleton_buffer_handling.puml).

- **Allocate**: takes a source buffer from the pool (default-constructs `Sample`) and a slot from the binding via the
  unchanged `Allocate(SampleAllocateeGuard)`. The source buffer stores the returned `SampleAllocateePtr<void>`. If
  either is exhausted, `kSampleAllocationFailure` is returned.
- **Send(SampleAllocateePtr)**: serializes from the source buffer into the payload at `slot.get()`, returns the
  source buffer to the pool and passes the slot pointer and the bytes written to the new binding interface
  `Send(SampleAllocateePtr<void>, serialized_length)`. A serialization failure releases both buffers and returns
  `kBindingFailure`.
- **Send(const Sample&)**: allocates a slot with a new guard and serializes directly from the user's sample into it;
  no source buffer is used. The user keeps the sample alive until `Send` returns. A serialization failure releases
  the slot and returns `kBindingFailure`.
- **Release without Send**: dropping the `SampleAllocateePtr` destroys `Sample` and returns the source buffer to the
  pool. The slot pointer is destroyed with it, which frees the slot in the binding.
- Outstanding `SampleAllocateePtr` are counted by `SampleAllocateeTracker` as in LoLa; destroying the event while one
  is alive terminates.

### Receive Side

See [serialization_proxy_buffer_handling.puml](serialization_proxy_buffer_handling.puml).

- **Sample pool**: created in `Subscribe(max_sample_count)` with `max_sample_count` default-constructed `Sample`
  objects and destroyed in `Unsubscribe`. Unlike the send side, it is not created with the event, because its size
  is only known at `Subscribe`:
  - `max_sample_count` is an argument of `Subscribe`, not a configuration value.
  - `numberOfSampleSlots` is optional on the proxy side and describes the provider's slots, not the consumer's.
  - The provider accepts or rejects `max_sample_count` only at `Subscribe`.
  - LoLa sizes its receive state at the same point (`SampleReferenceTracker::Reset`, `SlotCollector`).

  Destroying the pool in `Unsubscribe` is safe, because `Unsubscribe` terminates if a `SamplePtr` is still alive.
- **Received slot**: the binding passes each received slot via the unchanged `GetNewSamples` callback as
  `SamplePtr<void>`. The payload is `score::cpp::span<const std::uint8_t>{get(), max_serialized_size}`. After
  successful deserialization the `SamplePtr<void>` is stored in the pool entry next to the `Sample` and destroyed
  when the user drops the `SamplePtr<Sample>`, which frees the slot in the binding. A deserialization failure
  destroys it immediately. The user's `SamplePtr<Sample>` is counted by `SampleReferenceTracker` as in LoLa, so at
  most `max_sample_count` slots are held.

### ISerializer

ABI-stable interface implemented once per datatype by the generated library.

- Samples are passed type-erased (`void*`); type safety is restored by `TypedSerializerContext` /
  `TypedDeserializerContext` (see below) and the
  structural hash in the factory name.
- All methods are `const noexcept` and report failures via `score::Result` with `SerializerErrc`.
  No exceptions cross the library boundary.
- `GetMaxSerializedSize()` returns the worst-case size so the host can size the slot requested
  from the binding.
- Constructors/assignment are `protected`; the object is only created by the library factory and destroyed
  by the library's `DestroySerializer`.

### SerializerErrc

| Error | Raised by | Meaning |
|---|---|---|
| `kBufferTooSmall` | library | Target buffer cannot hold the serialized data |
| `kBufferTooLarge` | library | Input buffer larger than expected |
| `kDeserializationFailed` | library | Input buffer malformed or truncated |
| `kInvalidArgument` | library | Invalid argument (e.g. `nullptr` sample) |
| `kInternalError` | library / host | Any other error, incl. untranslatable library errors |
| `kCreationFailed` | host | Library not loadable, factory missing, or factory returned `nullptr` |
| `kIncompatibleLibrary` | host | Library has no or a mismatching ABI descriptor |

`kCreationFailed` and `kIncompatibleLibrary` are host-only codes; a library reporting them is mapped to
`kInternalError`.

## Binary Contract (serializer_abi)

A dynamically loaded library cannot be checked by the compiler, so the contract is enforced twice:

1. **Compile time, on both sides** – fixed function pointer types; the library `static_assert`s that its
   `extern "C"` entry points match them.
2. **Load time** – the library exports a `SerializerAbiInfo` descriptor, which the host compares against its
   own before resolving anything else.

### Exported Symbols

| Symbol | Type | Purpose |
|---|---|---|
| `mwcom_serializer_abi_info` | `const SerializerAbiInfo` | Build environment descriptor |
| `CreateSerializer_<structural-hash>_<attribute-hash>` | `ISerializer* (*)(<other-attributes>) noexcept` | One factory per serializer variant |
| `DestroySerializer` | `void (*)(ISerializer*) noexcept` | Releases a serializer on the library side |

`<other-attributes>` are the attributes configured at runtime instead of being fixed in the serializer (see the
[serialization design](README.md)). No runtime attribute is defined yet, so `CreateSerializerFn` currently is
`ISerializer* (*)() noexcept`.

All other symbols are hidden via a linker version script (`serializer_exports.lds`):

```text
{
  global:
    mwcom_serializer_abi_info;
    CreateSerializer_*;
    DestroySerializer;
  local:
    *;
};
```

Factories are implemented with `CreateSerializerOf<Impl>()`, which uses `new (std::nothrow)` so a failed
allocation yields `nullptr` instead of terminating.

### ABI Descriptor

`SerializerAbiInfo` is a standard-layout, trivially copyable struct describing the build environment:

- `struct_size` and `abi_version` are fixed at offsets 0 and 4 in every revision; the struct is append-only.
- `kSerializerAbiVersion` must be bumped manually on any change not measurable by the descriptor:
  `ISerializer` vtable (order, signatures), `SerializerErrc` values, entry point names, descriptor layout.
- Compiler, C++ ABI revision and standard library (incl. its ABI macro) are captured. An unrecognized
  environment fails to **compile** rather than producing an "unknown" value that could falsely match.
- The sizes of all by-value boundary types (`Result<size_t>`, `Result<void>`, `span<uint8_t>`, `Error`) are
  recorded.

`FindAbiMismatch()` compares fields in order and returns the name of the first differing one. `abi_version`
and `struct_size` are compared first, so a descriptor of a different revision is never read beyond its end.

## Loading and Creation

```plantuml
@startuml
title "Opening a library and creating a serializer"

participant "mw::com" as Com
participant "SerializerRegistry" as Registry
participant "SerializerLibrary" as Loader
participant "libmwcom_serializer_<binding>.so" as Lib

Com -> Registry : Create(library_path)
Registry -> Loader : Open(path, dlfcn)
Loader -> Lib : dlfcn.dlopen(path, kNow | kLocal)
alt load failed
  Loader --> Registry : kCreationFailed
end
Loader -> Lib : dlsym("mwcom_serializer_abi_info")
alt no descriptor
  Loader -> Lib : dlclose()
  Loader --> Registry : kIncompatibleLibrary
end
Loader -> Loader : FindAbiMismatch(library_info, host_info)
alt mismatch
  Loader -> Lib : dlclose()
  Loader --> Registry : kIncompatibleLibrary (user message = field name)
end
Loader -> Lib : dlsym("DestroySerializer")
alt missing
  Loader -> Lib : dlclose()
  Loader --> Registry : kIncompatibleLibrary
end
Loader --> Registry : SerializerLibrary
note right of Registry : any error aborts Create
Registry --> Com : SerializerRegistry

Com -> Registry : GetSerializerContext(structural_hash, attribute_hash)
Registry -> Registry : lock mutex_, find key in serializer_contexts_
alt key not yet in serializer_contexts_
  Registry -> Loader : CreateSerializer("<structural-hash>_<attribute-hash>")
  Loader -> Lib : dlsym("CreateSerializer_<suffix>")
  alt missing factory
    Loader --> Registry : kCreationFailed
    Registry --> Com : kCreationFailed (not cached)
  end
  Loader -> Lib : CreateSerializer_<suffix>()
  Lib --> Loader : ISerializer* (or nullptr)
  alt nullptr
    Loader --> Registry : kCreationFailed
    Registry --> Com : kCreationFailed (not cached)
  end
  Loader --> Registry : SerializerPtr
  Registry -> Registry : insert SerializerContext into serializer_contexts_
end
Registry --> Com : SerializerContext&
@enduml
```

Entry points are resolved in exactly one place (`ResolveFunction`) via `Dlfcn::DlsymAs<Fn>()`, which converts
the symbol address to the function pointer type without a `reinterpret_cast`. The match of the type is backed
by the library-side `static_assert`.

## Type Safety

`TypedSerializerContext<Sample>` and `TypedDeserializerContext<Sample>` are the only places where a `Sample` is
converted to or from the `void*` of `ISerializer`.
The pairing of datatype and serializer is fixed at creation: the event of `Sample` requests the `SerializerContext`
with the structural hash of `Sample`, so a serializer cannot be called with a sample of another type. Since the key contains the structural hash of `Sample`, two
callers of the same entry always use the same datatype. The match between `Sample` and the library's
implementation is established by the structural hash in the factory symbol name
(see [Structural Hash in the Service Interface](#structural-hash-in-the-service-interface)).

## Lifetime

```plantuml
@startuml
title "Library and serializer lifetime"

object "SerializerRegistry" as reg
object "SerializerLibrary" as lib {
  handle_ : shared_ptr<void>
}
object "SerializerContext" as ctx
object "SerializerPtr" as ptr
object "ISerializer" as ser
object "TypedSerializerContext<Sample>" as ts
object "TypedDeserializerContext<Sample>" as tds
object "SerializerDeleter" as del {
  library_ : shared_ptr<void>
  destroy_ : DestroySerializerFn
}
object "dlopen handle" as handle

reg *-- lib
reg *-- "0..*" ctx
ctx *-- ptr
ptr *-- del
ptr --> ser : owns
ts ..> ctx : non-owning
tds ..> ctx : non-owning
lib --> handle : shares
del --> handle : shares
@enduml
```

- The `dlopen` handle is held by a `shared_ptr<void>` whose deleter calls `Dlfcn::dlclose`. The `Dlfcn`
  instance must therefore outlive the registry and every serializer; the default `DlfcnImpl` is a static.
- Every serializer is owned by its `SerializerContext` in the registry as a
  `unique_ptr<ISerializer, SerializerDeleter>`. The deleter holds a
  copy of the handle and calls the library's `DestroySerializer` **before** releasing it.
- Consequently the library cannot be unloaded while a serializer created from it is alive.
- `TypedSerializerContext<Sample>` and `TypedDeserializerContext<Sample>` only point to the `SerializerContext` and
  must not outlive the `SerializerRegistry`; the
  `Runtime` singleton owning the registry outlives every proxy and skeleton.
- Allocation and deallocation of serializers both happen inside the library.
- The source buffer pool lives as long as the `TypedSerializerContext`, so `StopOffer` does not invalidate an
  outstanding `SampleAllocateePtr`. `Send` after `StopOffer` returns `kNotOffered`. The binding keeps a slot
  valid until it is sent or its `SampleAllocateePtr<void>` is destroyed.

## Error Domain Translation

A `score::result::Error` references the error domain object of the module that created it. A library has its
own domain instance, so:

- its errors never compare equal to the host's errors, and
- they would reference unloaded memory once the library is unloaded.

`SerializerContext` therefore translates every library error via `TranslateLibraryError()`:

```plantuml
@startuml
title "Error translation at the library boundary"

start
:library returns Error;
if (code in {kBufferTooSmall, kBufferTooLarge,\nkDeserializationFailed, kInvalidArgument,\nkInternalError}) then (yes)
  :MakeError(code) in host domain;
else (no: host-only or unknown code)
  :MakeError(kInternalError) in host domain;
endif
:drop library user message;
stop
@enduml
```

Inside the library, errors of the underlying serialization framework must not cross the boundary either; the
generated serializer maps them to `SerializerErrc` (e.g. `kOutOfBoundsWrite` → `kBufferTooSmall`).

## Build Integration

- **Host**: `//score/mw/com/impl/serialization:serializer_library` depends on
  `@score_baselibs//score/os:dlfcn`; it does not call `<dlfcn.h>` directly.
- **Generated library**: a `cc_shared_library` that exports only the symbols listed in
  [Exported Symbols](#exported-symbols). The serializer `cc_library` uses `alwayslink = True` so that the
  factories, which nothing in the library references, are not dropped by the linker.

## Testing

| Level | Target | Covers |
|---|---|---|
| Unit | `serializer_abi_test` | Descriptor creation and `FindAbiMismatch` per field |
| Unit | `serializer_library_test` | Error translation; with `DlfcnMock`: load failure, missing / mismatching descriptor, missing `DestroySerializer`, missing factory, factory returning `nullptr`, unload only after the last serializer |
| Unit | `serializer_registry_test` | With `DlfcnMock`: failing library aborts `Create`, symbol suffix built from the key, serializer created once per key and shared, failed creation not cached, concurrent `GetSerializerContext` for one key creates once |
| Unit | `serializer_context_test` | Pool exhausted after `numberOfSampleSlots`, binding allocation failure releases the source buffer, `Sample` destroyed on release, slot freed on drop without `Send`, slot size equals `GetMaxSerializedSize()`, serialization failure releases both buffers; receive: pool sized with `max_sample_count` at `Subscribe` and destroyed at `Unsubscribe`, slot freed when the `SamplePtr` is dropped, deserialization failure releases the pool entry and the slot |
| Integration | `speed_rpm_serializer_integration_test` | Real `dlopen` of the generated example library, round trip, library without descriptor |

## Structural Hash in the Service Interface

The structural hash of an event is provided on its datatype. It covers only the C++ type and is therefore the same
for all bindings; the wire format is covered by the [Attribute Hash](#attribute-hash). Fields and methods are out of
scope for now. Hash type and example datatypes:

```cpp
namespace score::mw::com::traits
{
using StructuralHash = std::uint32_t;
}  // namespace score::mw::com::traits
```

```cpp
// vehicle_dynamics_types.h (generated)
struct WheelSpeeds
{
    float front_left_kmh;
    float front_right_kmh;
    float rear_left_kmh;
    float rear_right_kmh;
};
SCORE_STRUCT_VISITABLE(WheelSpeeds, front_left_kmh, front_right_kmh, rear_left_kmh, rear_right_kmh)

struct YawRate
{
    float deg_per_s;
    std::uint64_t timestamp_ns;
};
SCORE_STRUCT_VISITABLE(YawRate, deg_per_s, timestamp_ns)
```

The registry builds the factory symbol `CreateSerializer_<structural-hash>_<attribute-hash>` from the hashes.

### Hash on the Datatype

> **Deviation from the [serialization design](README.md):** there, the fingerprint is placed next to the datatype
> on each service interface element. Here it is placed on the datatype itself, for the reasons listed in
> [Side Note: Dropped Alternative](#side-note-dropped-alternative--hash-as-event-template-parameter).

One trait maps each datatype to its hash. `ProxyTrait` / `SkeletonTrait` ([traits.h](../../impl/traits.h)) are not
changed.

The trait is specialized by generated or user code, so it lives in the namespace `score::mw::com::traits`, which
users may extend. It is not in `score::mw::com::impl`, because users must not change `impl` (AoU). Only the
internal check `HasStructuralHash` stays in `impl`.

```cpp
namespace score::mw::com::traits
{

template <typename SampleType>
struct StructuralHashOf
{
};

}  // namespace score::mw::com::traits

namespace score::mw::com::impl
{

template <typename SampleType, typename = void>
struct HasStructuralHash : std::false_type {};

template <typename SampleType>
struct HasStructuralHash<SampleType, std::void_t<decltype(traits::StructuralHashOf<SampleType>::kValue)>>
    : std::true_type {};

}  // namespace score::mw::com::impl
```

The generator emits the specializations next to the datatypes:

```cpp
// vehicle_dynamics_types.h (generated, continued)
template <>
struct score::mw::com::traits::StructuralHashOf<WheelSpeeds>
{
    static constexpr StructuralHash kValue{0x9a41c3e0U};
};

template <>
struct score::mw::com::traits::StructuralHashOf<YawRate>
{
    static constexpr StructuralHash kValue{0x51d7b2f8U};
};
```

The service interface is unchanged:

```cpp
template <typename Trait>
class VehicleDynamicsInterface : public Trait::Base
{
  public:
    using Trait::Base::Base;

    typename Trait::template Event<WheelSpeeds> wheel_speeds_{*this, "wheel_speeds"};
    typename Trait::template Event<YawRate> yaw_rate_{*this, "yaw_rate"};
};
```

`ProxyEvent<SampleType>` / `SkeletonEvent<SampleType>` read `traits::StructuralHashOf<SampleType>::kValue`.

For SOME/IP the structural hash is required: if `traits::StructuralHashOf<SampleType>` is not specialized, creation of
the Proxy/Skeleton fails. The fallback of the [serialization design](README.md) (hash from the deployment
configuration, with a warning) is not supported for SOME/IP.

```cpp
template <typename SampleType>
constexpr std::optional<traits::StructuralHash> GetStructuralHash() noexcept
{
    if constexpr (HasStructuralHash<SampleType>::value)
    {
        return traits::StructuralHashOf<SampleType>::kValue;
    }
    return std::nullopt;
}

// in ProxyEvent<SampleType> / SkeletonEvent<SampleType>, during creation on the SOME/IP binding:
constexpr auto structural_hash = GetStructuralHash<SampleType>();
```

The value is passed to the registry of the binding:

```cpp
// looks up / creates CreateSerializer_<structural-hash>_<attribute-hash>
auto serializer_context = someip_registry.GetSerializerContext(*structural_hash, attribute_hash);
```

The generator computes the hash from the canonical model of the C++ datatype (member names, order, types, bounds,
nested types recursively); `mw::com` treats the value as opaque. The wire format does not influence it, so the same
datatype has the same hash on every binding. If a member is added to `YawRate`, the hash changes and a consumer built
against the old header fails to find a matching serializer instead of misinterpreting the bytes.

### Attribute Hash

The attribute hash covers the layout of the serialized data, independent of the C++ type:

- wire format (e.g. SOME/IP, DDS)
- endianness
- padding / alignment
- string encoding
- length field size

The same structure can be serialized with different layouts, so the library exports one factory per
(structural hash, attribute hash) pair, and the registry keys its serializers by both.

The SOME/IP serializer generator creates the attribute hash together with the serializer and uses it in the factory
name.

> **Work in progress:** The user provides the attribute hash to `mw::com` via the configuration file;
> `ProxyEvent` / `SkeletonEvent` read it from the event's deployment and pass it to `GetSerializerContext`. The
> configuration entry does not exist yet and will be added in the future.

### Side Note: Dropped Alternative – Hash as Event Template Parameter

> **Dropped.** Kept for reference only.

The hash would be a non-type template parameter of the event, defaulting to `kNoStructuralHash` so that existing
interfaces keep compiling:

```cpp
namespace score::mw::com::impl
{

/// Reserved: the event carries no structural hash (e.g. LoLa-only deployment).
inline constexpr StructuralHash kNoStructuralHash{0U};

template <typename SampleType, StructuralHash kStructuralHash = kNoStructuralHash>
class ProxyEvent;

template <typename SampleType, StructuralHash kStructuralHash = kNoStructuralHash>
class SkeletonEvent;

}  // namespace score::mw::com::impl
```

The `Event` alias in [traits.h](../../impl/traits.h) forwards the additional parameter:

```cpp
class ProxyTrait
{
  public:
    template <typename SampleType, StructuralHash kStructuralHash = kNoStructuralHash>
    using Event = ProxyEvent<SampleType, kStructuralHash>;
    // Base, Field, Method unchanged
};

class SkeletonTrait
{
  public:
    template <typename SampleType, StructuralHash kStructuralHash = kNoStructuralHash>
    using Event = SkeletonEvent<SampleType, kStructuralHash>;
    // Base, Field, Method unchanged
};
```

The service interface carries the hash per event:

```cpp
template <typename Trait>
class VehicleDynamicsInterface : public Trait::Base
{
  public:
    using Trait::Base::Base;

    typename Trait::template Event<WheelSpeeds, 0x9a41c3e0U> wheel_speeds_{*this, "wheel_speeds"};
    typename Trait::template Event<YawRate, 0x51d7b2f8U> yaw_rate_{*this, "yaw_rate"};
};
```

An event with `kNoStructuralHash` would fail creation when the Proxy/Skeleton is created on a serializing binding.

Reasons for dropping it in favour of the hash on the datatype:

| | Hash on the datatype (chosen) | Hash on the event (dropped) |
|---|---|---|
| Public API change | None | `ProxyEvent`, `SkeletonEvent` and the `Trait::Event` alias get a second template parameter `kStructuralHash` |
| Same type, same hash | Guaranteed: one specialization per type, a second one does not compile | Not guaranteed: two events of the same type can carry different hashes; only the generator prevents it |
| Visible in interface | No | Yes |
| Extends to fields / methods | No change: fields, method arguments and return values use the hash of their datatype | `Field<T>` needs a hash parameter, `Method<R(Args...)>` one per argument and return type |

## Open Points

- **Runtime attributes**: which attributes are passed as `<other-attributes>` to the factory is not yet defined.
  Adding them changes `CreateSerializerFn` and requires a `kSerializerAbiVersion` bump.
- **Structural hash algorithm**: the canonical form of the datatype model and the hash function must be
  specified by the generator.
- **Attribute hash configuration**: the configuration entry through which the user provides the attribute hash
  is not yet defined (see [Attribute Hash](#attribute-hash)).
- **CI ABI check**: running `abidiff` on `ISerializer` would turn a forgotten `kSerializerAbiVersion` bump
  into a build failure.
- **Payload offset in the binding**: how the SOME/IP binding applies the offset of the payload behind its header
  and E2E data is not yet defined (see [Slot Sizing](#slot-sizing)). Candidate: `someip::SampleAllocateePtr`
  carries the offset, `get()` returns the payload and its view returns the slot start; `impl::SampleAllocateePtr`
  is unchanged. The receive side needs a new `someip::SamplePtr` alternative in `impl::SamplePtr`.
