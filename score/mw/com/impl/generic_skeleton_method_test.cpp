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
#include "score/mw/com/impl/generic_skeleton_method.h"

#include "score/mw/com/impl/bindings/mock_binding/skeleton.h"
#include "score/mw/com/impl/bindings/mock_binding/skeleton_method.h"
#include "score/mw/com/impl/configuration/quality_type.h"
#include "score/mw/com/impl/instance_identifier.h"
#include "score/mw/com/impl/method_type.h"
#include "score/mw/com/impl/skeleton_base.h"
#include "score/result/result.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <array>
#include <cstddef>
#include <memory>
#include <optional>

namespace score::mw::com::impl
{

namespace
{
using ::testing::_;
using ::testing::Invoke;
using ::testing::Return;

constexpr auto kDummySize{16U};
const auto kInstanceSpecifier = InstanceSpecifier::Create(std::string{"abc/abc/TirePressurePort"}).value();
const auto kServiceIdentifier = make_ServiceIdentifierType("foo", 13, 37);
constexpr std::uint16_t kInstanceId{23U};
const ServiceInstanceDeployment kDeploymentInfo{kServiceIdentifier,
                                                LolaServiceInstanceDeployment{LolaServiceInstanceId{kInstanceId}},
                                                QualityType::kASIL_QM,
                                                kInstanceSpecifier};
constexpr std::uint16_t kServiceId{34U};
const ServiceTypeDeployment kTypeDeployment{LolaServiceTypeDeployment{kServiceId}};
const auto kInstanceIdWithLolaBinding = make_InstanceIdentifier(kDeploymentInfo, kTypeDeployment);

class EmptySkeleton final : public SkeletonBase
{
  public:
    using SkeletonBase::SkeletonBase;
};

TEST(SkeletonMethodTests, NotCopyable)
{
    static_assert(!std::is_copy_constructible<GenericSkeletonMethod>::value, "Is wrongly copyable");
    static_assert(!std::is_copy_assignable<GenericSkeletonMethod>::value, "Is wrongly copyable");
}

TEST(SkeletonMethodTests, IsMoveable)
{
    static_assert(std::is_move_constructible<GenericSkeletonMethod>::value, "Is not move constructible");
    static_assert(std::is_move_assignable<GenericSkeletonMethod>::value, "Is not move assignable");
}

class GenericSkeletonMethodFixture : public ::testing::Test
{
  public:
    void SetUp() override
    {
        ON_CALL(mock_method_binding_, RegisterHandler(_)).WillByDefault(Return(Result<void>{}));
    }

    GenericSkeletonMethodFixture& GivenASkeletonMethod()
    {
        auto mock_method_binding_ptr = std::make_unique<mock_binding::SkeletonMethodFacade>(mock_method_binding_);

        method_ = std::make_unique<GenericSkeletonMethod>(
            empty_skeleton_, method_name_, std::move(mock_method_binding_ptr), method_type_);
        EXPECT_EQ(&SkeletonBaseView{empty_skeleton_}.GetMethods().at(method_name_).get().Get(), static_cast<SkeletonMethodBase*>(method_.get()));
        return *this;
    }

    EmptySkeleton empty_skeleton_{std::make_unique<mock_binding::Skeleton>(), kInstanceIdWithLolaBinding};
    const std::string method_name_{"dummy_method"};
    MethodType method_type_;
    std::unique_ptr<GenericSkeletonMethod> method_{nullptr};
    mock_binding::SkeletonMethod mock_method_binding_{};
};

TEST_F(GenericSkeletonMethodFixture, AlreadyOfferedServiceFailsRegistration)
{
    EXPECT_CALL(mock_method_binding_, RegisterHandler(_)).Times(0);

    GivenASkeletonMethod();

    method_->SetServiceOffered(true);

    auto method = [](std::optional<score::cpp::span<std::byte>>, std::optional<score::cpp::span<std::byte>>) {};
    auto result = method_->RegisterHandler(method);

    EXPECT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ComErrc::kRegisterHandlerNotAllowedWhileOffered);
}

TEST_F(GenericSkeletonMethodFixture, AlreadyOfferedServiceFailsRegistrationWithQuality)
{
    EXPECT_CALL(mock_method_binding_, RegisterHandler(_)).Times(0);

    GivenASkeletonMethod();

    method_->SetServiceOffered(true);

    auto method = [](QualityType, std::optional<score::cpp::span<std::byte>>, std::optional<score::cpp::span<std::byte>>) {};
    auto result = method_->RegisterHandlerWithQuality(method);

    EXPECT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ComErrc::kRegisterHandlerNotAllowedWhileOffered);
}

