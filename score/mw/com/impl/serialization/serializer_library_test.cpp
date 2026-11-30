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
#include "score/mw/com/impl/serialization/serializer_abi.h"
#include "score/mw/com/impl/serialization/serializer_errc.h"

#include "tools/cpp/runfiles/runfiles.h"

#include <score/span.hpp>

#include "score/os/mocklib/dlfcn_mock.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <array>
#include <cerrno>
#include <cstdint>
#include <cstring>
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

using ::testing::_;
using ::testing::AnyNumber;
using ::testing::Return;
using ::testing::StrEq;

constexpr std::string_view kSuffix{"0123abcd"};
constexpr auto kFactorySymbol = "CreateSerializer_0123abcd";

class FakeSerializer final : public ISerializer
{
  public:
    score::Result<std::size_t> Serialize(const void*, score::cpp::span<std::uint8_t>) const noexcept override
    {
        return 0U;
    }
    score::Result<void> Deserialize(score::cpp::span<const std::uint8_t>, void*) const noexcept override
    {
        return {};
    }
    score::Result<std::size_t> GetMaxSerializedSize() const noexcept override
    {
        return 0U;
    }
};

// The library side is plain functions, so the fakes it hands out are global.
FakeSerializer fake_serializer{};
ISerializer* factory_result{&fake_serializer};
std::size_t destroy_calls{0U};

ISerializer* FakeCreate() noexcept
{
    return factory_result;
}

void FakeDestroy(ISerializer*) noexcept
{
    ++destroy_calls;
}

template <typename FunctionPointer>
void* AsSymbol(const FunctionPointer function) noexcept
{
    void* symbol{nullptr};
    std::memcpy(&symbol, &function, sizeof(symbol));
    return symbol;
}

score::cpp::expected<void*, os::Error> SymbolNotFound()
{
    return score::cpp::make_unexpected(os::Error::createFromErrno(ENOENT));
}

class SerializerLibraryWithDlfcnMockTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        factory_result = &fake_serializer;
        destroy_calls = 0U;
        ON_CALL(dlfcn_, dlopen(_, _)).WillByDefault(Return(handle_));
        ON_CALL(dlfcn_, dlclose(handle_)).WillByDefault(Return(score::cpp::expected_blank<os::Error>{}));
        ON_CALL(dlfcn_, dlsym(_, _)).WillByDefault(Return(SymbolNotFound()));
        ON_CALL(dlfcn_, dlsym(handle_, StrEq(kSerializerAbiInfoSymbol))).WillByDefault(Return(static_cast<void*>(&abi_info_)));
        ON_CALL(dlfcn_, dlsym(handle_, StrEq(kDestroySerializerSymbol)))
            .WillByDefault(Return(AsSymbol(&FakeDestroy)));
        ON_CALL(dlfcn_, dlsym(handle_, StrEq(kFactorySymbol))).WillByDefault(Return(AsSymbol(&FakeCreate)));
        EXPECT_CALL(dlfcn_, dlsym(_, _)).Times(AnyNumber());
    }

    score::Result<SerializerLibrary> Open()
    {
        return SerializerLibrary::Open("libmwcom_serializer_fake.so", MakeSerializerAbiInfo(), dlfcn_);
    }

    int library_{0};
    void* handle_{&library_};
    SerializerAbiInfo abi_info_{MakeSerializerAbiInfo()};
    ::testing::NiceMock<os::DlfcnMock> dlfcn_{};
};

TEST_F(SerializerLibraryWithDlfcnMockTest, FailingDlopenIsACreationFailure)
{
    // Given dlopen fails
    EXPECT_CALL(dlfcn_, dlopen(StrEq("libmwcom_serializer_fake.so"), _)).WillOnce(Return(SymbolNotFound()));
    EXPECT_CALL(dlfcn_, dlclose(_)).Times(0);

    // When opening the library
    const auto library = Open();

    // Then opening fails with a creation failed error
    ASSERT_FALSE(library.has_value());
    EXPECT_EQ(library.error(), MakeError(SerializerErrc::kCreationFailed));
}

