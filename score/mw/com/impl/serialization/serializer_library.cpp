/********************************************************************************
 * Copyright (c) 2026 Contributors to the Eclipse Foundation
 *
 * See the NOTICE file(s) distributed with this work for additional
 * information regarding copyright ownership.
 *
 * This program and the accompanying materials are made available under the
 * terms of the Apache License Version 2.0 which is available at
 * https://www.apache.org/licenses/LICENSE-2.0
 *
 * SPDX-License-Identifier: Apache-2.0
 ********************************************************************************/
#include "score/mw/com/impl/serialization/serializer_library.h"

#include "score/mw/com/impl/serialization/i_serializer.h"
#include "score/mw/com/impl/serialization/serializer_errc.h"

#include "score/language/safecpp/string_view/zstring_view.h"
#include "score/os/dlfcn_impl.h"

#include <tuple>

namespace score::mw::com::impl::serialization
{

namespace
{

// dlsym requires a null-terminated name, which safecpp::zstring_view guarantees and std::string_view does not.
void* ResolveSymbol(const os::Dlfcn& dlfcn, void* const library, const safecpp::zstring_view symbol) noexcept
{
    const auto address = dlfcn.dlsym(library, symbol.c_str());
    return address.has_value() ? address.value() : nullptr;
}

// The type is checked by the library with a static_assert on its side of the boundary.
template <typename FunctionPointer>
FunctionPointer ResolveFunction(const os::Dlfcn& dlfcn,
                                void* const library,
                                const safecpp::zstring_view symbol) noexcept
{
    const auto function = dlfcn.DlsymAs<FunctionPointer>(library, symbol.c_str());
    return function.has_value() ? function.value() : nullptr;
}

}  // namespace

const os::Dlfcn& SerializerLibrary::SystemDlfcn() noexcept
{
    static const os::DlfcnImpl dlfcn{};
    return dlfcn;
}

score::Result<SerializerLibrary> SerializerLibrary::Open(const std::string& path,
                                                         const SerializerAbiInfo& expected,
                                                         const os::Dlfcn& dlfcn) noexcept
{
    const auto opened = dlfcn.dlopen(path.c_str(), os::Dlfcn::DlOpenFlag::kNow | os::Dlfcn::DlOpenFlag::kLocal);
    if (!opened.has_value() || (opened.value() == nullptr))
    {
        return MakeUnexpected(SerializerErrc::kCreationFailed, "library could not be loaded");
    }
    void* const raw_handle = opened.value();
    // From here on, every return unloads the library again.
    std::shared_ptr<void> handle{raw_handle, [&dlfcn](void* const library) noexcept {
                                     std::ignore = dlfcn.dlclose(library);
                                 }};

    const auto* const library_info =
        static_cast<const SerializerAbiInfo*>(ResolveSymbol(dlfcn, raw_handle, kSerializerAbiInfoSymbol));
    if (library_info == nullptr)
    {
        return MakeUnexpected(SerializerErrc::kIncompatibleLibrary, "library exports no ABI descriptor");
    }
    if (const auto mismatch = FindAbiMismatch(*library_info, expected); mismatch.has_value())
    {
        return MakeUnexpected(SerializerErrc::kIncompatibleLibrary, *mismatch);
    }

    const auto destroy = ResolveFunction<DestroySerializerFn>(dlfcn, raw_handle, kDestroySerializerSymbol);
    if (destroy == nullptr)
    {
        return MakeUnexpected(SerializerErrc::kIncompatibleLibrary, "library exports no DestroySerializer");
    }
    return SerializerLibrary{dlfcn, std::move(handle), destroy};
}

score::Result<detail::SerializerPtr> SerializerLibrary::CreateSerializer(
    const std::string_view symbol_suffix) const noexcept
{
    const std::string symbol = std::string{kCreateSerializerSymbolPrefix}.append(symbol_suffix);
    const auto create = ResolveFunction<CreateSerializerFn>(*dlfcn_, handle_.get(), symbol);
    if (create == nullptr)
    {
        return MakeUnexpected(SerializerErrc::kCreationFailed, "library has no factory for this datatype");
    }

    ISerializer* const serializer = create();
    if (serializer == nullptr)
    {
        return MakeUnexpected(SerializerErrc::kCreationFailed, "factory of the library returned no serializer");
    }
    return detail::SerializerPtr{serializer, detail::SerializerDeleter{handle_, destroy_}};
}

}  // namespace score::mw::com::impl::serialization
