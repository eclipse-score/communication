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
#include "score/mw/com/impl/serialization/serializer_errc.h"

#include "tools/cpp/runfiles/runfiles.h"

#include <score/span.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace score::mw::com::impl::serialization
{
namespace
{

using bazel::tools::cpp::runfiles::Runfiles;

constexpr std::string_view kLibrary{"libmwcom_serializer_test.so"};
constexpr std::string_view kUint32Suffix{"uint32"};

#ifndef __QNX__
constexpr std::string_view kRunfilesDirectory{"score_communication/score/mw/com/impl/serialization/"};
#endif

class SerializerLibraryTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
#ifndef __QNX__
        std::string error{};
        runfiles_.reset(Runfiles::CreateForTest(&error));
        ASSERT_NE(runfiles_, nullptr) << error;
#endif
    }

    // Bazel provides the library as runfile. The QNX test runner has no runfiles for shared libraries; it puts them
    // on LD_LIBRARY_PATH, where dlopen finds them by name.
    std::string PathOf(const std::string_view library) const
    {
#ifdef __QNX__
        return std::string{library};
#else
        return runfiles_->Rlocation(std::string{kRunfilesDirectory}.append(library));
#endif
    }

#ifndef __QNX__
    std::unique_ptr<Runfiles> runfiles_;
#endif
};

TEST_F(SerializerLibraryTest, OpeningALibraryOfTheSameBuildSucceeds)
{
    // Given a library that was built with the same environment as the host
    // When opening the library
    const auto library = SerializerLibrary::Open(PathOf(kLibrary));

    // Then opening succeeds
    ASSERT_TRUE(library.has_value()) << library.error();
}

TEST_F(SerializerLibraryTest, SerializerOfAnOpenedLibraryRoundTripsASample)
{
    // Given an opened library with a serializer for std::uint32_t
    const auto library = SerializerLibrary::Open(PathOf(kLibrary));
    ASSERT_TRUE(library.has_value()) << library.error();

    // When creating the serializer
    const auto serializer = library.value().Create<std::uint32_t>(kUint32Suffix);
    ASSERT_TRUE(serializer.has_value()) << serializer.error();

    // Then it encodes a sample in big-endian order and decodes it again
    const std::uint32_t sample{0x01020304U};
    std::array<std::uint8_t, 4U> buffer{};
    const auto written = serializer.value().Serialize(sample, buffer);
    ASSERT_TRUE(written.has_value()) << written.error();
    EXPECT_EQ(written.value(), buffer.size());
    EXPECT_EQ(buffer, (std::array<std::uint8_t, 4U>{0x01U, 0x02U, 0x03U, 0x04U}));

    std::uint32_t decoded{};
    ASSERT_TRUE(serializer.value().Deserialize(buffer, decoded).has_value());
    EXPECT_EQ(decoded, sample);

    const auto max_size = serializer.value().GetMaxSerializedSize();
    ASSERT_TRUE(max_size.has_value());
    EXPECT_EQ(max_size.value(), buffer.size());
}

TEST_F(SerializerLibraryTest, OpeningAMissingLibraryFails)
{
    // Given the path of a library that does not exist
    // When opening the library
    const auto library = SerializerLibrary::Open("/nonexistent/libmwcom_serializer_missing.so");

    // Then opening fails with a creation failed error
    ASSERT_FALSE(library.has_value());
    EXPECT_EQ(library.error(), MakeError(SerializerErrc::kCreationFailed));
}

}  // namespace
}  // namespace score::mw::com::impl::serialization