TEST_F(SerializerLibraryWithDlfcnMockTest, MissingDescriptorIsIncompatibleAndUnloadsTheLibrary)
{
    // Given the library exports no ABI descriptor
    EXPECT_CALL(dlfcn_, dlsym(handle_, StrEq(kSerializerAbiInfoSymbol))).WillOnce(Return(SymbolNotFound()));
    EXPECT_CALL(dlfcn_, dlclose(handle_)).Times(1);

    // When opening the library
    const auto library = Open();

    // Then opening fails with an incompatible library error
    ASSERT_FALSE(library.has_value());
    EXPECT_EQ(library.error(), MakeError(SerializerErrc::kIncompatibleLibrary));
}

TEST_F(SerializerLibraryWithDlfcnMockTest, DifferentDescriptorIsIncompatibleAndUnloadsTheLibrary)
{
    // Given the library exports a descriptor of another ABI version
    abi_info_.abi_version = kSerializerAbiVersion + 1U;
    EXPECT_CALL(dlfcn_, dlclose(handle_)).Times(1);

    // When opening the library
    const auto library = Open();

    // Then opening fails with an incompatible library error
    ASSERT_FALSE(library.has_value());
    EXPECT_EQ(library.error(), MakeError(SerializerErrc::kIncompatibleLibrary));
}

TEST_F(SerializerLibraryWithDlfcnMockTest, MissingDestroyIsIncompatibleAndUnloadsTheLibrary)
{
    // Given the library exports no DestroySerializer
    EXPECT_CALL(dlfcn_, dlsym(handle_, StrEq(kDestroySerializerSymbol))).WillOnce(Return(SymbolNotFound()));
    EXPECT_CALL(dlfcn_, dlclose(handle_)).Times(1);

    // When opening the library
    const auto library = Open();

    // Then opening fails with an incompatible library error
    ASSERT_FALSE(library.has_value());
    EXPECT_EQ(library.error(), MakeError(SerializerErrc::kIncompatibleLibrary));
}

TEST_F(SerializerLibraryWithDlfcnMockTest, MissingFactoryIsACreationFailure)
{
    // Given an opened library without a factory for the requested suffix
    const auto library = Open();
    ASSERT_TRUE(library.has_value());

    // When creating a serializer
    const auto serializer = library.value().Create<int>("ffffffff");

    // Then creation fails with a creation failed error
    ASSERT_FALSE(serializer.has_value());
    EXPECT_EQ(serializer.error(), MakeError(SerializerErrc::kCreationFailed));
}

TEST_F(SerializerLibraryWithDlfcnMockTest, FactoryReturningNoSerializerIsACreationFailure)
{
    // Given an opened library whose factory returns no serializer
    factory_result = nullptr;
    const auto library = Open();
    ASSERT_TRUE(library.has_value());

    // When creating a serializer
    const auto serializer = library.value().Create<int>(kSuffix);

    // Then creation fails with a creation failed error
    ASSERT_FALSE(serializer.has_value());
    EXPECT_EQ(serializer.error(), MakeError(SerializerErrc::kCreationFailed));
}

TEST_F(SerializerLibraryWithDlfcnMockTest, LibraryIsUnloadedOnceAfterTheLastSerializerIsDestroyed)
{
    // Given a serializer created from an opened library
    EXPECT_CALL(dlfcn_, dlopen(_, os::Dlfcn::DlOpenFlag::kNow | os::Dlfcn::DlOpenFlag::kLocal));
    EXPECT_CALL(dlfcn_, dlclose(handle_)).Times(0);
    auto library = Open();
    ASSERT_TRUE(library.has_value());
    auto serializer = library.value().Create<int>(kSuffix);
    ASSERT_TRUE(serializer.has_value());

    // When the library is released first
    library = MakeUnexpected<SerializerLibrary>(MakeError(SerializerErrc::kInternalError));
    ::testing::Mock::VerifyAndClearExpectations(&dlfcn_);

    // Then the library is unloaded only when the serializer is destroyed, after the library destroyed it
    EXPECT_CALL(dlfcn_, dlclose(handle_)).WillOnce(Return(score::cpp::expected_blank<os::Error>{}));
    serializer = MakeUnexpected<TypedSerializer<int>>(MakeError(SerializerErrc::kInternalError));
    EXPECT_EQ(destroy_calls, 1U);
}

}  // namespace
}  // namespace score::mw::com::impl::serialization
