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
#ifndef SCORE_SOMEIP_LITTLE_ENDIAN_LITTLE_ENDIAN_H
#define SCORE_SOMEIP_LITTLE_ENDIAN_LITTLE_ENDIAN_H

#include <score/span.hpp>

#include <cstddef>
#include <cstdint>

/// Host byte order independent access to little endian integers inside byte buffers, used by the SOME/IP control
/// protocols. The caller guarantees that offset + sizeof(value) does not exceed the buffer size.
namespace score::someip::little_endian
{

inline void Put16(const score::cpp::span<std::uint8_t> buffer,
                  const std::size_t offset,
                  const std::uint16_t value) noexcept
{
    const std::uint32_t wide_value = value;
    buffer[offset] = static_cast<std::uint8_t>(wide_value & 0xFFU);
    buffer[offset + 1U] = static_cast<std::uint8_t>(wide_value >> 8U);
}

inline void Put32(const score::cpp::span<std::uint8_t> buffer,
                  const std::size_t offset,
                  const std::uint32_t value) noexcept
{
    Put16(buffer, offset, static_cast<std::uint16_t>(value & 0xFFFFU));
    Put16(buffer, offset + 2U, static_cast<std::uint16_t>(value >> 16U));
}

inline std::uint16_t Get16(const score::cpp::span<const std::uint8_t> data, const std::size_t offset) noexcept
{
    const std::uint32_t low_byte = data[offset];
    const std::uint32_t high_byte = static_cast<std::uint32_t>(data[offset + 1U]) << 8U;
    return static_cast<std::uint16_t>(low_byte | high_byte);
}

inline std::uint32_t Get32(const score::cpp::span<const std::uint8_t> data, const std::size_t offset) noexcept
{
    return static_cast<std::uint32_t>(Get16(data, offset)) |
           (static_cast<std::uint32_t>(Get16(data, offset + 2U)) << 16U);
}

}  // namespace score::someip::little_endian

#endif  // SCORE_SOMEIP_LITTLE_ENDIAN_LITTLE_ENDIAN_H
