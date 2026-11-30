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
#ifndef SCORE_MW_COM_IMPL_SERIALIZATION_SERIALIZER_LIBRARY_H
#define SCORE_MW_COM_IMPL_SERIALIZATION_SERIALIZER_LIBRARY_H

#include "score/mw/com/impl/serialization/serializer_abi.h"
#include "score/mw/com/impl/serialization/serializer_abi_info.h"
#include "score/mw/com/impl/serialization/serializer_deleter.h"
#include "score/mw/com/impl/serialization/typed_serializer.h"

#include "score/os/dlfcn.h"
#include "score/result/result.h"

#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace score::mw::com::impl::serialization
{

/// \brief A generated serialization library that was loaded and verified.
/// \details Copies share the loaded library, which is unloaded when the last copy of the SerializerLibrary and
///          the last serializer created from it are gone.
class SerializerLibrary final
{
  public:
    /// \brief Loads the library at path and verifies it against expected.
    /// \details The descriptor of the library is compared with expected before any other symbol is resolved,
    ///          and the library is unloaded again if it does not match. expected is only a parameter so that
    ///          tests can provoke a mismatch; mw::com uses the default, the descriptor of its own build.
    /// \return The library, or an error:
    ///         - kCreationFailed if the library cannot be loaded.
    ///         - kIncompatibleLibrary if the library exports no descriptor or one that differs from expected.
    ///           In the latter case the user message names the first field that differs.
    /// \details dlfcn must outlive the library and every serializer created from it. Not thread-safe: the
    ///          Runtime singleton opens all libraries during startup.
    static score::Result<SerializerLibrary> Open(const std::string& path,
                                                 const SerializerAbiInfo& expected = MakeSerializerAbiInfo(),
                                                 const os::Dlfcn& dlfcn = SystemDlfcn()) noexcept;

    /// \brief Creates the serializer of the factory CreateSerializer_<symbol_suffix> for Sample.
    /// \return The serializer, or kCreationFailed if the library has no such factory or the factory fails.
    template <typename Sample>
    score::Result<TypedSerializer<Sample>> Create(const std::string_view symbol_suffix) const noexcept
    {
        auto serializer = CreateSerializer(symbol_suffix);
        if (!serializer.has_value())
        {
            return MakeUnexpected<TypedSerializer<Sample>>(serializer.error());
        }
        return TypedSerializer<Sample>{std::move(serializer.value())};
    }

  private:
    SerializerLibrary(const os::Dlfcn& dlfcn, std::shared_ptr<void> handle, const DestroySerializerFn destroy) noexcept
        : dlfcn_{&dlfcn}, handle_{std::move(handle)}, destroy_{destroy}
    {
    }

    static const os::Dlfcn& SystemDlfcn() noexcept;

    score::Result<detail::SerializerPtr> CreateSerializer(std::string_view symbol_suffix) const noexcept;

    const os::Dlfcn* dlfcn_;
    std::shared_ptr<void> handle_;
    DestroySerializerFn destroy_;
};

}  // namespace score::mw::com::impl::serialization

#endif  // SCORE_MW_COM_IMPL_SERIALIZATION_SERIALIZER_LIBRARY_H
