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
#include "score/someip/routing_module/tx_handler/tx_handler.h"
#include "score/someip/routing_control_protocol/routing_control_protocol.h"
#include "score/someip/routing_module/lola_mapping/lola_mapping.h"
#include "score/someip/routing_module/someip_header/someip_message_header.h"
#include "score/someip/routing_module/udp_transport/test/fake_udp_transport.h"
#include "score/someip/routing_module/udp_transport/udp_transport.h"

#include "score/filesystem/path.h"
#include "score/mw/com/runtime.h"
#include "score/mw/com/runtime_configuration.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <new>
#include <string>
#include <thread>

namespace
{

using score::someip::routing_control_protocol::Message;
using score::someip::routing_control_protocol::Opcode;
using score::someip::routing_module::EventSample;
using score::someip::routing_module::ServiceInstance;
using score::someip::routing_module::TxHandler;
using score::someip::routing_module::test::FakeUdpTransport;

constexpr std::uint16_t kInstance{1U};
constexpr std::uint16_t kEvent{0x8001U};
constexpr std::uint16_t kLocalPort{30511U};
constexpr std::uint16_t kRemotePort{30512U};
const score::someip::routing_module::Endpoint kRemoteSubscriber{
    score::someip::routing_control_protocol::Ipv4Address{127U, 0U, 0U, 1U},
    kRemotePort};
std::atomic<std::size_t> wakeup_count{0U};
thread_local bool fail_next_nothrow_allocation{false};

std::uint16_t Service()
{
    static const auto service = static_cast<std::uint16_t>(0x5000U | (static_cast<unsigned int>(::getpid()) & 0x0FFFU));
    return service;
}

const std::string& EventName()
{
    static const std::string event_name = score::someip::routing_module::LolaEventName(kEvent);
    return event_name;
}

std::string WriteLolaConfig()
{
    const char* const test_tmpdir = std::getenv("TEST_TMPDIR");
    const std::filesystem::path directory =
        (test_tmpdir != nullptr) ? std::filesystem::path{test_tmpdir} : std::filesystem::temp_directory_path();
    const std::filesystem::path path = directory / ("tx_handler_test_" + std::to_string(::getpid()) + ".json");
    std::ofstream{path}
        << R"({"serviceTypes":[{"serviceTypeName":"/someip/tx_service","version":{"major":1,"minor":0},)"
           R"("bindings":[{"binding":"SHM","serviceId":)"
        << Service() << R"(,"events":[{"eventName":")" << EventName()
        << R"(","eventId":1}]}]}],)"
           R"("serviceInstances":[{"instanceSpecifier":")"
        << score::someip::routing_module::LolaInstanceSpecifier(Service(), kInstance)
        << R"(","serviceTypeName":"/someip/tx_service","version":{"major":1,"minor":0},"instances":[{)"
           R"("instanceId":1,"asil-level":"QM","binding":"SHM","events":[{"eventName":")"
        << EventName() << R"(","numberOfSampleSlots":4,"maxSubscribers":1}]}]}]})";
    return path.string();
}

Message AddLocalService()
{
    Message message{};
    message.opcode = Opcode::kAddLocalService;
    message.service = Service();
    message.instance = kInstance;
    message.local_port = kLocalPort;
    message.major = 1U;
    message.events.push_back(kEvent);
    return message;
}

class LocalProvider final
{
  public:
    explicit LocalProvider(score::mw::com::GenericSkeleton skeleton) noexcept : skeleton_{std::move(skeleton)} {}

    static std::unique_ptr<LocalProvider> Create(const std::size_t sample_size = sizeof(EventSample),
                                                 const std::size_t sample_alignment = alignof(EventSample))
    {
        const auto specifier = score::mw::com::InstanceSpecifier::Create(
            score::someip::routing_module::LolaInstanceSpecifier(Service(), kInstance));
        if (!specifier.has_value())
        {
            return nullptr;
        }
        const score::mw::com::EventInfo event_info{EventName(),
                                                   score::mw::com::DataTypeMetaInfo{sample_size, sample_alignment}};
        score::mw::com::GenericSkeletonServiceElementInfo elements{};
        elements.events = score::cpp::span<const score::mw::com::EventInfo>{&event_info, 1U};
        auto skeleton = score::mw::com::GenericSkeleton::Create(specifier.value(), elements);
        if (!skeleton.has_value())
        {
            return nullptr;
        }
        auto provider = std::make_unique<LocalProvider>(std::move(skeleton).value());
        auto events = provider->skeleton_.GetEvents();
        const auto event = events.find(EventName());
        if (event == events.end())
        {
            return nullptr;
        }
        provider->event_ = &event->second;
        const auto registration = provider->event_->SetReceiveHandlerRegistrationChangedHandler(
            [provider_ptr = provider.get()](const bool registered) noexcept {
                provider_ptr->has_proxy_subscriber_.store(registered, std::memory_order_release);
            });
        if (!registration.has_value())
        {
            return nullptr;
        }
        if (!provider->Offer())
        {
            return nullptr;
        }
        return provider;
    }

