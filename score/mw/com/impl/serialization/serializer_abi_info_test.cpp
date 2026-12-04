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
#include "score/mw/com/impl/serialization/serializer_abi_info.h"

#include "score/result/result.h"

#include <score/span.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace score::mw::com::impl::serialization
{
namespace
{

struct FieldCase
{
    std::uint32_t SerializerAbiInfo::* field;
    std::string_view name;
};

constexpr std::array<FieldCase, 9U> kAllFields{{
    {&SerializerAbiInfo::struct_size, "struct_size"},
    {&SerializerAbiInfo::abi_version, "abi_version"},
    {&SerializerAbiInfo::compiler, "compiler"},
    {&SerializerAbiInfo::cxx_abi, "cxx_abi"},
    {&SerializerAbiInfo::stdlib, "stdlib"},
    {&SerializerAbiInfo::size_of_result_size_t, "size_of_result_size_t"},
    {&SerializerAbiInfo::size_of_result_void, "size_of_result_void"},
    {&SerializerAbiInfo::size_of_span, "size_of_span"},
    {&SerializerAbiInfo::size_of_error, "size_of_error"},
}};

std::string_view MismatchOf(const SerializerAbiInfo& library, const SerializerAbiInfo& host)
{
    return FindAbiMismatch(library, host).value_or("<compatible>");
}

TEST(SerializerAbiInfoTest, DescriptorOfTheSameBuildMatches)
{
    // Given the descriptor of this build
    const SerializerAbiInfo host = MakeSerializerAbiInfo();

    // When comparing the descriptor with itself
    // Then no mismatch is found
    EXPECT_FALSE(FindAbiMismatch(host, host).has_value());
}

TEST(SerializerAbiInfoTest, DescriptorDescribesTheBuild)
{
    // Given the ABI version and the types of this build
    // When creating the descriptor
    const SerializerAbiInfo info = MakeSerializerAbiInfo();

    // Then it holds the size of the descriptor, the ABI version and the sizes of the types that cross the boundary
    EXPECT_EQ(info.struct_size, sizeof(SerializerAbiInfo));
    EXPECT_EQ(info.abi_version, kSerializerAbiVersion);
    EXPECT_EQ(info.size_of_result_size_t, sizeof(score::Result<std::size_t>));
    EXPECT_EQ(info.size_of_result_void, sizeof(score::Result<void>));
    EXPECT_EQ(info.size_of_span, sizeof(score::cpp::span<std::uint8_t>));
    EXPECT_EQ(info.size_of_error, sizeof(score::result::Error));
}

TEST(SerializerAbiInfoTest, EveryFieldIsComparedAndNamedInTheMismatch)
{
    // Given the descriptor of this build
    const SerializerAbiInfo host = MakeSerializerAbiInfo();

    for (const auto& [field, name] : kAllFields)
    {
        // Given a library descriptor that differs from it in exactly this field
        SerializerAbiInfo library = host;
        library.*field += 1U;

        // When comparing the library descriptor with the one of the host
        // Then the mismatch names the field
        EXPECT_EQ(MismatchOf(library, host), name);
    }
}

TEST(SerializerAbiInfoTest, AbiVersionIsReportedBeforeTheOtherFields)
{
    // Given the descriptor of this build and the descriptor of a library of another revision, which differs in the
    // ABI version, the struct size and the compiler
    const SerializerAbiInfo host = MakeSerializerAbiInfo();

    // A library of another revision may be shorter than our descriptor, so its remaining fields must not be read.
    SerializerAbiInfo other_revision = host;
    other_revision.abi_version += 1U;
    other_revision.struct_size += 4U;
    other_revision.compiler += 1U;

    // When comparing the descriptors
    // Then the ABI version is reported before the struct size and the compiler
    EXPECT_EQ(MismatchOf(other_revision, host), "abi_version");
}

TEST(SerializerAbiInfoTest, StructSizeIsReportedBeforeTheFieldsBehindIt)
{
    // Given the descriptor of this build and the descriptor of a library with the same ABI version, which differs in
    // the struct size and the compiler
    const SerializerAbiInfo host = MakeSerializerAbiInfo();

    // A library of another revision may be shorter than our descriptor, so its remaining fields must not be read.
    SerializerAbiInfo other_revision = host;
    other_revision.struct_size += 4U;
    other_revision.compiler += 1U;

    // When comparing the descriptors
    // Then the struct size is reported before the compiler
    EXPECT_EQ(MismatchOf(other_revision, host), "struct_size");
}

TEST(SerializerAbiInfoTest, VersionAndSizeStayAtTheFirstTwoOffsets)
{
    // Given the descriptor of this build
    const SerializerAbiInfo info = MakeSerializerAbiInfo();

    // When reading the first two 32-bit words of its memory
    std::array<std::uint32_t, 2U> header{};
    static_assert(sizeof(header) <= sizeof(info));
    std::memcpy(header.data(), &info, sizeof(header));

    // Then they are the struct size and the ABI version
    EXPECT_EQ(header[0U], info.struct_size);
    EXPECT_EQ(header[1U], info.abi_version);
}

}  // namespace
}  // namespace score::mw::com::impl::serialization
