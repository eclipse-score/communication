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

#include <gmock/gmock.h>
#include <gtest/gtest.h>

namespace score::mw::com::impl
{
namespace
{

TEST(ToHexWithPadding, AddsPaddingForZero)
{
    constexpr auto value = 0;
    constexpr auto string_size = 2;
    const auto result = to_hex_with_padding(value, string_size);
    EXPECT_THAT(result, testing::Eq("00"));
}

TEST(ToHexWithPadding, ConvertsToHex)
{
    constexpr auto value = 15;
    constexpr auto string_size = 1;
    const auto result = to_hex_with_padding(value, string_size);
    EXPECT_THAT(result, testing::Eq("f"));
}

TEST(ToHexWithPadding, ConvertsToHexWithPadding)
{
    constexpr auto value = 15;
    constexpr auto string_size = 2;
    const auto result = to_hex_with_padding(value, string_size);
    EXPECT_THAT(result, testing::Eq("0f"));
}

TEST(ToHexWithPadding, ConvertsBigHex)
{
    constexpr auto value = 48879;
    constexpr auto string_size = 4;
    const auto result = to_hex_with_padding(value, string_size);
    EXPECT_THAT(result, testing::Eq("beef"));
}

TEST(ToHexWithPadding, ConvertsBigHexWithPadding)
{
    constexpr auto value = 48879;
    constexpr auto string_size = 8;
    const auto result = to_hex_with_padding(value, string_size);
    EXPECT_THAT(result, testing::Eq("0000beef"));
}

TEST(ToHexWithPadding, ResultBiggerThanMinimumStringSize)
{
    constexpr auto value = 16;
    constexpr auto string_size = 1;
    const auto result = to_hex_with_padding(value, string_size);
    EXPECT_THAT(result, testing::Eq("10"));
}

}  // namespace
}  // namespace score::mw::com::impl
