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
#ifndef SCORE_SOMEIP_ROUTING_MODULE_UDP_TRANSPORT_TEST_FAKE_UDP_TRANSPORT_H
#define SCORE_SOMEIP_ROUTING_MODULE_UDP_TRANSPORT_TEST_FAKE_UDP_TRANSPORT_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace score::someip::routing_module::test
{

class FakeUdpTransport final
{
  public:
    struct Datagram
    {
        unsigned short local_port;
        const void* socket;
        std::array<unsigned char, 4U> destination_ip;
        unsigned short destination_port;
        std::array<unsigned char, 16U> header;
        const unsigned char* payload;
        unsigned int payload_size;
        void* context;
    };

    FakeUdpTransport() noexcept;
    ~FakeUdpTransport() noexcept;
    FakeUdpTransport(const FakeUdpTransport&) = delete;
    FakeUdpTransport(FakeUdpTransport&&) = delete;
    FakeUdpTransport& operator=(const FakeUdpTransport&) = delete;
    FakeUdpTransport& operator=(FakeUdpTransport&&) = delete;

    void SetNextResult(int result) noexcept;
    void ReleaseBeforeReturn(bool release) noexcept;
    [[nodiscard]] std::size_t DatagramCount() const noexcept;
    [[nodiscard]] std::size_t PendingCount() const noexcept;
    [[nodiscard]] const Datagram& GetDatagram(std::size_t index) const noexcept;
    [[nodiscard]] const std::vector<void*>& ReleasedContexts() const noexcept;
    [[nodiscard]] bool ReleasePending(std::size_t index) noexcept;
    [[nodiscard]] static FakeUdpTransport& Active() noexcept;

    int Send(unsigned short local_port,
             const void* socket,
             const unsigned char* destination_ip,
             unsigned short destination_port,
             const unsigned char* header,
             const unsigned char* payload,
             unsigned int payload_size,
             void* context);
    void PayloadReleased(void* context);

  private:
    struct PendingRelease
    {
        void* context;
    };

    static FakeUdpTransport* active_;

    int next_result_{0};
    bool release_before_return_{false};
    std::vector<Datagram> datagrams_{};
    std::vector<PendingRelease> pending_releases_{};
    std::vector<void*> released_contexts_{};
};

}  // namespace score::someip::routing_module::test

#endif  // SCORE_SOMEIP_ROUTING_MODULE_UDP_TRANSPORT_TEST_FAKE_UDP_TRANSPORT_H
