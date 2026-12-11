<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# EventUpdateNotification Design

## User contract for event update notification

Our contract is: If the user has registered an `EventReceiveHandler`, the handler will be called, when samples are
available to be received via `GetNewSamples()`.

Since `GetNewSamples()` itself has the following contract (assumed `max_number_of_samples`/free `SamplePtr` don't
restrict):

- It gives you all samples, which have been sent newly since the last time `GetNewSamples()` has been called.
- Only samples will be provided, which the provider has sent since it latest `Offer()` call, which has not been ended
  with a `StopOffer()`. I.e. samples sent in a previous `Offer()`/`StopOffer()` phase will NOT be provided by a call to
  `GetNewSamples()`.
- If it is called for the 1st time for a given `ProxyEvent` instance it gives back all the samples the provider has sent
  since it latest `Offer()`.

## Current situation

We are currently **not** fulfilling the contract of the `EventReceiveHandler` in case it is set/registered at a point in
time, where samples are `already available`, which would be returned by a call to `GetNewSamples()`!
I.e. we only notify about sample availability in case new samples are sent by the provider **after** the
`EventReceiveHandler` has been registered and "activated". The point in time, where it is effectively "activated" is
unknown to the user. I.e. a return of the users `ProxyEvent::SetReceiveHandler()` (or a `ProxyEvent::Subscribe()` which
registers an `EventReceiveHandler` previously set) is currently **no indication**, that the `EventReceiveHandler` based
notification is already "active" as in case of the event provider sitting on a **remote** node, the registration is an
asynchronous "fire-and-forget" message.

## Proposed solution

To fulfill the contract of the `EventReceiveHandler` we propose to **always** notify about sample availability in case
samples are already available at the point in time, where the `EventReceiveHandler` is registered. When an
`EventReceiveHandler` &ndash; being set by the user gets &ndash; "activated" at the provider side (which might be the
same process as the consumer), it must fire/get notified, when samples exist, which have been sent by the provider after
the last `Offer` and have not yet been received.

## Implementation Details

### Checking for available samples

`lola::SkeletonEvents` need to register a `new_samples_available_callback` with the `MessagePassingService` for its
specific `ElementFqId`. The signature of the callback is:

```cpp
using NewSamplesAvailableCallback = score::cpp::callback<bool(EventTimeStamp last_sample_timestamp)>;
```

The implementation of the callback checks for the related `SkeletonEvent` instance (`EventDataControl`), whether samples
are available, which have been sent by the provider after the `last_sample_timestamp` (and after the last `Offer()`). To
solve this, the `lola::SkeletonEvent` needs to also store the timestamp of the latest `Offer()` - something, we are
currently **missing**!

### Extend the `MessagePassingService::RegisterEventNotification` with a sample-timestamp

The consumer-side (`ProxyEvent::SetReceiveHandler`) has to additionally provide a sample-timestamp, when registering for
an event-update-notification. It shall contain:

- either the latest timestamp of samples it had already received.
- or 0 if it did not yet receive any samples.

### Handling EventUpdateNotification in case of a local provider

After the `EventReceiveHandler` has been registered (stored within the `event_update_handlers_` map)
it is checked, whether the `EventReceiveHandler` needs to be called **instantly**, because "new samples" already exist.
This is done via the `MessagePassingService::NewSamplesAvailableCallback` registered by the `SkeletonEvent` with the
`MessagePassingService`. If the callback returns `true`, the `EventReceiveHandler` needs to be called.

If the `EventReceiveHandler` needs to be called **instantly**, we have to decide, whether:

- the `EventReceiveHandler` will be called from the current thread context (this will be consumer side thread calling
  `SetReceiveHandler()/Subscribe()`)
- the `EventReceiveHandler` will be called from a worker thread/thread-pool (`executor_`), which we also use, when a
  local `SkeletonEvent` notifies an update, to notify local `ProxyEvents`!

### Handling EventUpdateNotification in case of a remote provider

In the remote case an `EventUpdateRegistration` message is sent to the remote node. Currently, we use
`ClientConnection::Send()` to send the message, which is a fire-and-forget message. This is **not** sufficient, because
we need to know, when the remote node has received the registration and has stored it in its
`nodes_interested_for_update_notifications` map. And we also want to know whether we need to do an instant
`EventReceiveHandler` invocation. Therefore, we need to use `ClientConnection::SendWithReply()` instead.

The reply, which is sent back from the remote node, shall contain a boolean, which indicates, whether the
`EventReceiveHandler` needs to be called **instantly**, because "new samples" already exist. Thus, the reply-callback
handed over to `ClientConnection::SendWithReply()` needs to handle the reply. In case the reply message is true, it
shall call the `EventReceiveHandler` in the same way, as it is done in case of a local provider (see above).

On the remote node, the `EventUpdateRegistration` message (`MessageType::kRegisterEventNotifier`) is handled by the
`MessagePassingServiceInstance::HandleRegisterNotificationMsg()`. It shall register the new consumer node-id under the
"nodes_interested_for_update_notifications" map for the given `EventFqId`. Afterward it shall check, whether the
`EventReceiveHandler` needs to be called instantly, because "new samples" already exist. This is done via the
`MessagePassingService::NewSamplesAvailableCallback` registered by the `SkeletonEvent` with the `MessagePassingService`.
If the callback returns `true`, the `EventReceiveHandler` needs to be called. In case it needs to be called, it shall be
handled directly as a `ServerConnection::Reply` to the `EventUpdateRegistration`
message, which was sent by the consumer node. This way the consumer node will get notified, whether it needs to call the
`EventReceiveHandler` instantly or not.

### Remarks for SendWithReply usage

`SendWithReply` needs storage, which is provided by the message_passing engine. This storage is limited to a certain
number of replies as set via `IClientFactory::ClientConfig::max_async_replies`, when creating a
`ClientConnection`. If this limit is reached, the `SendWithReply` will fail with a `ENOBUFS` error. Thus, we need to
size this parameter properly, to avoid getting this error. If we still get this error, we should retry/wait a specific
amount of time. If we still fail to do the `SendWaitReply` call, an error should be logged and the `EventReceiveHandler`
should not be called instantly, but only when new samples are sent by the provider after the `EventReceiveHandler` has
been registered. This is a compromise, but it is backed by our AoU, that we can't guarantee for the message_passing
side-channel (event-update-notifications). In a later stage, we could think about forwarding this issue to the
user/caller in the `SetReceiveHandler` / `Subscribe` case.

