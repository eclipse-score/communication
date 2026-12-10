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
#include "score/someip/routing_module/udp_transport/test/fake_udp_transport.h"
#include "score/someip/routing_module/udp_transport/udp_transport.h"

#include <gtest/gtest.h>

#include <array>
#include <cerrno>
#include <cstdint>
#include <thread>

namespace
{

using score::someip::routing_module::test::FakeUdpTransport;

void Trace(const char* const requirements, const char* const given, const char* const when, const char* const then)
{
    ::testing::Test::RecordProperty("lobster-tracing", requirements);
    ::testing::Test::RecordProperty("given", given);
    ::testing::Test::RecordProperty("when", when);
    ::testing::Test::RecordProperty("then", then);
}

class UdpTransportSendContractTest : public ::testing::Test
{
  protected:
    FakeUdpTransport transport_{};
};

TEST_F(UdpTransportSendContractTest, RetainsEachPayloadUntilItsSendIsReleased)
{
    Trace("RoutingModule.CR_RoutingModule_TransmitAttachment,RoutingModule.CR_RoutingModule_TransmitSampleLifetime",
          "two sends referencing the same payload and distinct ownership contexts",
          "the sends return before the fake network stack releases either payload",
          "each context remains pending, each send preserves the original payload pointer, and each context is "
          "released once");
    constexpr std::array<unsigned char, 4U> kDestinationIp{10U, 1U, 2U, 3U};
    constexpr std::array<unsigned char, 16U> kHeader{
        0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U, 9U, 10U, 11U, 12U, 13U, 14U, 15U};
    constexpr std::array<unsigned char, 3U> kPayload{0xA1U, 0xB2U, 0xC3U};
    int first_context{1};
    int second_context{2};
    someip_transport_socket* socket = nullptr;
    ASSERT_EQ(someip_transport_open_udp_socket(30501U, &socket), 0);
    ASSERT_NE(socket, nullptr);

    EXPECT_EQ(
        someip_transport_send_datagram(
            socket, kDestinationIp.data(), 30502U, kHeader.data(), kPayload.data(), kPayload.size(), &first_context),
        0);
    EXPECT_EQ(
        someip_transport_send_datagram(
            socket, kDestinationIp.data(), 30503U, kHeader.data(), kPayload.data(), kPayload.size(), &second_context),
        0);

    ASSERT_EQ(transport_.DatagramCount(), 2U);
    ASSERT_EQ(transport_.PendingCount(), 2U);
    EXPECT_EQ(transport_.GetDatagram(0U).local_port, 30501U);
    EXPECT_EQ(transport_.GetDatagram(0U).destination_ip, kDestinationIp);
    EXPECT_EQ(transport_.GetDatagram(0U).destination_port, 30502U);
    EXPECT_EQ(transport_.GetDatagram(0U).payload, kPayload.data());
    EXPECT_EQ(transport_.GetDatagram(1U).payload, kPayload.data());
    EXPECT_EQ(transport_.GetDatagram(0U).header, kHeader);
    EXPECT_EQ(transport_.GetDatagram(1U).payload_size, kPayload.size());
    EXPECT_TRUE(transport_.ReleasedContexts().empty());

    ASSERT_TRUE(transport_.ReleasePending(1U));
    ASSERT_TRUE(transport_.ReleasePending(0U));
    EXPECT_FALSE(transport_.ReleasePending(0U));
    ASSERT_EQ(transport_.ReleasedContexts().size(), 2U);
    EXPECT_EQ(transport_.ReleasedContexts()[0U], &second_context);
    EXPECT_EQ(transport_.ReleasedContexts()[1U], &first_context);
}

TEST_F(UdpTransportSendContractTest, ReleasesPayloadBeforeReturningWhenSendFails)
{
    Trace("RoutingModule.CR_RoutingModule_TransmitSampleLifetime",
          "a send that fails synchronously",
          "the fake network stack rejects the datagram and releases its payload before returning",
          "the send returns the error and releases its context exactly once");
    constexpr std::array<unsigned char, 4U> kDestinationIp{10U, 1U, 2U, 3U};
    constexpr std::array<unsigned char, 16U> kHeader{};
    int context{1};
    someip_transport_socket* socket = nullptr;
    ASSERT_EQ(someip_transport_open_udp_socket(30501U, &socket), 0);
    ASSERT_NE(socket, nullptr);
    transport_.SetNextResult(ENOBUFS);
    transport_.ReleaseBeforeReturn(true);

    EXPECT_EQ(
        someip_transport_send_datagram(socket, kDestinationIp.data(), 30502U, kHeader.data(), nullptr, 0U, &context),
        ENOBUFS);

    EXPECT_EQ(transport_.PendingCount(), 0U);
    ASSERT_EQ(transport_.ReleasedContexts().size(), 1U);
    EXPECT_EQ(transport_.ReleasedContexts().front(), &context);
}

TEST_F(UdpTransportSendContractTest, AllowsReleaseFromAnotherThread)
{
    Trace("RoutingModule.CR_RoutingModule_TransmitSampleLifetime",
          "a send whose network release callback may run on another thread",
          "the fake network stack releases the retained payload from a worker thread",
          "the callback receives the original context exactly once");
    constexpr std::array<unsigned char, 4U> kDestinationIp{10U, 1U, 2U, 3U};
    constexpr std::array<unsigned char, 16U> kHeader{};
    constexpr std::array<unsigned char, 1U> kPayload{0x5AU};
    int context{1};
    someip_transport_socket* socket = nullptr;
    ASSERT_EQ(someip_transport_open_udp_socket(30501U, &socket), 0);
    ASSERT_NE(socket, nullptr);

    ASSERT_EQ(someip_transport_send_datagram(
                  socket, kDestinationIp.data(), 30502U, kHeader.data(), kPayload.data(), kPayload.size(), &context),
              0);
    bool released{false};
    std::thread release_thread{[&transport = transport_, &released]() noexcept {
        released = transport.ReleasePending(0U);
    }};
    release_thread.join();

    EXPECT_TRUE(released);
    ASSERT_EQ(transport_.ReleasedContexts().size(), 1U);
    EXPECT_EQ(transport_.ReleasedContexts().front(), &context);
}

}  // namespace

extern "C" void someip_routing_release_payload(void* const context)
{
    score::someip::routing_module::test::FakeUdpTransport::Active().PayloadReleased(context);
}
