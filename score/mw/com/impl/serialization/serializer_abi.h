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
#ifndef SCORE_MW_COM_IMPL_SERIALIZATION_SERIALIZER_ABI_H
#define SCORE_MW_COM_IMPL_SERIALIZATION_SERIALIZER_ABI_H

#include "score/mw/com/impl/serialization/i_serializer.h"
#include "score/mw/com/impl/serialization/serializer_abi_info.h"

#include "score/language/safecpp/string_view/zstring_view.h"

#include <new>
#include <string_view>
#include <type_traits>

/// \file
/// \brief Binary contract between mw::com and a generated SOME/IP serialization library.
///
/// The library is loaded with dlopen, so the compiler cannot check anything across that boundary. The contract
/// is therefore enforced twice:
///   - at compile time on both sides, by the function types and CreateSerializerOf below. The library asserts
///     that its extern "C" entry points have exactly these types.
///   - at load time, by the SerializerAbiInfo descriptor, which the library exports and mw::com compares against
///     the values of its own build before it calls anything in the library (see SerializerLibrary::Open).

namespace score::mw::com::impl::serialization
{

/// \brief Signature of the factory exported by a library as CreateSerializer_<suffix>.
/// \details Returns a heap-allocated serializer, or nullptr if the allocation fails. The caller releases it
///          with DestroySerializer, so allocation and deallocation happen on the same side of the boundary.
using CreateSerializerFn = ISerializer* (*)() noexcept;

/// \brief Signature of the DestroySerializer function exported by a library.
using DestroySerializerFn = void (*)(ISerializer*) noexcept;

inline constexpr std::string_view kCreateSerializerSymbolPrefix{"CreateSerializer_"};

// The names that are passed to dlsym as they are must be null-terminated.
inline constexpr safecpp::zstring_view kDestroySerializerSymbol{"DestroySerializer"};
inline constexpr safecpp::zstring_view kSerializerAbiInfoSymbol{"mwcom_serializer_abi_info"};

/// \brief Creates the serializer for a factory function of a library.
/// \details A generated library defines its CreateSerializer_<suffix> functions with this, which fixes the
///          allocation policy: a failed allocation yields nullptr instead of terminating.
template <typename Impl>
ISerializer* CreateSerializerOf() noexcept
{
    static_assert(std::is_base_of_v<ISerializer, Impl>, "A serializer implementation must derive from ISerializer.");
    static_assert(std::is_default_constructible_v<Impl>, "The factory constructs the serializer without arguments.");
    return new (std::nothrow) Impl{};
}

}  // namespace score::mw::com::impl::serialization

#endif  // SCORE_MW_COM_IMPL_SERIALIZATION_SERIALIZER_ABI_H