    ~LocalProvider() noexcept
    {
        Stop();
        if (event_ != nullptr)
        {
            static_cast<void>(event_->UnsetReceiveHandlerRegistrationChangedHandler());
        }
    }

    LocalProvider(const LocalProvider&) = delete;
    LocalProvider& operator=(const LocalProvider&) = delete;
    LocalProvider(LocalProvider&&) = delete;
    LocalProvider& operator=(LocalProvider&&) = delete;

    bool Publish(const EventSample& sample)
    {
        const auto event = skeleton_.GetEvents().find(EventName());
        if (event == skeleton_.GetEvents().cend())
        {
            return false;
        }
        auto allocation = event->second.Allocate();
        if (!allocation.has_value())
        {
            return false;
        }
        auto sample_slot = std::move(allocation).value();
        *static_cast<EventSample*>(sample_slot.Get()) = sample;
        return event->second.Send(std::move(sample_slot)).has_value();
    }

    bool HasProxySubscriber() const noexcept
    {
        return has_proxy_subscriber_.load(std::memory_order_acquire);
    }

    void Stop() noexcept
    {
        if (offered_)
        {
            skeleton_.StopOfferService();
            offered_ = false;
        }
    }

  private:
    bool Offer()
    {
        const auto result = skeleton_.OfferService();
        offered_ = result.has_value();
        return offered_;
    }

    score::mw::com::GenericSkeleton skeleton_;
    score::mw::com::GenericSkeletonEvent* event_{nullptr};
    std::atomic<bool> has_proxy_subscriber_{false};
    bool offered_{false};
};

void Trace(const char* const requirements, const char* const given, const char* const when, const char* const then)
{
    ::testing::Test::RecordProperty("lobster-tracing", requirements);
    ::testing::Test::RecordProperty("given", given);
    ::testing::Test::RecordProperty("when", when);
    ::testing::Test::RecordProperty("then", then);
}

bool PumpUntil(TxHandler& handler, const FakeUdpTransport& transport, const std::size_t count)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{3};
    while (std::chrono::steady_clock::now() < deadline)
    {
        handler.ProcessPendingSamples();
        if (transport.DatagramCount() >= count)
        {
            return true;
        }
        std::this_thread::yield();
    }
    handler.ProcessPendingSamples();
    return transport.DatagramCount() >= count;
}

bool PublishUntilSent(LocalProvider& provider,
                      TxHandler& handler,
                      FakeUdpTransport& transport,
                      const EventSample& sample,
                      const std::size_t count)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{3};
    while (std::chrono::steady_clock::now() < deadline)
    {
        static_cast<void>(provider.Publish(sample));
        handler.ProcessPendingSamples();
        if (transport.DatagramCount() >= count)
        {
            return true;
        }
        std::this_thread::yield();
    }
    return transport.DatagramCount() >= count;
}

bool PublishUntilPayload(LocalProvider& provider,
                         TxHandler& handler,
                         const FakeUdpTransport& transport,
                         const EventSample& sample,
                         const std::uint8_t expected_payload)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{3};
    while (std::chrono::steady_clock::now() < deadline)
    {
        static_cast<void>(provider.Publish(sample));
        handler.ProcessPendingSamples();
        for (std::size_t index = 0U; index < transport.DatagramCount(); ++index)
        {
            const auto& datagram = transport.GetDatagram(index);
            if ((datagram.payload_size > 0U) && (datagram.payload[0U] == expected_payload))
            {
                return true;
            }
        }
        std::this_thread::yield();
    }
    return false;
}

class TxHandlerTest : public ::testing::Test
{
  protected:
    static void SetUpTestSuite()
    {
        static const bool initialized = []() {
            score::mw::com::runtime::InitializeRuntime(
                score::mw::com::runtime::RuntimeConfiguration{score::filesystem::Path{WriteLolaConfig()}});
            return true;
        }();
        static_cast<void>(initialized);
    }

    void SetUp() override
    {
        wakeup_count.store(0U, std::memory_order_relaxed);
    }

    FakeUdpTransport transport_{};
    TxHandler handler_{};
};

