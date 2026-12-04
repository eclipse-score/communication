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

// Test fixture: a minimal but valid serialization library for std::uint32_t, which encodes the value as four
// bytes in big-endian order. It is loaded by serializer_library_test.

#include "score/mw/com/impl/serialization/i_serializer.h"
#include "score/mw/com/impl/serialization/serializer_abi.h"
#include "score/mw/com/impl/serialization/serializer_abi_info.h"
#include "score/mw/com/impl/serialization/serializer_errc.h"

#include "score/result/result.h"

#include <score/span.hpp>

#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace score::mw::com::impl::serialization
{
namespace
{

constexpr std::size_t kSerializedSize{sizeof(std::uint32_t)};

class Uint32Serializer final : public ISerializer
{
  public:
    score::Result<std::size_t> Serialize(const void* const sample,
                                         const score::cpp::span<std::uint8_t> buffer) const noexcept override
    {
        if (sample == nullptr)
        {
            return MakeUnexpected(SerializerErrc::kInvalidArgument);
        }
        if (buffer.size() < kSerializedSize)
        {
            return MakeUnexpected(SerializerErrc::kBufferTooSmall);
        }

        const std::uint32_t value = *static_cast<const std::uint32_t*>(sample);
        buffer[0] = static_cast<std::uint8_t>(value >> 24U);
        buffer[1] = static_cast<std::uint8_t>(value >> 16U);
        buffer[2] = static_cast<std::uint8_t>(value >> 8U);
        buffer[3] = static_cast<std::uint8_t>(value);
        return kSerializedSize;
    }

    score::Result<void> Deserialize(const score::cpp::span<const std::uint8_t> buffer,
                                    void* const sample) const noexcept override
    {
        if (sample == nullptr)
        {
            return MakeUnexpected(SerializerErrc::kInvalidArgument);
        }
        if (buffer.size() != kSerializedSize)
        {
            return MakeUnexpected(SerializerErrc::kDeserializationFailed, "unexpected buffer size");
        }

        *static_cast<std::uint32_t*>(sample) =
            (static_cast<std::uint32_t>(buffer[0]) << 24U) | (static_cast<std::uint32_t>(buffer[1]) << 16U) |
            (static_cast<std::uint32_t>(buffer[2]) << 8U) | static_cast<std::uint32_t>(buffer[3]);
        return {};
    }

    score::Result<std::size_t> GetMaxSerializedSize() const noexcept override
    {
        return kSerializedSize;
    }
};

}  // namespace
}  // namespace score::mw::com::impl::serialization

extern "C" constexpr score::mw::com::impl::serialization::SerializerAbiInfo mwcom_serializer_abi_info =
    score::mw::com::impl::serialization::MakeSerializerAbiInfo();

extern "C" {

score::mw::com::impl::serialization::ISerializer* CreateSerializer_uint32() noexcept
{
    return score::mw::com::impl::serialization::CreateSerializerOf<
        score::mw::com::impl::serialization::Uint32Serializer>();
}

void DestroySerializer(score::mw::com::impl::serialization::ISerializer* serializer) noexcept
{
    delete serializer;
}

}  // extern "C"

static_assert(
    std::is_same_v<decltype(&CreateSerializer_uint32), score::mw::com::impl::serialization::CreateSerializerFn>,
    "CreateSerializer_<suffix> does not match the factory signature of the ABI.");
static_assert(std::is_same_v<decltype(&DestroySerializer), score::mw::com::impl::serialization::DestroySerializerFn>,
              "DestroySerializer does not match the destroy signature of the ABI.");
