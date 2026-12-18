# *******************************************************************************
# Copyright (c) 2026 Contributors to the Eclipse Foundation
#
# See the NOTICE file(s) distributed with this work for additional
# information regarding copyright ownership.
#
# This program and the accompanying materials are made available under the
# terms of the Apache License Version 2.0 which is available at
# https://www.apache.org/licenses/LICENSE-2.0
#
# SPDX-License-Identifier: Apache-2.0
# *******************************************************************************

"""SOME/IP client for the ETS suites. It uses Scapy to build and parse packets.

Scapy is only a protocol library here. The network I/O uses normal UDP sockets,
so the client does not need more privileges (``CAP_NET_RAW``).
A background reader thread gives the received frames to the asyncio event loop.

Usage::

    client = ScapySomeipClient(client_ip="172.17.0.1")
    await client.discover_endpoint(timeout=15.0)
    client.start(asyncio.get_running_loop())
    response = await client.call_method(8, b"\x2a")
    client.close()
"""

from __future__ import annotations

import asyncio
import socket
import struct
import threading
from typing import Callable

from scapy.contrib.automotive.someip import (
    SD,
    SDENTRY_TYPE_EVTGRP_SUBSCRIBE,
    SDENTRY_TYPE_SRV_FINDSERVICE,
    SOMEIP,
    SDEntry_EventGroup,
    SDEntry_Service,
    SDOption_IP4_EndPoint,
)
from scapy.packet import Raw

from someip_itf.codec import (
    SD_METHOD_ID,
    SD_SERVICE_ID,
    L4Proto,
    MessageType,
    ReturnCode,
    SdEntryType,
    SomeipResponse,
    parse_sd_datagram,
)
from someip_itf.ets.constants import (
    CLIENT_ENDPOINT_PORT,
    ETS_INSTANCE_ID,
    ETS_MAJOR_VERSION,
    ETS_SERVICE_ID,
    METHOD_ECHO_UINT8,
    SD_MULTICAST_GROUP,
    SD_PORT,
)

# The SOME/IP header of a non-TP message is always 16 bytes.
_SOMEIP_HEADER_SIZE = 16