TEST_F(TxHandlerTest, DiscoversAlreadyOfferedProviderAndRetainsSampleUntilTransportRelease)
{
    Trace(
        "RoutingModule.CR_RoutingModule_LocalProviderAvailability,RoutingModule.CR_RoutingModule_AddLocalService,"
        "RoutingModule.CR_RoutingModule_RemoteSubscriptions,RoutingModule.CR_RoutingModule_TransmitSampleLifetime,"
        "RoutingModule.CR_RoutingModule_TransmitProxyLifetime,RoutingModule.CR_RoutingModule_RemoveLocalService",
        "an offered local LoLa provider and a remote subscriber before service registration",
        "the service is registered, sends a sample, is removed, and the fake transport releases its send",
        "the sample is forwarded and remains readable until release, while removal prevents further TX");

    auto provider = LocalProvider::Create();
    ASSERT_NE(provider, nullptr);
    const Message command = AddLocalService();
    ASSERT_EQ(handler_.AddLocalService(command), score::someip::routing_module::CommandResult::kApplied);
    EXPECT_EQ(handler_.AddLocalService(command), score::someip::routing_module::CommandResult::kRejected);
    const score::someip::routing_module::ServiceInstance service_instance{Service(), kInstance};
    ASSERT_EQ(handler_.AddRemoteSubscription(service_instance, kEvent, kRemoteSubscriber),
              score::someip::routing_module::CommandResult::kApplied);
    EXPECT_EQ(handler_.AddRemoteSubscription(service_instance, kEvent, kRemoteSubscriber),
              score::someip::routing_module::CommandResult::kApplied);
    handler_.ProcessPendingSamples();
    EXPECT_EQ(transport_.DatagramCount(), 0U);

    constexpr std::array<std::uint8_t, 4U> kPayload{0x11U, 0x22U, 0x33U, 0x44U};
    EventSample sample{};
    sample.size = static_cast<std::uint32_t>(kPayload.size());
    std::copy(kPayload.begin(), kPayload.end(), sample.payload.begin());
    ASSERT_TRUE(provider->Publish(sample));
    ASSERT_TRUE(PumpUntil(handler_, transport_, 1U));
    EXPECT_TRUE(provider->HasProxySubscriber());

    ASSERT_EQ(transport_.PendingCount(), 1U);
    const auto* const retained_payload = transport_.GetDatagram(0U).payload;
    ASSERT_NE(retained_payload, nullptr);
    EXPECT_TRUE(std::equal(kPayload.begin(), kPayload.end(), retained_payload));
    EXPECT_EQ(transport_.GetDatagram(0U).payload_size, kPayload.size());
    EXPECT_EQ(transport_.GetDatagram(0U).destination_ip, kRemoteSubscriber.address);
    EXPECT_EQ(transport_.GetDatagram(0U).destination_port, kRemotePort);

    ASSERT_EQ(handler_.RemoveLocalService(service_instance), score::someip::routing_module::CommandResult::kApplied);
    handler_.ProcessPendingSamples();
    EXPECT_TRUE(provider->HasProxySubscriber());
    EXPECT_TRUE(std::equal(kPayload.begin(), kPayload.end(), retained_payload));
    bool released{false};
    std::thread release_thread{[this, &released]() {
        released = transport_.ReleasePending(0U);
    }};
    release_thread.join();
    ASSERT_TRUE(released);
    EXPECT_TRUE(std::equal(kPayload.begin(), kPayload.end(), retained_payload));
    handler_.ProcessPendingSamples();
    EXPECT_FALSE(provider->HasProxySubscriber());

    EventSample second_sample{};
    second_sample.size = static_cast<std::uint32_t>(kPayload.size());
    std::copy(kPayload.begin(), kPayload.end(), second_sample.payload.begin());
    EXPECT_TRUE(provider->Publish(second_sample));
    handler_.ProcessPendingSamples();
    EXPECT_EQ(transport_.DatagramCount(), 1U);
    EXPECT_EQ(transport_.PendingCount(), 0U);
}

