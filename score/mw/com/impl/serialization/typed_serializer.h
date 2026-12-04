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
#ifndef SCORE_MW_COM_IMPL_SERIALIZATION_TYPED_SERIALIZER_H
#define SCORE_MW_COM_IMPL_SERIALIZATION_TYPED_SERIALIZER_H

#include "score/mw/com/impl/serialization/serializer_deleter.h"
#include "score/mw/com/impl/serialization/serializer_errc.h"

#include "score/result/result.h"

#include <score/span.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>

namespace score::mw::com::impl::serialization
{

namespace detail
{

/// \brief Translates an error returned by a library into the error domain of this binary.
/// \details An Error refers to the domain of the module that created it, and two Errors are equal only if they
///          refer to the same domain object. The library has a domain object of its own, so its errors would
///          never equal ours, and they would refer to unloaded memory once the library is unloaded. Codes the
///          library may report are mapped to the same code in our domain, everything else to kInternalError.
///          The user message of the library is dropped for the same reason.
score::result::Error TranslateLibraryError(const score::result::Error& library_error) noexcept;

template <typename T>
score::Result<T> TranslateLibraryResult(score::Result<T> library_result) noexcept
{
    if (library_result.has_value())
    {
        return library_result;
    }
    return MakeUnexpected<T>(TranslateLibraryError(library_result.error()));
}

}  // namespace detail

/// \brief Serializer for one datatype of a loaded library.
/// \details This is the only place where a Sample is turned into the void* of the ISerializer interface. The
///          pairing of a datatype and its serializer is fixed when the serializer is created, so it cannot be
///          called with a sample of another type. Errors are reported in the error domain of this binary.
///          The serializer keeps its library loaded and may outlive the SerializerLibrary it was created from.
template <typename Sample>
class TypedSerializer final
{
  public:
    /// \brief Wraps a serializer that was created by a SerializerLibrary.
    /// \details The parameter type lives in the detail namespace: only SerializerLibrary::Create is meant to call
    ///          this.
    explicit TypedSerializer(detail::SerializerPtr serializer) noexcept : serializer_{std::move(serializer)} {}

    /// \brief Encodes sample into buffer using the SOME/IP wire format.
    /// \return The number of bytes written to buffer, or an error.
    score::Result<std::size_t> Serialize(const Sample& sample,
                                         const score::cpp::span<std::uint8_t> buffer) const noexcept
    {
        return detail::TranslateLibraryResult(serializer_->Serialize(std::addressof(sample), buffer));
    }

    /// \brief Decodes a SOME/IP encoded buffer into sample.
    score::Result<void> Deserialize(const score::cpp::span<const std::uint8_t> buffer, Sample& sample) const noexcept
    {
        return detail::TranslateLibraryResult(serializer_->Deserialize(buffer, std::addressof(sample)));
    }

    /// \brief Returns the worst-case serialized size in bytes for Sample.
    score::Result<std::size_t> GetMaxSerializedSize() const noexcept
    {
        return detail::TranslateLibraryResult(serializer_->GetMaxSerializedSize());
    }

  private:
    detail::SerializerPtr serializer_;
};

}  // namespace score::mw::com::impl::serialization

#endif  // SCORE_MW_COM_IMPL_SERIALIZATION_TYPED_SERIALIZER_H