class ScapySomeipClient:
    """Client of the ETS service: SD Find and Subscribe, method calls and notifications over UDP.

    Args:
        client_ip: Local address on the network of the target. It is the SD endpoint option address and the
                   multicast interface.
    """

    def __init__(self, client_ip: str) -> None:
        self._client_ip = client_ip
        self._server: tuple[str, int] | None = None
        self._session = 1
        self._sd_session = 1
        self._callback: Callable[[int, bytes], None] | None = None
        self._pending: dict[int, asyncio.Future] = {}
        self._loop: asyncio.AbstractEventLoop | None = None
        self._running = False

        self._sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self._sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self._sock.bind(("", CLIENT_ENDPOINT_PORT))
        self._sock.settimeout(0.1)

        # SD messages must leave from the SD port: a receiver may drop SD from any other source port.
        self._sd_sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self._sd_sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self._sd_sock.bind(("", SD_PORT))
        interface = socket.inet_aton(client_ip)
        membership = struct.pack("4s4s", socket.inet_aton(SD_MULTICAST_GROUP), interface)
        self._sd_sock.setsockopt(socket.IPPROTO_IP, socket.IP_ADD_MEMBERSHIP, membership)
        self._sd_sock.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_IF, interface)
        self._sd_sock.setblocking(False)

    async def discover_endpoint(self, timeout: float) -> None:
        """Find the UDP endpoint of the service with a SOME/IP-SD Find/Offer exchange. Call it before :meth:`start`.

        Raises:
            TimeoutError: If no matching SD Offer arrives in *timeout* seconds.
        """
        find_entry = SDEntry_Service(
            type=SDENTRY_TYPE_SRV_FINDSERVICE,
            srv_id=ETS_SERVICE_ID,
            inst_id=ETS_INSTANCE_ID,
            major_ver=ETS_MAJOR_VERSION,
            ttl=3,
            minor_ver=0xFFFFFFFF,
        )
        loop = asyncio.get_running_loop()
        deadline = loop.time() + timeout
        while loop.time() < deadline:
            self._send_sd(SD(entry_array=[find_entry]))
            probe_until = min(loop.time() + 1.0, deadline)
            while (remaining := probe_until - loop.time()) > 0:
                try:
                    data = await asyncio.wait_for(loop.sock_recv(self._sd_sock, 65535), timeout=remaining)
                except TimeoutError:
                    break
                self._server = self._offered_endpoint(data)
                if self._server is not None:
                    return
        raise TimeoutError(f"no Offer of service 0x{ETS_SERVICE_ID:04x}/0x{ETS_INSTANCE_ID:04x} in {timeout:.0f} s")

    @staticmethod
    def _offered_endpoint(data: bytes) -> tuple[str, int] | None:
        """Return the UDP endpoint if *data* offers the ETS service, else None. A TTL of 0 is a StopOffer."""
        parsed = parse_sd_datagram(data)
        for entry in parsed[1].entries if parsed is not None else ():
            if (entry.sd_type, entry.service_id, entry.instance_id) == (
                SdEntryType.OfferService,
                ETS_SERVICE_ID,
                ETS_INSTANCE_ID,
            ) and entry.ttl > 0:
                for option in entry.options_1 + entry.options_2:
                    if isinstance(option, SDOption_IP4_EndPoint) and option.l4_proto == L4Proto.UDP:
                        return option.addr, option.port
        return None

    def start(self, loop: asyncio.AbstractEventLoop) -> None:
        """Attach to the running *loop* and start the background reader thread."""
        self._loop = loop
        self._running = True
        threading.Thread(target=self._read_loop, daemon=True, name="someip-udp-reader").start()

    def close(self) -> None:
        """Stop the reader thread and release the sockets."""
        self._running = False
        for fut in self._pending.values():
            fut.cancel()
        self._pending.clear()
        self._sock.close()
        self._sd_sock.close()

    async def call_method(self, method_id: int, payload: bytes) -> SomeipResponse:
        """Send a SOME/IP REQUEST and wait for the RESPONSE or ERROR with the same session ID."""
        session_id = self._next_session()
        fut: asyncio.Future = self._loop.create_future()
        self._pending[session_id] = fut
        self._send(method_id, payload, MessageType.REQUEST, session_id)
        try:
            return await fut
        finally:
            # Always remove the pending entry. Cancelled or timed-out futures must not stay in the dict.
            self._pending.pop(session_id, None)

    def send_no_return(self, method_id: int, payload: bytes) -> None:
        """Send a SOME/IP REQUEST_NO_RETURN (fire-and-forget). The client does not wait for a RESPONSE."""
        self._send(method_id, payload, MessageType.REQUEST_NO_RETURN, self._next_session())

    def subscribe_eventgroup(self, eventgroup: object, ttl: int) -> None:
        """Subscribe the endpoint of this client to ``eventgroup.id`` for *ttl* seconds. There is no renewal."""
        endpoint = SDOption_IP4_EndPoint(addr=self._client_ip, l4_proto=int(L4Proto.UDP), port=CLIENT_ENDPOINT_PORT)
        entry = SDEntry_EventGroup(
            type=SDENTRY_TYPE_EVTGRP_SUBSCRIBE,
            srv_id=ETS_SERVICE_ID,
            inst_id=ETS_INSTANCE_ID,
            major_ver=ETS_MAJOR_VERSION,
            ttl=ttl,
            eventgroup_id=eventgroup.id,
            n_opt_1=1,
            index_1=0,
        )
        self._send_sd(SD(entry_array=[entry], option_array=[endpoint]))

    def unsubscribe_eventgroup(self, eventgroup: object) -> None:
        """Send a ``StopSubscribeEventgroup``, which is a Subscribe with TTL 0."""
        self.subscribe_eventgroup(eventgroup, 0)

    def register_callback(self, fn: Callable[[int, bytes], None] | None) -> None:
        """Call ``fn(method_id, payload)`` for each received NOTIFICATION. ``None`` removes the callback."""
        self._callback = fn

    async def is_available(self) -> bool:
        """Return ``True`` if the server answers ``echoUINT8`` in 2 s."""
        try:
            resp = await asyncio.wait_for(self.call_method(METHOD_ECHO_UINT8, b"\x00"), timeout=2.0)
            return resp.return_code == ReturnCode.E_OK
        except (TimeoutError, OSError):
            return False

    def _next_session(self) -> int:
        """Return the next session ID in the range ``[1, 0xFFFF]``. After 0xFFFF, start at 1 again."""
        sid = self._session
        self._session = (self._session % 0xFFFF) + 1
        return sid

    def _send_sd(self, sd: SD) -> None:
        header = SOMEIP(
            srv_id=SD_SERVICE_ID,
            sub_id=SD_METHOD_ID,
            client_id=0,
            session_id=self._sd_session,
            proto_ver=0x01,
            iface_ver=0x01,
            msg_type=int(MessageType.NOTIFICATION),
            retcode=int(ReturnCode.E_OK),
        )
        self._sd_session = (self._sd_session % 0xFFFF) + 1
        self._sd_sock.sendto(bytes(header / sd), (SD_MULTICAST_GROUP, SD_PORT))

    def _send(self, method_id: int, payload: bytes, msg_type: MessageType, session_id: int) -> None:
        if self._server is None:
            raise RuntimeError("Server endpoint not resolved: call discover_endpoint() first")
        pkt = SOMEIP(
            srv_id=ETS_SERVICE_ID,
            sub_id=method_id,
            client_id=0,
            session_id=session_id,
            proto_ver=0x01,
            iface_ver=ETS_MAJOR_VERSION,
            msg_type=int(msg_type),
            retcode=int(ReturnCode.E_OK),
        )
        if payload:
            pkt = pkt / Raw(payload)
        self._sock.sendto(bytes(pkt), self._server)

    def _dispatch(self, raw: bytes) -> None:
        """Give a received frame to the related future or callback. Only the event loop thread calls it."""
        try:
            resp = SomeipResponse(raw)
        except ValueError:
            return  # ignore a malformed frame
        if resp.message_type in (MessageType.RESPONSE, MessageType.ERROR):
            fut = self._pending.get(resp.session_id)
            if fut is not None and not fut.done():
                fut.set_result(resp)
        elif resp.message_type == MessageType.NOTIFICATION and self._callback is not None:
            self._callback(resp.method_id, resp.payload)

    def _read_loop(self) -> None:
        """Background thread: receive UDP datagrams and schedule their dispatch on the event loop."""
        while self._running:
            try:
                data = self._sock.recv(65535)
            except socket.timeout:
                continue
            except OSError:
                break
            if len(data) >= _SOMEIP_HEADER_SIZE:
                self._loop.call_soon_threadsafe(self._dispatch, data)