TEST_F(TxHandlerTest, ForwardsNotificationHeaderAndReplaysFieldToNewSubscriber)
{
    Trace(
        "RoutingModule.CR_RoutingModule_NotificationFanout,RoutingModule.CR_RoutingModule_InitialFieldValue,"
        "RoutingModule.CR_RoutingModule_TransmitHeader,RoutingModule.CR_RoutingModule_TransmitSessionId",
        "an offered field provider and one remote subscriber",
        "the field is published, a second subscriber is added and renewed, and another value is published",
        "replay uses a new session and both subscribers get the next notification with the same session");
    auto provider = LocalProvider::Create();
    ASSERT_NE(provider, nullptr);
    Message command = AddLocalService();
    command.fields.push_back(kEvent);
    const ServiceInstance service_instance{Service(), kInstance};
    ASSERT_EQ(handler_.AddLocalService(command), score::someip::routing_module::CommandResult::kApplied);
    ASSERT_EQ(handler_.AddRemoteSubscription(service_instance, kEvent, kRemoteSubscriber),
              score::someip::routing_module::CommandResult::kApplied);

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{3};
    while (!provider->HasProxySubscriber() && (std::chrono::steady_clock::now() < deadline))
    {
        handler_.ProcessPendingSamples();
        std::this_thread::yield();
    }
    ASSERT_TRUE(provider->HasProxySubscriber());

    EventSample sample{};
    sample.size = 2U;
    sample.payload[0U] = 0xA1U;
    sample.payload[1U] = 0xB2U;
    ASSERT_TRUE(provider->Publish(sample));
    ASSERT_TRUE(PumpUntil(handler_, transport_, 1U));
    ASSERT_EQ(transport_.DatagramCount(), 1U);
    const auto first = transport_.GetDatagram(0U);
    const auto first_header = score::someip::routing_module::SomeipMessageHeaderParser::Parse(
        first.header, first.header.size() + first.payload_size);
    ASSERT_TRUE(first_header.has_value());
    EXPECT_EQ(first.local_port, kLocalPort);
    EXPECT_EQ(first_header->service_id, Service());
    EXPECT_EQ(first_header->method_or_event_id, kEvent);
    EXPECT_EQ(first_header->client_id, 0U);
    EXPECT_EQ(first_header->session_id, 1U);
    EXPECT_EQ(first_header->interface_version, command.major);
    EXPECT_EQ(first_header->message_type, score::someip::routing_module::kSomeipNotificationMessageType);
    EXPECT_EQ(first_header->return_code, 0U);
    EXPECT_EQ(first_header->payload_size, 2U);

    const score::someip::routing_module::Endpoint second_subscriber{
        score::someip::routing_control_protocol::Ipv4Address{127U, 0U, 0U, 1U},
        static_cast<std::uint16_t>(kRemotePort + 1U)};
    ASSERT_EQ(handler_.AddRemoteSubscription(service_instance, kEvent, second_subscriber),
              score::someip::routing_module::CommandResult::kApplied);
    ASSERT_EQ(transport_.DatagramCount(), 2U);
    const auto& replay = transport_.GetDatagram(1U);
    const auto replay_header = score::someip::routing_module::SomeipMessageHeaderParser::Parse(
        replay.header, replay.header.size() + replay.payload_size);
    ASSERT_TRUE(replay_header.has_value());
    EXPECT_EQ(replay.destination_port, second_subscriber.port);
    EXPECT_EQ(replay_header->session_id, 2U);
    EXPECT_EQ(replay_header->payload_size, 2U);
    EXPECT_EQ(replay.payload, first.payload);
    EXPECT_EQ(replay.payload[0U], sample.payload[0U]);
    EXPECT_EQ(replay.payload[1U], sample.payload[1U]);
    EXPECT_EQ(handler_.AddRemoteSubscription(service_instance, kEvent, second_subscriber),
              score::someip::routing_module::CommandResult::kApplied);
    EXPECT_EQ(transport_.DatagramCount(), 2U);

    ASSERT_TRUE(transport_.ReleasePending(0U));
    ASSERT_TRUE(transport_.ReleasePending(0U));
    handler_.ProcessPendingSamples();
    sample.payload[0U] = 0xC3U;
    ASSERT_TRUE(provider->Publish(sample));
    ASSERT_TRUE(PumpUntil(handler_, transport_, 4U));
    ASSERT_EQ(transport_.DatagramCount(), 4U);
    const auto& first_recipient = transport_.GetDatagram(2U);
    const auto& second_recipient = transport_.GetDatagram(3U);
    const auto first_recipient_header = score::someip::routing_module::SomeipMessageHeaderParser::Parse(
        first_recipient.header, first_recipient.header.size() + first_recipient.payload_size);
    const auto second_recipient_header = score::someip::routing_module::SomeipMessageHeaderParser::Parse(
        second_recipient.header, second_recipient.header.size() + second_recipient.payload_size);
    ASSERT_TRUE(first_recipient_header.has_value());
    ASSERT_TRUE(second_recipient_header.has_value());
    EXPECT_EQ(first_recipient.destination_port, kRemotePort);
    EXPECT_EQ(second_recipient.destination_port, second_subscriber.port);
    EXPECT_EQ(first_recipient_header->session_id, 3U);
    EXPECT_EQ(second_recipient_header->session_id, 3U);
    EXPECT_EQ(first_recipient.payload[0U], 0xC3U);
    EXPECT_EQ(second_recipient.payload[0U], 0xC3U);
    ASSERT_TRUE(transport_.ReleasePending(0U));
    ASSERT_TRUE(transport_.ReleasePending(0U));
    handler_.ProcessPendingSamples();
    EXPECT_EQ(handler_.RemoveLocalService(service_instance), score::someip::routing_module::CommandResult::kApplied);
    handler_.ProcessPendingSamples();
    provider->Stop();
}

TEST_F(TxHandlerTest, ForwardsAnEmptyNotificationPayload)
{
    Trace("RoutingModule.CR_RoutingModule_EmptyPayload,RoutingModule.CR_RoutingModule_TransmitHeader",
          "an offered local provider and a remote event subscriber",
          "the provider sends an empty sample",
          "a notification with zero payload and the minimum SOME/IP length is forwarded");
    auto provider = LocalProvider::Create();
    ASSERT_NE(provider, nullptr);
    const ServiceInstance service_instance{Service(), kInstance};
    ASSERT_EQ(handler_.AddLocalService(AddLocalService()), score::someip::routing_module::CommandResult::kApplied);
    ASSERT_EQ(handler_.AddRemoteSubscription(service_instance, kEvent, kRemoteSubscriber),
              score::someip::routing_module::CommandResult::kApplied);
    const EventSample sample{};
    ASSERT_TRUE(PublishUntilSent(*provider, handler_, transport_, sample, 1U));
    const auto& datagram = transport_.GetDatagram(0U);
    EXPECT_EQ(datagram.payload_size, 0U);
    const auto header = score::someip::routing_module::SomeipMessageHeaderParser::Parse(datagram.header, 16U);
    ASSERT_TRUE(header.has_value());
    EXPECT_EQ(header->message_size, 16U);
    EXPECT_EQ(header->payload_size, 0U);
    while (transport_.PendingCount() > 0U)
    {
        ASSERT_TRUE(transport_.ReleasePending(0U));
    }
    handler_.ProcessPendingSamples();
    EXPECT_EQ(handler_.RemoveLocalService(service_instance), score::someip::routing_module::CommandResult::kApplied);
    handler_.ProcessPendingSamples();
    provider->Stop();
}

