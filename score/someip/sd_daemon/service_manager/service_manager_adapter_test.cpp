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
#include "score/someip/sd_daemon/service_manager/service_manager_adapter.h"

#include "score/someip/sd_daemon/testing/fake_service_router.h"

#include "message/MessageBuilder.h"
#include "message/MessageComposer.h"
#include "message/MessageConstant.h"
#include "message/SDEntry.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <memory>

namespace score::someip::sd_daemon
{
namespace
{

constexpr auto kConfigPath{"score/someip/sd_daemon/testing/sd_daemon_test_config.json"};
constexpr std::uint16_t kClientId{0x0101U};

void Trace(const char* const requirements, const char* const given, const char* const when, const char* const then)
{
    ::testing::Test::RecordProperty("lobster-tracing", requirements);
    ::testing::Test::RecordProperty("given", given);
    ::testing::Test::RecordProperty("when", when);
    ::testing::Test::RecordProperty("then", then);
}

std::shared_ptr<lgsomeip::MessageSD> ClientMessage(const std::uint8_t type,
                                                   const std::uint16_t service,
                                                   const std::uint16_t instance,
                                                   const std::uint8_t major)
{
    auto message = lgsomeip::MessageBuilder::create<lgsomeip::SOMEIPSD>();
    message->set_request_id(static_cast<std::uint32_t>(kClientId) << 16U);
    lgsomeip::SDEntry entry{type};
    entry.set_service_id(service);
    entry.set_instance_id(instance);
    entry.set_major_version(major);
    entry.set_ttl(lgsomeip::SOMEIP_DEFAULT_TTL_ON);
    static_cast<void>(lgsomeip::MessageComposer::add_entry(message, &entry, nullptr));
    return message;
}

class ServiceManagerAdapterTest : public ::testing::Test
{
  protected:
    std::shared_ptr<testing::FakeServiceRouter> router_{std::make_shared<testing::FakeServiceRouter>()};
    std::unique_ptr<lgsomeip::ServiceManager> service_manager_{
        std::make_unique<lgsomeip::ServiceManager>("sd_daemon_test", kConfigPath, router_)};
    ServiceManagerAdapter adapter_{*service_manager_};
};

TEST_F(ServiceManagerAdapterTest, InitReportsFailureInsteadOfPropagatingAnException)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_ExceptionContainment",
          "a service manager adapter whose service router throws during initialization",
          "the adapter is initialized",
          "initialization reports a failure and no exception leaves the adapter");

    router_->throw_on_init = true;

    EXPECT_FALSE(adapter_.Init());
}

TEST_F(ServiceManagerAdapterTest, InitSucceedsWithWorkingRouter)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_ExceptionContainment",
          "a service manager adapter with a working service router",
          "the adapter is initialized",
          "initialization reports success");

    EXPECT_TRUE(adapter_.Init());
}

TEST_F(ServiceManagerAdapterTest, RejectsMissingClientMessage)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_ExceptionContainment",
          "an initialized service manager adapter",
          "an empty client SD message is passed",
          "the message is rejected");

    ASSERT_TRUE(adapter_.Init());

    EXPECT_FALSE(adapter_.OnInternalMessage(nullptr));
}

TEST_F(ServiceManagerAdapterTest, ForwardsClientOfferToTheStateMachine)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_OfferService",
          "an initialized service manager adapter and a configured provided service instance",
          "an offer of that instance by a client is passed and the state machine is destroyed",
          "the offer is accepted and the state machine adds exactly one route for it");

    ASSERT_TRUE(adapter_.Init());

    EXPECT_TRUE(adapter_.OnInternalMessage(
        ClientMessage(lgsomeip::SOMEIP_SD_ENTRY::OFFERSERVICE::TYPEID, 0x2345U, 0x0001U, 2U)));
    service_manager_.reset();

    EXPECT_EQ(router_->add_route_calls.load(), 1U);
}

TEST_F(ServiceManagerAdapterTest, ForwardsFindServiceAndDisconnect)
{
    Trace("SomeipSdDaemon.CR_SdDaemon_RequestService,SomeipSdDaemon.CR_SdDaemon_ClientDisconnect",
          "an initialized service manager adapter",
          "a client finds a configured service instance and then disconnects",
          "both are accepted by the state machine");

    ASSERT_TRUE(adapter_.Init());

    EXPECT_TRUE(adapter_.OnInternalMessage(
        ClientMessage(lgsomeip::SOMEIP_SD_ENTRY::FINDSERVICE::TYPEID, 0x1234U, 0x5678U, 1U)));
    EXPECT_TRUE(adapter_.OnDisconnectedApplication(kClientId));
}

}  // namespace
}  // namespace score::someip::sd_daemon
