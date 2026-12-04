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

#include <algorithm>
#include <cerrno>
#include <map>

struct someip_transport_socket
{
    unsigned short port;
};

namespace
{

std::map<unsigned short, someip_transport_socket> socket_handles{};

}  // namespace

namespace score::someip::routing_module::test
{

FakeUdpTransport* FakeUdpTransport::active_{nullptr};

FakeUdpTransport::FakeUdpTransport() noexcept
{
    active_ = this;
}

FakeUdpTransport::~FakeUdpTransport() noexcept
{
    if (active_ == this)
    {
        active_ = nullptr;
    }
}

void FakeUdpTransport::SetNextResult(const int result) noexcept
{
    next_result_ = result;
}

void FakeUdpTransport::ReleaseBeforeReturn(const bool release) noexcept
{
    release_before_return_ = release;
}

std::size_t FakeUdpTransport::DatagramCount() const noexcept
{
    return datagrams_.size();
}

std::size_t FakeUdpTransport::PendingCount() const noexcept
{
    return pending_releases_.size();
}

const FakeUdpTransport::Datagram& FakeUdpTransport::GetDatagram(const std::size_t index) const noexcept
{
    return datagrams_[index];
}

const std::vector<void*>& FakeUdpTransport::ReleasedContexts() const noexcept
{
    return released_contexts_;
}

bool FakeUdpTransport::ReleasePending(const std::size_t index) noexcept
{
    if (index >= pending_releases_.size())
    {
        return false;
    }
    void* const context = pending_releases_[index].context;
    pending_releases_.erase(pending_releases_.begin() + static_cast<std::ptrdiff_t>(index));
    someip_routing_release_payload(context);
    return true;
}

int FakeUdpTransport::Send(const unsigned short local_port,
                           const void* const socket,
                           const unsigned char* const destination_ip,
                           const unsigned short destination_port,
                           const unsigned char* const header,
                           const unsigned char* const payload,
                           const unsigned int payload_size,
                           void* const context)
{
    Datagram datagram{};
    datagram.local_port = local_port;
    datagram.socket = socket;
    std::copy_n(destination_ip, datagram.destination_ip.size(), datagram.destination_ip.begin());
    datagram.destination_port = destination_port;
    std::copy_n(header, datagram.header.size(), datagram.header.begin());
    datagram.payload = payload;
    datagram.payload_size = payload_size;
    datagram.context = context;
    datagrams_.push_back(datagram);

    const int result = next_result_;
    next_result_ = 0;
    if (release_before_return_)
    {
        someip_routing_release_payload(context);
    }
    else
    {
        pending_releases_.push_back(PendingRelease{context});
    }
    return result;
}

void FakeUdpTransport::PayloadReleased(void* const context)
{
    released_contexts_.push_back(context);
}

FakeUdpTransport& FakeUdpTransport::Active() noexcept
{
    return *active_;
}

}  // namespace score::someip::routing_module::test

extern "C" int someip_transport_open_udp_socket(const unsigned short port,
                                                 someip_transport_socket** const socket)
{
    if (port == 0U)
    {
        return EINVAL;
    }
    const auto result = socket_handles.try_emplace(port, someip_transport_socket{port});
    if (socket != nullptr)
    {
        *socket = &result.first->second;
    }
    return 0;
}

extern "C" int someip_transport_send_datagram(someip_transport_socket* const socket,
                                              const unsigned char* const destination_ip,
                                              const unsigned short destination_port,
                                              const unsigned char* const header,
                                              const unsigned char* const payload,
                                              const unsigned int payload_size,
                                              void* const context)
{
    if (socket == nullptr)
    {
        someip_routing_release_payload(context);
        return ENOTCONN;
    }
    return score::someip::routing_module::test::FakeUdpTransport::Active().Send(
        socket->port, socket, destination_ip, destination_port, header, payload, payload_size, context);
}