TEST_F(TxHandlerTest, ContinuesFanoutWhenOneTransportSubmissionFails)
{
    Trace("RoutingModule.CR_RoutingModule_NotificationFanout",
          "a local provider with two remote subscribers and a transport that rejects the first submission",
          "the provider publishes a sample and the transport releases each submission immediately",
          "both subscribers are attempted and the failed submission does not prevent the second send");
    auto provider = LocalProvider::Create();
    ASSERT_NE(provider, nullptr);
    const ServiceInstance service_instance{Service(), kInstance};
    ASSERT_EQ(handler_.AddLocalService(AddLocalService()), score::someip::routing_module::CommandResult::kApplied);
    ASSERT_EQ(handler_.AddRemoteSubscription(service_instance, kEvent, kRemoteSubscriber),
              score::someip::routing_module::CommandResult::kApplied);
    const score::someip::routing_module::Endpoint second_subscriber{
        score::someip::routing_control_protocol::Ipv4Address{127U, 0U, 0U, 1U},
        static_cast<std::uint16_t>(kRemotePort + 1U)};
    ASSERT_EQ(handler_.AddRemoteSubscription(service_instance, kEvent, second_subscriber),
              score::someip::routing_module::CommandResult::kApplied);
    transport_.SetNextResult(ENOBUFS);
    transport_.ReleaseBeforeReturn(true);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{3};
    while (!provider->HasProxySubscriber() && (std::chrono::steady_clock::now() < deadline))
    {
        handler_.ProcessPendingSamples();
        std::this_thread::yield();
    }
    ASSERT_TRUE(provider->HasProxySubscriber());
    EventSample sample{};
    sample.size = 1U;
    sample.payload[0U] = 0x5AU;
    ASSERT_TRUE(provider->Publish(sample));
    ASSERT_TRUE(PumpUntil(handler_, transport_, 2U));
    ASSERT_EQ(transport_.DatagramCount(), 2U);
    EXPECT_EQ(transport_.GetDatagram(0U).destination_port, kRemotePort);
    EXPECT_EQ(transport_.GetDatagram(1U).destination_port, second_subscriber.port);
    EXPECT_EQ(transport_.PendingCount(), 0U);
    handler_.ProcessPendingSamples();
    EXPECT_EQ(handler_.RemoveLocalService(service_instance), score::someip::routing_module::CommandResult::kApplied);
    handler_.ProcessPendingSamples();
    provider->Stop();
}

TEST_F(TxHandlerTest, ContinuesFanoutWhenSendContextAllocationFails)
{
    Trace("RoutingModule.CR_RoutingModule_NotificationFanout",
          "a local provider with two remote subscribers",
          "allocation of the first send context fails",
          "the first recipient is skipped and the second recipient still receives the notification");
    auto provider = LocalProvider::Create();
    ASSERT_NE(provider, nullptr);
    const ServiceInstance service_instance{Service(), kInstance};
    ASSERT_EQ(handler_.AddLocalService(AddLocalService()), score::someip::routing_module::CommandResult::kApplied);
    ASSERT_EQ(handler_.AddRemoteSubscription(service_instance, kEvent, kRemoteSubscriber),
              score::someip::routing_module::CommandResult::kApplied);
    const score::someip::routing_module::Endpoint second_subscriber{
        score::someip::routing_control_protocol::Ipv4Address{127U, 0U, 0U, 1U},
        static_cast<std::uint16_t>(kRemotePort + 1U)};
    ASSERT_EQ(handler_.AddRemoteSubscription(service_instance, kEvent, second_subscriber),
              score::someip::routing_module::CommandResult::kApplied);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{3};
    while (!provider->HasProxySubscriber() && (std::chrono::steady_clock::now() < deadline))
    {
        handler_.ProcessPendingSamples();
        std::this_thread::yield();
    }
    ASSERT_TRUE(provider->HasProxySubscriber());
    EventSample sample{};
    sample.size = 1U;
    sample.payload[0U] = 0x4DU;
    ASSERT_TRUE(provider->Publish(sample));
    fail_next_nothrow_allocation = true;
    const auto send_deadline = std::chrono::steady_clock::now() + std::chrono::seconds{3};
    while ((transport_.DatagramCount() == 0U) && (std::chrono::steady_clock::now() < send_deadline))
    {
        handler_.ProcessPendingSamples();
        std::this_thread::yield();
    }
    const bool allocation_failed = !fail_next_nothrow_allocation;
    fail_next_nothrow_allocation = false;
    ASSERT_TRUE(allocation_failed);
    ASSERT_EQ(transport_.DatagramCount(), 1U);
    EXPECT_EQ(transport_.GetDatagram(0U).destination_port, second_subscriber.port);
    EXPECT_EQ(transport_.GetDatagram(0U).payload[0U], 0x4DU);
    ASSERT_TRUE(transport_.ReleasePending(0U));
    handler_.ProcessPendingSamples();
    EXPECT_EQ(handler_.RemoveLocalService(service_instance), score::someip::routing_module::CommandResult::kApplied);
    handler_.ProcessPendingSamples();
    provider->Stop();
}

