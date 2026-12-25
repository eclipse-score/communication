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
#include "score/mw/com/impl/configuration/to_hex_with_padding.h"

#include <charconv>
#include <algorithm>
#include <cmath>

auto ::score::mw::com::impl::to_hex_with_padding(std::uint32_t value, std::uint32_t minimum_string_size) -> std::string
{
    constexpr std::int32_t base = 16;
    const std::uint32_t result_length =
        (value > 0) ? static_cast<std::uint32_t>(std::log(value) / std::log(base)) + 1U : 1U;
    const std::uint32_t string_size = std::max(minimum_string_size, result_length);
    std::string hash(string_size, '0');
    if (value == 0)
    {
        return hash;
    }
    const auto start_index = static_cast<std::ptrdiff_t>(string_size - result_length);
    std::to_chars(hash.data() + start_index, hash.data() + string_size, value, base);
    return hash;
}
