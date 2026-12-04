..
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

TX Handler
^^^^^^^^^^

``TxHandler`` sends the event notifications of local LoLa services to their remote SOME/IP subscribers.
``RoutingBridge`` passes it the TX routing commands. Except ``OnPayloadReleased()``, it is only called on the
data-path thread and needs no locking.

Local services
""""""""""""""

- ``AddLocalService()`` opens the local UDP port and starts a LoLa service discovery for the local service instance,
  named as described in the LoLa mapping. The events and fields of the command define its TX events.
- The command is rejected without changing the routing state if the instance is already added, the UDP port is 0 or
  cannot be opened, or the LoLa instance specifier or the service discovery cannot be created. A local service is
  changed by removing it and adding it again.
- Once the provider is found, ``ProcessPendingSamples()`` stops the discovery, creates a ``GenericProxy`` and
  subscribes each TX event with ``kTxMaxSampleCount`` (3) samples. An event that the provider lacks or whose sample
  type is not ``EventSample`` is not sent and is logged as error. LoLa reconnects the proxy when the provider offers
  the instance again.
- ``RemoveLocalService()`` stops new TX for the instance, removes its remote subscriptions and drops its cached field
  values. Its proxy is retired: it is unsubscribed and destroyed once no send references any of its samples. If the
  instance is added again meanwhile, its new proxy is created after the retired one is destroyed. ``RemoveAll()``
  removes every local service in the same way.

Remote subscriptions
""""""""""""""""""""

- ``AddRemoteSubscription()`` adds a remote endpoint to one event of a local service; repeating it changes nothing.
  An event has at most ``kTxMaxSubscriberCount`` (1) remote subscribers; adding another one is rejected.
  If the event is a field with a cached value, that value is sent to the new subscriber only. While a send of the
  cached value is outstanding, the replay waits until the transport releases it.
- ``RemoveRemoteSubscription()`` removes the endpoint; removing an absent endpoint changes nothing.
- Subscriptions of unknown instances or events are rejected.

Sending notifications
"""""""""""""""""""""

The receive handler of a subscribed proxy event marks the event pending and wakes the data-path thread. After the
routing commands, ``ProcessPendingSamples()``:

1. releases the samples that are no longer referenced and destroys retired proxies without referenced samples,
2. creates the proxies of discovered providers,
3. takes the new samples of each pending event, at most its free sample count, and sends each of them,
4. sends the waiting field replays.

A sample whose payload size exceeds ``kMaxPayloadSize`` is dropped. Otherwise ``TxHandler`` writes the SOME/IP
notification header with ``SomeipHeader`` and calls ``someip_transport_send_datagram()`` once per remote
subscriber, passing the retained socket handle and sample payload without copying it. All recipients of a notification
get the same session ID. Session IDs are counted per event from 1, wrap from 0xFFFF to 1 and restart when the local
service is added again. A failed send to one subscriber does not prevent the sends to the others.

Sample ownership
""""""""""""""""

A sample stays allocated while a send references it or while it is the cached value of a field, which occupies one of
the event's samples. The proxy of a sample is destroyed only after the sample is released. Each subscribed event has
``kTxMaxSampleCount`` sample leases with ``kTxMaxSubscriberCount`` send contexts each, created with the proxy, so
sending and releasing do not allocate memory. The transport calls ``OnPayloadReleased()`` exactly once per send,
possibly before ``someip_transport_send_datagram()`` returns and on any thread. ``OnPayloadReleased()``
only marks the send context free and wakes the data-path thread, which releases samples without busy send contexts.
Releasing a sample writes the transaction log of its proxy event, which LoLa expects to be used by a single thread.

If an event has more new samples than free samples, only the newest are taken and the others are skipped; while all
three samples are referenced, none are taken. The pending event is retried when the transport releases a send and
wakes the data-path thread. Skipped samples are logged with the number reported by LoLa.

The transport has to release all payloads before ``TxHandler`` is destroyed. On Linux, a send releases its payload
before it returns; on QNX, the routing module is never destroyed after it started.

Logging
"""""""

``TxHandler`` logs through mw::log in context ``SRTM``. Send failures, invalid samples and skipped samples are logged
at most once per reason per second; the next message reports the number suppressed since the previous one.
``OnPayloadReleased()`` does not log.

.. uml:: tx_handler_class.puml
   :align: center
   :alt: TX Handler Class

Sequences
"""""""""

.. uml:: tx_handler_lifecycle_sequence.puml
   :align: center
   :alt: Local service lifecycle

.. uml:: tx_handler_forward_sequence.puml
   :align: center
   :alt: Sending notifications and releasing samples