TEST_F(TxHandlerTest, RemoveAllRetainsFieldSampleUntilEverySendIsReleased)
{
    Trace(
        "RoutingModule.CR_RoutingModule_ControllerShutdown,RoutingModule.CR_RoutingModule_FieldCacheRelease,"
        "RoutingModule.CR_RoutingModule_TransmitSampleLifetime,RoutingModule.CR_RoutingModule_TransmitProxyLifetime",
        "a cached field sample sent to two remote subscribers with both sends outstanding",
        "all routing state is removed and the sends are released in reverse order",
        "the sample and proxy survive the first release and the proxy unsubscribes after the last release");
    auto provider = LocalProvider::Create();
    ASSERT_NE(provider, nullptr);
    Message command = AddLocalService();
    command.fields.push_back(kEvent);
    const ServiceInstance service_instance{Service(), kInstance};
    ASSERT_EQ(handler_.AddLocalService(command), score::someip::routing_module::CommandResult::kApplied);
    ASSERT_EQ(handler_.AddRemoteSubscription(service_instance, kEvent, kRemoteSubscriber),
              score::someip::routing_module::CommandResult::kApplied);
    const score::someip::routing_module::Endpoint second_subscriber{
        score::someip::routing_control_protocol::Ipv4Address{127U, 0U, 0U, 1U},
        static_cast<std::uint16_t>(kRemotePort + 1U)};
    ASSERT_EQ(handler_.AddRemoteSubscription(service_instance, kEvent, second_subscriber),
              score::someip::routing_module::CommandResult::kApplied);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{3};
    while (!provider->HasProxySubscriber() && (std::chrono::steady_clock::now() < deadline))
    {
        handler_.ProcessPendingSamples();
        std::this_thread::yield();
    }
    ASSERT_TRUE(provider->HasProxySubscriber());
    EventSample sample{};
    sample.size = 1U;
    sample.payload[0U] = 0x7CU;
    ASSERT_TRUE(provider->Publish(sample));
    ASSERT_TRUE(PumpUntil(handler_, transport_, 2U));
    ASSERT_EQ(transport_.PendingCount(), 2U);
    const auto* const retained_payload = transport_.GetDatagram(0U).payload;
    ASSERT_NE(retained_payload, nullptr);

    handler_.RemoveAll();
    handler_.ProcessPendingSamples();
    EXPECT_TRUE(provider->HasProxySubscriber());
    EXPECT_EQ(retained_payload[0U], 0x7CU);
    ASSERT_TRUE(transport_.ReleasePending(1U));
    handler_.ProcessPendingSamples();
    EXPECT_TRUE(provider->HasProxySubscriber());
    EXPECT_EQ(retained_payload[0U], 0x7CU);
    ASSERT_TRUE(transport_.ReleasePending(0U));
    handler_.ProcessPendingSamples();
    EXPECT_FALSE(provider->HasProxySubscriber());
    EXPECT_EQ(handler_.AddRemoteSubscription(service_instance, kEvent, kRemoteSubscriber),
              score::someip::routing_module::CommandResult::kRejected);
    provider->Stop();
}

TEST_F(TxHandlerTest, DropsOversizedSampleAndForwardsTheFollowingValidSample)
{
    Trace("RoutingModule.CR_RoutingModule_OversizedPayload",
          "a local event provider and a remote subscriber",
          "the provider publishes a sample with an invalid size followed by a valid sample",
          "the invalid sample is dropped and only the valid notification is sent");
    auto provider = LocalProvider::Create();
    ASSERT_NE(provider, nullptr);
    const ServiceInstance service_instance{Service(), kInstance};
    ASSERT_EQ(handler_.AddLocalService(AddLocalService()), score::someip::routing_module::CommandResult::kApplied);
    ASSERT_EQ(handler_.AddRemoteSubscription(service_instance, kEvent, kRemoteSubscriber),
              score::someip::routing_module::CommandResult::kApplied);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{3};
    while (!provider->HasProxySubscriber() && (std::chrono::steady_clock::now() < deadline))
    {
        handler_.ProcessPendingSamples();
        std::this_thread::yield();
    }
    ASSERT_TRUE(provider->HasProxySubscriber());
    EventSample sample{};
    sample.size = static_cast<std::uint32_t>(sample.payload.size() + 1U);
    ASSERT_TRUE(provider->Publish(sample));
    sample.size = 1U;
    sample.payload[0U] = 0x6BU;
    ASSERT_TRUE(provider->Publish(sample));
    ASSERT_TRUE(PumpUntil(handler_, transport_, 1U));
    EXPECT_EQ(transport_.DatagramCount(), 1U);
    EXPECT_EQ(transport_.GetDatagram(0U).payload[0U], 0x6BU);
    ASSERT_TRUE(transport_.ReleasePending(0U));
    handler_.ProcessPendingSamples();
    EXPECT_EQ(handler_.RemoveLocalService(service_instance), score::someip::routing_module::CommandResult::kApplied);
    handler_.ProcessPendingSamples();
    provider->Stop();
}