TEST_F(GenericSkeletonMethodFixture, SpansPassThroughUnchanged)
{
    GivenASkeletonMethod();

    std::optional<SkeletonMethodBinding::TypeErasedHandler> captured_handler{};
    EXPECT_CALL(mock_method_binding_, RegisterHandler(_)).WillOnce(Invoke([&captured_handler](auto handler) {
                    captured_handler = std::move(handler);
                    return Result<void>();
                }));

    std::optional<score::cpp::span<std::byte>> received_in{};
    std::optional<score::cpp::span<std::byte>> received_ret{};
    ASSERT_TRUE(method_->RegisterHandler([&received_in, &received_ret](auto in, auto ret) {
                    received_in = in;
                    received_ret = ret;
                    (*ret)[0] = std::byte{0x10};
                }));

    std::array<std::byte, kDummySize> in_buffer{};
    std::array<std::byte, kDummySize> ret_buffer{};
    captured_handler.value()(QualityType::kASIL_QM,
                            score::cpp::span<std::byte>{in_buffer.data(), in_buffer.size()},
                            score::cpp::span<std::byte>{ret_buffer.data(), ret_buffer.size()});

    ASSERT_TRUE(received_in.has_value());
    EXPECT_EQ(received_in->data(), in_buffer.data());
    EXPECT_EQ(received_in->size(), in_buffer.size());
    ASSERT_TRUE(received_ret.has_value());
    EXPECT_EQ(received_ret->data(), ret_buffer.data());
    EXPECT_EQ(received_ret->size(), ret_buffer.size());
    EXPECT_EQ(ret_buffer[0], std::byte{0x10});
}

TEST_F(GenericSkeletonMethodFixture, NoInNoRetMethodRegisters)
{
    GivenASkeletonMethod();

    std::optional<SkeletonMethodBinding::TypeErasedHandler> captured_handler{};
    EXPECT_CALL(mock_method_binding_, RegisterHandler(_)).WillOnce(Invoke([&captured_handler](auto handler) {
                    captured_handler = std::move(handler);
                    return Result<void>();
                }));

    std::optional<score::cpp::span<std::byte>> received_in{};
    std::optional<score::cpp::span<std::byte>> received_ret{};
    ASSERT_TRUE(method_->RegisterHandler([&received_in, &received_ret](auto in, auto ret) {
                    received_in = in;
                    received_ret = ret;
                }));

    captured_handler.value()(QualityType::kASIL_QM,
                            std::nullopt,
                            std::nullopt);

    ASSERT_FALSE(received_in.has_value());
    ASSERT_FALSE(received_ret.has_value());
}

TEST_F(GenericSkeletonMethodFixture, InNoRetMethodRegisters)
{
    GivenASkeletonMethod();

    std::optional<SkeletonMethodBinding::TypeErasedHandler> captured_handler{};
    EXPECT_CALL(mock_method_binding_, RegisterHandler(_)).WillOnce(Invoke([&captured_handler](auto handler) {
                    captured_handler = std::move(handler);
                    return Result<void>();
                }));

    std::optional<score::cpp::span<std::byte>> received_in{};
    std::optional<score::cpp::span<std::byte>> received_ret{};
    ASSERT_TRUE(method_->RegisterHandler([&received_in, &received_ret](auto in, auto ret) {
                    received_in = in;
                    received_ret = ret;
                }));

    std::array<std::byte, kDummySize> in_buffer{};
    captured_handler.value()(QualityType::kASIL_QM,
                            score::cpp::span<std::byte>{in_buffer.data(), in_buffer.size()},
                            std::nullopt);

    ASSERT_TRUE(received_in.has_value());
    EXPECT_EQ(received_in->data(), in_buffer.data());
    EXPECT_EQ(received_in->size(), in_buffer.size());
    ASSERT_FALSE(received_ret.has_value());
}

TEST_F(GenericSkeletonMethodFixture, NoInRetMethodRegisters)
{
    GivenASkeletonMethod();

    std::optional<SkeletonMethodBinding::TypeErasedHandler> captured_handler{};
    EXPECT_CALL(mock_method_binding_, RegisterHandler(_)).WillOnce(Invoke([&captured_handler](auto handler) {
                    captured_handler = std::move(handler);
                    return Result<void>();
                }));

    std::optional<score::cpp::span<std::byte>> received_in{};
    std::optional<score::cpp::span<std::byte>> received_ret{};
    ASSERT_TRUE(method_->RegisterHandler([&received_in, &received_ret](auto in, auto ret) {
                    received_in = in;
                    received_ret = ret;
                    (*ret)[0] = std::byte{0x10};
                }));

    std::array<std::byte, kDummySize> ret_buffer{};
    captured_handler.value()(QualityType::kASIL_QM,
                            std::nullopt,
                            score::cpp::span<std::byte>{ret_buffer.data(), ret_buffer.size()});

    ASSERT_FALSE(received_in.has_value());
    ASSERT_TRUE(received_ret.has_value());
    EXPECT_EQ(received_ret->data(), ret_buffer.data());
    EXPECT_EQ(received_ret->size(), ret_buffer.size());
    EXPECT_EQ(ret_buffer[0], std::byte{0x10});
}

}  // namespace
}  // namespace score::mw::com::impl