TEST_F(TxHandlerTest, ResumesAfterTheRetainedSampleBudgetIsExhausted)
{
    Trace("RoutingModule.CR_RoutingModule_TransmitBacklog,RoutingModule.CR_RoutingModule_TransmitSampleLifetime",
          "three local event samples still referenced by the remote transport",
          "another sample arrives and the transport releases one of its previous sends",
          "the new sample waits for capacity and is forwarded after the release wakes the data path");
    auto provider = LocalProvider::Create();
    ASSERT_NE(provider, nullptr);
    const ServiceInstance service_instance{Service(), kInstance};
    ASSERT_EQ(handler_.AddLocalService(AddLocalService()), score::someip::routing_module::CommandResult::kApplied);
    ASSERT_EQ(handler_.AddRemoteSubscription(service_instance, kEvent, kRemoteSubscriber),
              score::someip::routing_module::CommandResult::kApplied);

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{3};
    while (!provider->HasProxySubscriber() && (std::chrono::steady_clock::now() < deadline))
    {
        handler_.ProcessPendingSamples();
        std::this_thread::yield();
    }
    ASSERT_TRUE(provider->HasProxySubscriber());

    EventSample sample{};
    sample.size = 1U;
    for (std::size_t count = 1U; count <= 3U; ++count)
    {
        sample.payload[0U] = static_cast<std::uint8_t>(count);
        ASSERT_TRUE(provider->Publish(sample));
        ASSERT_TRUE(PumpUntil(handler_, transport_, count));
    }
    ASSERT_EQ(transport_.PendingCount(), 3U);
    sample.payload[0U] = 4U;
    ASSERT_TRUE(provider->Publish(sample));
    handler_.ProcessPendingSamples();
    EXPECT_EQ(transport_.DatagramCount(), 3U);

    const auto wakeups_before_release = wakeup_count.load(std::memory_order_acquire);
    ASSERT_TRUE(transport_.ReleasePending(0U));
    EXPECT_GT(wakeup_count.load(std::memory_order_acquire), wakeups_before_release);
    ASSERT_TRUE(PumpUntil(handler_, transport_, 4U));
    EXPECT_EQ(transport_.GetDatagram(3U).payload[0U], 4U);

    while (transport_.PendingCount() > 0U)
    {
        ASSERT_TRUE(transport_.ReleasePending(0U));
    }
    handler_.ProcessPendingSamples();
    EXPECT_EQ(handler_.RemoveLocalService(service_instance), score::someip::routing_module::CommandResult::kApplied);
    handler_.ProcessPendingSamples();
    provider->Stop();
}

TEST_F(TxHandlerTest, ResumesTxWhenLocalProviderOffersAgain)
{
    Trace(
        "RoutingModule.CR_RoutingModule_LocalProviderAvailability,RoutingModule.CR_RoutingModule_"
        "TransmitSampleLifetime",
        "a registered local service whose LoLa provider is offered and then replaced after stopping",
        "the provider sends a sample, stops, is destroyed, and a fresh provider offers the same instance and sends",
        "the TX proxy reconnects and forwards samples from the replacement provider");
    const ServiceInstance service_instance{Service(), kInstance};
    ASSERT_EQ(handler_.AddLocalService(AddLocalService()), score::someip::routing_module::CommandResult::kApplied);
    ASSERT_EQ(handler_.AddRemoteSubscription(service_instance, kEvent, kRemoteSubscriber),
              score::someip::routing_module::CommandResult::kApplied);

    auto first_provider = LocalProvider::Create();
    ASSERT_NE(first_provider, nullptr);
    EventSample sample{};
    sample.size = 1U;
    sample.payload[0U] = 0x31U;
    ASSERT_TRUE(PublishUntilSent(*first_provider, handler_, transport_, sample, 1U));
    while (transport_.PendingCount() > 0U)
    {
        ASSERT_TRUE(transport_.ReleasePending(0U));
    }
    handler_.ProcessPendingSamples();

    first_provider->Stop();
    first_provider.reset();
    handler_.ProcessPendingSamples();

    auto replacement_provider = LocalProvider::Create();
    ASSERT_NE(replacement_provider, nullptr);
    sample.payload[0U] = 0x72U;
    ASSERT_TRUE(PublishUntilPayload(*replacement_provider, handler_, transport_, sample, 0x72U));
    bool found_replacement_payload{false};
    for (std::size_t index = 0U; index < transport_.DatagramCount(); ++index)
    {
        const auto& datagram = transport_.GetDatagram(index);
        found_replacement_payload =
            found_replacement_payload || ((datagram.payload_size > 0U) && (datagram.payload[0U] == 0x72U));
    }
    EXPECT_TRUE(found_replacement_payload);
    while (transport_.PendingCount() > 0U)
    {
        ASSERT_TRUE(transport_.ReleasePending(0U));
    }
    handler_.ProcessPendingSamples();
    EXPECT_EQ(handler_.RemoveLocalService(service_instance), score::someip::routing_module::CommandResult::kApplied);
    handler_.ProcessPendingSamples();
    replacement_provider->Stop();
}

TEST_F(TxHandlerTest, DoesNotSendSamplesWithAnIncompatibleProviderType)
{
    Trace("RoutingModule.CR_RoutingModule_TransmitSampleType,RoutingModule.CR_RoutingModule_LocalProviderAvailability",
          "a registered SOME/IP service and a LoLa provider event with an incompatible sample size and alignment",
          "the local provider offers the event and the data-path thread processes provider discovery",
          "the routing module does not send notifications for the incompatible event");
    const ServiceInstance service_instance{Service(), kInstance};
    ASSERT_EQ(handler_.AddLocalService(AddLocalService()), score::someip::routing_module::CommandResult::kApplied);
    ASSERT_EQ(handler_.AddRemoteSubscription(service_instance, kEvent, kRemoteSubscriber),
              score::someip::routing_module::CommandResult::kApplied);
    wakeup_count.store(0U, std::memory_order_relaxed);

    auto provider = LocalProvider::Create(sizeof(std::uint64_t), alignof(std::uint64_t));
    ASSERT_NE(provider, nullptr);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{3};
    while ((wakeup_count.load(std::memory_order_acquire) == 0U) && (std::chrono::steady_clock::now() < deadline))
    {
        std::this_thread::yield();
    }
    ASSERT_GT(wakeup_count.load(std::memory_order_acquire), 0U);
    handler_.ProcessPendingSamples();

    EXPECT_EQ(transport_.DatagramCount(), 0U);
    EXPECT_EQ(handler_.RemoveLocalService(service_instance), score::someip::routing_module::CommandResult::kApplied);
    handler_.ProcessPendingSamples();
    provider->Stop();
}

TEST_F(TxHandlerTest, RemoveAllUnsubscribesAndClearsLocalTxState)
{
    Trace(
        "RoutingModule.CR_RoutingModule_ControllerShutdown,RoutingModule.CR_RoutingModule_RemoveLocalService,"
        "RoutingModule.CR_RoutingModule_RemoteSubscriptions",
        "a registered local service whose LoLa provider is offered and remotely subscribed",
        "all routing state is removed and the data-path thread processes pending cleanup",
        "the LoLa proxy unsubscribes and subsequent service or subscription commands are rejected");
    auto provider = LocalProvider::Create();
    ASSERT_NE(provider, nullptr);
    const ServiceInstance service_instance{Service(), kInstance};
    ASSERT_EQ(handler_.AddLocalService(AddLocalService()), score::someip::routing_module::CommandResult::kApplied);
    ASSERT_EQ(handler_.AddRemoteSubscription(service_instance, kEvent, kRemoteSubscriber),
              score::someip::routing_module::CommandResult::kApplied);

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{3};
    while (!provider->HasProxySubscriber() && (std::chrono::steady_clock::now() < deadline))
    {
        handler_.ProcessPendingSamples();
        std::this_thread::yield();
    }
    ASSERT_TRUE(provider->HasProxySubscriber());

    handler_.RemoveAll();
    handler_.ProcessPendingSamples();

    EXPECT_FALSE(provider->HasProxySubscriber());
    EXPECT_EQ(handler_.RemoveLocalService(service_instance), score::someip::routing_module::CommandResult::kRejected);
    EXPECT_EQ(handler_.AddRemoteSubscription(service_instance, kEvent, kRemoteSubscriber),
              score::someip::routing_module::CommandResult::kRejected);
    provider->Stop();
}

}  // namespace

extern "C" void* __real__ZnwmRKSt9nothrow_t(std::size_t, const std::nothrow_t&) noexcept;

extern "C" void* __wrap__ZnwmRKSt9nothrow_t(const std::size_t size, const std::nothrow_t& tag) noexcept
{
    if (fail_next_nothrow_allocation)
    {
        fail_next_nothrow_allocation = false;
        return nullptr;
    }
    return __real__ZnwmRKSt9nothrow_t(size, tag);
}

extern "C" void someip_routing_log(someip_log_severity, const char*) {}

extern "C" int someip_transport_open_udp_socket(const unsigned short port)
{
    return (port != 0U) ? 0 : EINVAL;
}

extern "C" void someip_transport_wakeup(void)
{
    wakeup_count.fetch_add(1U, std::memory_order_release);
}

extern "C" void someip_routing_release_payload(void* const context)
{
    const auto* const release_context = static_cast<const someip_payload_release_context*>(context);
    release_context->release(release_context->owner);
}
