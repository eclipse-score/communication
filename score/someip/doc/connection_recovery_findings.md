<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Connection Recovery Findings - SOME/IP Element

Status: findings and proposal, not implemented. Details: [connection_recovery.rst](connection_recovery.rst).
Diagrams: [overview](connection_recovery_overview.puml), [SdClient states](connection_recovery_sd_client_states.puml),
restart of [application](connection_recovery_application_restart_sequence.puml),
[SD daemon](connection_recovery_sd_daemon_restart_sequence.puml),
[event module](connection_recovery_event_module_restart_sequence.puml), IPC failure
[client](connection_recovery_ipc_failure_client_activity.puml) / [server](connection_recovery_ipc_failure_server_activity.puml).

## 1. Scope

| Link                 | Client                                    | Server                                                                     | message_passing service |
| -------------------- | ----------------------------------------- | -------------------------------------------------------------------------- | ----------------------- |
| SD control link      | Application: `SdClient` (mw::com binding) | SD daemon: `SdFacade`                                                      | `someip_sd`             |
| Routing control link | SD daemon: `RoutingControlClient`         | SOME/IP event module: `RoutingManager` (Linux process, QNX io-sock module) | `someip_routing_module` |

The SOME/IP event module is `score/someip/routing_module` ("routing module" in the code).

```mermaid
flowchart LR
    app["Application<br/>SdClient"] -- "SD control link" --> sd["SD daemon"]
    sd -- "Routing control link" --> em["SOME/IP event module"]
    sd -- "SOME/IP-SD" --> net(("Remote peers"))
    em -- "SOME/IP events" --> net
    app -. "LoLa" .- em
```

message_passing: reliable and ordered while `kReady`, no buffering or replay across reconnects. The OS reports a
terminated peer (`kClosedByPeer`, `DisconnectCallback`). Connect retry while the server is missing: 50 ms .. 5 s;
`Restart()` resets it to 50 ms.

## 2. Current Behavior

| Component              | Behavior                                                                                                                                                                                                            |
| ---------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `SdFacade`             | New client id per connection (`uint16` counter from `0x0101`, never reused). On disconnect: stop offers, erase `ClientState`, `OnDisconnectedApplication` (unsubscribe, drop finds). Failed `Notify()` only logged. |
| `SdClient`             | Lazy connect on the first API call, blocking `SendWaitReply(kRegister)` without timeout. On disconnect: connection dropped, nothing resent.                                                                         |
| `RoutingManager`       | One SD daemon connection only (`EBUSY`). On disconnect: `RemoveAll`. Full queue (256): command discarded.                                                                                                           |
| `RoutingControlClient` | Commands dropped until `kReady`; after a loss never `Restart()`ed. `SdOnlyRouter` keeps only keys, not complete commands.                                                                                           |
| Network                | SOME/IP-SD soft state (cyclic offers, TTL); `RebootDetector` detects reboots of remote peers.                                                                                                                       |

## 3. Gaps

| ID  | Link    | Gap                                                                                                                    |
| --- | ------- | ---------------------------------------------------------------------------------------------------------------------- |
| G1  | SD      | Searches not resent after reconnect (also not by a new search on the same target).                                     |
| G2  | SD      | Availability kept after disconnect; search handlers not informed.                                                      |
| G3  | SD      | Offers and subscriptions neither stored nor resent; subscription loss not reported.                                    |
| G4  | SD      | Reconnect only on the next API call; an idle application stays disconnected.                                           |
| G5  | SD      | `SendWaitReply(kRegister)` without timeout, not usable from a callback.                                                |
| G6  | SD      | Failed `Notify()` silently desynchronizes the client.                                                                  |
| G7  | Routing | No reconnect after an event module restart.                                                                            |
| G8  | Routing | Commands while disconnected are lost; no complete commands kept for a replay.                                          |
| G9  | Routing | Full `RoutingManager` queue silently desynchronizes both sides.                                                        |
| G10 | SD      | Restart race: the old instance's disconnect can withdraw the new instance's offer.                                     |
| G11 | SD      | Client id wrap after 65279 connections; collisions with lg-someip ids and live clients.                                |
| G12 | SD      | lg-someip `on_disconnected_application` erases the whole service id (other applications' instances).                   |
| G13 | SD      | IPC break of a running application handled like a crash: offers flap towards the network.                              |
| G14 | Routing | IPC break with a running SD daemon interrupts the whole data path (`RemoveAll`).                                       |
| G15 | Both    | Stall (`kReady` without progress) not detected.                                                                        |
| G16 | Both    | Tight reconnect loop when a running server closes the connection right away (`EBUSY`).                                 |
| G17 | SD      | Protocol version mismatch retried forever instead of reported.                                                         |
| G18 | Routing | SD daemon keeps offering and subscribing while the event module is gone.                                               |
| G19 | Both    | State containers (`searches_`, `ClientState`, `SdOnlyRouter` sets) are unbounded std containers allocating at runtime. |

## 4. Principles

- **P1** Detect crashes with the transport, no heartbeat; stalls via health monitoring (optional `kPing` probe).
- **P2** Replay the current state as a snapshot, not a message log.
- **P3** The client owns the intent and re-applies it; the server derives its state and drops it. A restarted intent
  owner rebuilds its intent by its normal startup.
- **P4** Fail loud: an undeliverable message closes the connection, the resync repairs it.
- **P5** Fail safe: unknown state means not available / subscription lost.

## 5. Failure Scenarios

| Scenario                               | Detection                                                                                                                                       | Reaction                                                                                                                                                                                  |
| -------------------------------------- | ----------------------------------------------------------------------------------------------------------------------------------------------- | ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| Application crash / restart            | `SdFacade`: `DisconnectCallback`, pid gone                                                                                                      | Existing cleanup (stop offer, unsubscribe, `kRemove*`); new instance starts normally, no resync. Fix G10–G12.                                                                             |
| SD daemon crash                        | Launch manager: exit. Event module: disconnect without `kShutdown`, pid gone. `SdClient`: `kClosedByPeer`. Remote: TTL expiry, then reboot flag | Event module `RemoveAll` at once; launch manager restarts the daemon; applications resync; remote peers detect the reboot and re-subscribe.                                               |
| Event module crash (Linux)             | Launch manager: exit. `RoutingControlClient`: `kClosedByPeer`. LoLa: not detected (flag files stay, message_passing client evicted on next use) | Restart; daemon reconnects with backoff and replays the route table. After `T_grace`: suspend SOME/IP side (stop offers, unsubscribe, report to applications), resume after resync (G18). |
| Event module crash (QNX)               | io-sock terminates with all sockets; SD daemon socket errors                                                                                    | SD daemon terminates; launch manager restarts io-sock and the daemon: SD daemon restart scenario.                                                                                         |
| IPC break, SD control link             | Both sides: closed connection or `Send()`/`Notify()` error, pid still alive                                                                     | A: like a crash (offers flap). **B:** `SdFacade` keeps the state for `T_linger`, `SdClient` resumes with its previous id (`Suspect`), mark and sweep.                                     |
| IPC break, routing control link        | Same, peer alive                                                                                                                                | A: `RemoveAll` + full replay (data gap). **B:** event module keeps routes for `T_grace`, daemon resyncs between `kSyncBegin`/`kSyncEnd`, mark and sweep.                                  |
| Connection refused by running server   | `kStopped` right after `kReady`                                                                                                                 | Own backoff before `Restart()`; `RoutingManager` replaces an old connection of the same pid (G16).                                                                                        |
| Permission / protocol version mismatch | `kPermission`, `kRegister` rejected                                                                                                             | `Failed`, no retry, report (G17).                                                                                                                                                         |
| Stall                                  | Missed health monitoring checkpoint, optional `kPing` timeout                                                                                   | Reconnect; health monitoring restarts the stalled process (G15).                                                                                                                          |

- **Crash or IPC break:** the server checks the peer pid (`GetClientIdentity()`); otherwise a missing reconnect within
  the grace period counts as crash. The client cannot tell them apart and does not need to.
- **Escalation:** link not synchronized within `T_escalate` or more than `N_breaks` per minute: report to health
  monitoring. The SD daemon terminates only if the event module is reachable but the sync keeps failing; otherwise it
  stays suspended.

## 6. Proposal - SD Control Link (Application - SD Daemon)

`SdClient` (client, owns the intent, P3) -> `SdFacade` (server, derives a `ClientState` per client id and maps it to
lg-someip `ServiceManager` and routing commands). Fixed 16 B messages (`sd_control_protocol` v1); addresses G1–G6,
G10–G13, G15–G17, G19.

- Application -> daemon: `kRegister` (reply: client id), `kOfferService` / `kStopOfferService`, `kRequestService` /
  `kReleaseService` (also drops its subscriptions), `kSubscribe` / `kUnsubscribe`.
- Daemon -> application (`Notify()`): `kAvailability`, `kSubscriptionState`.

### 6.1 Detection

| Event on the application side                             | Reaction                             |
| --------------------------------------------------------- | ------------------------------------ |
| `kStopping`/`kStopped` with `kClosedByPeer` or `kIoError` | `Lost` (Option B: `Suspect`)         |
| `Send()` error while `kReady`                             | `Stop()` (P4), then as above         |
| No reply to `kRegister` / `kPing` within `T_probe`        | `Stop()`, then as above (stall, G15) |
| `kStopped` with `kPermission`, `kRegister` rejected       | `Failed`, no retry, report (G17)     |

Daemon side: `OnDisconnect` -> `HandleClientDisconnect` as today; Option B first checks the client pid
(`GetClientIdentity()`). `SdClient` needs its own `T_probe` timer (message_passing has no reply timeout).

### 6.2 Intent Registry

Offers, searches (today `searches_`) and subscriptions, kept independent of the connection:

| Intent        | Key                           | Added by                          | Removed by                                  | Replayed as                                     |
| ------------- | ----------------------------- | --------------------------------- | ------------------------------------------- | ----------------------------------------------- |
| Offer         | service, instance             | `OfferService`                    | `StopOfferService`                          | `kOfferService`                                 |
| Search target | service, instance             | first `StartSearch` of the target | last `StopSearch` of the target             | `kRequestService` (version of the first search) |
| Subscription  | service, instance, eventgroup | `Subscribe`                       | `Unsubscribe`, release of its search target | `kSubscribe`                                    |

- API calls update the registry; sent at once in `Synced`, otherwise by the next resync (*accept and record*). They
  fail only on overflow or in `Failed`.
- One entry per key: add overwrites, add + remove before the resync cancel out. Fixed capacity `kMaxIntents` (G19).

### 6.3 States

| State         | Meaning                                              | On entry                                               |
| ------------- | ---------------------------------------------------- | ------------------------------------------------------ |
| `Idle`        | No intent, no connection                             | -                                                      |
| `Connecting`  | message_passing connect retry (`kStarting`)          | `Start()` / `Restart()`                                |
| `Registering` | `kReady`, waiting for the client id                  | `kRegister` via `SendWithCallback`                     |
| `Resyncing`   | Client id assigned, registry being sent              | Offers, searches, subscriptions in chunks              |
| `Synced`      | Daemon state matches the registry                    | Reset own backoff; API calls are sent directly         |
| `Lost`        | Connection gone, daemon state unknown                | Clear availability, call handlers (P5), start backoff  |
| `Suspect`     | Option B: connection gone, daemon may keep the state | Keep availability, reconnect at once, start `T_linger` |
| `Failed`      | Configuration error                                  | Report, no retry, API calls fail                       |

```mermaid
stateDiagram-v2
    [*] --> Idle
    Idle --> Connecting : first intent
    Connecting --> Registering : kReady
    Registering --> Resyncing : client id
    Resyncing --> Synced : intents sent
    Synced --> Lost : connection lost
    Synced --> Suspect : connection lost (Option B)
    Suspect --> Resyncing : resumed
    Suspect --> Lost : T_linger expired
    Lost --> Connecting : Restart() after backoff
    Lost --> Idle : no intents
    Connecting --> Failed : kPermission
    Registering --> Failed : version mismatch
```

### 6.4 Reconnect and Registration

- `Restart()` from the `kStopped` callback while the registry is not empty (G4), otherwise `Idle`.
- Backoff: message_passing connect retry while the daemon is missing; own backoff (50 ms .. 5 s) after a close right
  after `kReady`, reset after a complete resync (G16).
- `kRegister` via `SendWithCallback` from the `kReady` callback: non-blocking, callback-safe (G5). `SendWaitReply`
  and the 1 s wait in `EnsureConnected` go.
- Not `Synced` within `T_escalate` or more than `N_breaks` per minute: report to health monitoring, keep retrying.

### 6.5 Resync

- From the registration reply callback: offers (visible early) -> searches, one `kRequestService` per target (G1) ->
  subscriptions (G3; `SdFacade` keeps them pending until the instance is available).
- Paced: `N_chunk` entries per step, limited by the send queue (16); live API calls via the cursor (section 8).
- `Synced` after the last entry (Option B: after the `kResyncDone` reply).
- `SdFacade` answers `kRequestService` for known instances with `kAvailability` at once.

```mermaid
sequenceDiagram
    participant App as Application (SdClient)
    participant SD as SD daemon (SdFacade)
    participant Net as Remote peers
    Note over SD: crash, launch manager restarts it
    App->>App: kClosedByPeer, Lost, handlers get not available and lost
    App->>SD: Restart(), connect retry until kReady
    App->>SD: kRegister (SendWithCallback)
    SD-->>App: reply with new client id
    App->>SD: kOfferService for all offers
    App->>SD: kRequestService for all search targets
    App->>SD: kSubscribe for all subscriptions
    SD->>Net: OfferService (reboot flag), FindService
    SD-->>App: kAvailability (known instances at once, others after the offer)
    SD->>Net: SubscribeEventgroup
    Net-->>SD: SubscribeEventgroupAck
    SD-->>App: kSubscriptionState (acknowledged)
```

### 6.6 Loss Handling

On `Lost` (P5, G2): clear `available_`, call every search handler with no instances and the subscription state
handler with `acknowledged == false` per subscription. The registry stays for the next resync; API calls from
handlers are only recorded. Matches the data path (`RemoveAll` in the event module).

### 6.7 SD Daemon Side

- Failed `Notify()` -> `RequestDisconnect()` (P4, G6).
- Owning client id per offered instance: disconnect and `kStopOfferService` stop only own offers; foreign offers are
  rejected (G10).
- Client id: lowest free from `0x0101`, released on disconnect; none free -> connection rejected (G11).
- lg-someip `on_disconnected_application` removes only the application's instances (G12).
- `ClientState`: fixed capacity `kMaxIntents`, preallocated for the max clients (G19).
- Application restart: no resync; existing cleanup, the new instance starts normally.

### 6.8 IPC Break: Option A and Option B

Both processes keep running, only the connection is broken.

**Option A (baseline):** like a crash: cleanup, `Lost`, resync. No protocol change, but offers flap (G13).

**Option B (proposed):** resume with mark and sweep (G13):

1. `SdFacade` sees the pid alive and keeps the state for `T_linger` (below the TTLs, e.g. 1 s).
2. `SdClient` enters `Suspect` (availability kept), reconnects and sends `kRegister` with previous id and epoch.
3. Same id and epoch held: reply `flag` 1 (resumed), entries marked unconfirmed; otherwise `Lost` and normal resync.
4. Client resends its registry and `kResyncDone`; the daemon withdraws unconfirmed entries, notifies the current
   states and replies.

To verify: `Notify()` before `Reply()` order on one connection. Protocol extension (`kProtocolVersion` 2):

| Message             | Direction                         | Content                                                                  | Used by                          |
| ------------------- | --------------------------------- | ------------------------------------------------------------------------ | -------------------------------- |
| `kRegister` request | Application -> daemon, with reply | `client_id`: previous id (0 = new), `minor`: daemon epoch                | Option B                         |
| `kRegister` reply   | Daemon -> application             | `client_id`, `flag` 1 = resumed, `minor`: daemon epoch (random at start) | Option B; epoch also logged in A |
| `kResyncDone`       | Application -> daemon, with reply | Daemon withdraws unconfirmed entries, notifies current states, replies   | Option B                         |
| `kPing`             | Application -> daemon, with reply | Empty; reply expected within `T_probe`, only while idle                  | Optional probe (G15)             |

## 7. Proposal - Routing Control Link (SD Daemon - SOME/IP Event Module)

`RoutingControlClient` with `SdOnlyRouter` (client, owns the routes, P3) -> `RoutingManager` (server, maps the routes
to LoLa and UDP, drops them on disconnect). Messages of 22 B + 2 B per event / field (`routing_control_protocol` v1),
no replies; addresses G7–G9, G14–G16, G18, G19.

- SD daemon -> event module: `kAddLocalService` / `kRemoveLocalService`, `kAddRemoteService` /
  `kRemoveRemoteService`, `kAddLocalSubscription` / `kRemoveLocalSubscription`, `kAddRemoteSubscription` /
  `kRemoveRemoteSubscription`, `kShutdown`.
- Event module -> SD daemon (`Notify()`): none today; only the optional `kPing` answer.

### 7.1 Detection

| Event on the SD daemon side                               | Reaction                                         |
| --------------------------------------------------------- | ------------------------------------------------ |
| `kStopping`/`kStopped` with `kClosedByPeer` or `kIoError` | `Connecting`, `Restart()` after own backoff (G7) |
| `Send()` error while `kReady`                             | `Stop()` (P4), then as above                     |
| No `kPing` answer within `T_probe`                        | `Stop()`, then as above (stall, G15)             |
| `kStopped` after `kShutdown` or own shutdown              | No restart                                       |
| `kStopped` with `kPermission`                             | No retry, report                                 |

Event module side: `OnDisconnect` -> `RemoveAll` as today; Option B keeps the routes for `T_grace` (pid gone: at
once). `RoutingControlClient` posts the events to the message loop of `SdOnlyRouter`.

### 7.2 Route Table

The complete last add command per key, kept by `SdOnlyRouter` independent of the connection (G8):

| Entry               | Key                                       | Added by                     | Removed by                 | Replayed as                                               |
| ------------------- | ----------------------------------------- | ---------------------------- | -------------------------- | --------------------------------------------------------- |
| Local service       | service, instance                         | offer of a local application | stop offer                 | `kAddLocalService` (local port, events, fields, major)    |
| Remote service      | service, instance                         | offer of a remote peer       | stop offer, TTL expiry     | `kAddRemoteService` (remote endpoint, local port, events) |
| Local subscription  | service, instance, event (+ client ids)   | first local subscriber       | last local subscriber gone | `kAddLocalSubscription`                                   |
| Remote subscription | service, instance, event, remote endpoint | subscribe of a remote peer   | stop subscribe, TTL expiry | `kAddRemoteSubscription`                                  |

- Routing changes update the table; sent at once in `Synced`, otherwise by the next replay. Removing a service also
  removes its subscriptions (as in the event module).
- One entry per key: add overwrites (e.g. remote subscription renewed every TTL cycle), add + remove before the replay
  cancel out. Fixed capacity from the configuration and `kMaxEvents` (G19).

### 7.3 States

| State        | Meaning                                     | On entry                                                 |
| ------------ | ------------------------------------------- | -------------------------------------------------------- |
| `Connecting` | message_passing connect retry (`kStarting`) | `Start()` / `Restart()`; route table still updated       |
| `Replaying`  | `kReady`, route table being sent            | Option B: `kSyncBegin`; entries in chunks                |
| `Synced`     | Event module routes match the route table   | Reset own backoff; live commands are sent directly       |
| `Suspended`  | Not synchronized for `T_grace`              | Stop local offers, withdraw remote subscriptions, report |

```mermaid
stateDiagram-v2
    [*] --> Connecting : daemon start
    Connecting --> Replaying : kReady
    Replaying --> Synced : snapshot sent (kSyncEnd)
    Replaying --> Connecting : connection lost / queue overflow
    Synced --> Connecting : kClosedByPeer / kIoError / Send error
    Connecting --> Suspended : T_grace expired
    Suspended --> Replaying : kReady
    Synced --> [*] : kShutdown
```

### 7.4 Reconnect

- `Restart()` from the `kStopped` callback after an unexpected loss (G7); not after `kShutdown` or own shutdown.
- Backoff: message_passing connect retry while the event module is missing; own backoff (50 ms .. 5 s) after a close
  right after `kReady` (`EBUSY`), reset after a complete replay (G16).
- Not `Synced` within `T_escalate` or more than `N_breaks` per minute: report to health monitoring. The SD daemon
  terminates only if the event module is reachable but the sync keeps failing; otherwise it stays `Suspended`.

### 7.5 Replay

- From the `kReady` task on the message loop thread: local services -> remote services -> local subscriptions ->
  remote subscriptions; live commands come from the same thread and follow the snapshot.
- Option A: no reset needed, the event module is always empty after a disconnect (`TxHandler` rejects
  `kAddLocalService` for an existing instance).
- Paced: `N_chunk` entries per message loop task, limited by the send queue (64) and the module queue (256); both
  sized for the worst-case snapshot, checked when the configuration is loaded.
- `Synced` after the last entry (Option B: after `kSyncEnd`).

```mermaid
sequenceDiagram
    participant SD as SD daemon (SdOnlyRouter)
    participant EM as Event module (RoutingManager)
    participant App as Applications
    participant Net as Remote peers
    Note over EM: crash, launch manager restarts it
    SD->>SD: kClosedByPeer, Connecting, route table still updated
    SD->>EM: Restart() after own backoff, connect retry until kReady
    SD->>EM: kAddLocalService for all local services
    SD->>EM: kAddRemoteService for all remote services
    SD->>EM: kAddLocalSubscription for all local subscriptions
    SD->>EM: kAddRemoteSubscription for all remote subscriptions
    EM-->>App: LoLa offers of remote services, proxies to local providers
    SD->>Net: OfferService, SubscribeEventgroup (only if it was Suspended)
    EM->>Net: SOME/IP notifications
```

### 7.6 Loss Handling

Not `Synced` within `T_grace` (P5, G18): the SD daemon suspends its SOME/IP side: stop local offers (TTL 0), withdraw
the subscriptions to remote eventgroups, report remote instances as not available and subscriptions as lost to the
applications. Application intents and route table stay; offers and subscriptions resume after the replay. Shorter
outages are only a gap in the notifications; fields send their initial value again after the replay.

### 7.7 Event Module Side

- Full command queue -> `RequestDisconnect()` instead of discarding (P4, G9).
- New connection of the same pid replaces the old one, otherwise `EBUSY` (G16).
- Disconnect without `kShutdown`: `RemoveAll` at once (Option A) or after `T_grace` (Option B).
- Health monitoring checkpoints from the poll loop (G15).
- QNX: the module runs inside io-sock; its crash terminates io-sock, the SD daemon terminates on the fatal
  SOME/IP-SD socket errors: SD daemon restart scenario.

### 7.8 IPC Break: Option A and Option B

Both processes keep running, only the connection is broken; SOME/IP-SD is not affected, only the data path.

**Option A (baseline):** `RemoveAll`, reconnect, full replay. No protocol change, but a data gap (G14).

**Option B (proposed):** keep the routes, mark and sweep (G14):

1. `RoutingManager` keeps all routes for `T_grace` (e.g. 1 s) and keeps forwarding; not synchronized by then:
   `RemoveAll`.
2. The SD daemon starts every connection with `kSyncBegin`: all routes are marked unconfirmed.
3. Snapshot: an identical add confirms the route without touching LoLa; other parameters replace it.
4. `kSyncEnd` removes the routes still unconfirmed (restarted daemon: stale routes; fresh module: nothing).

No replies in the protocol (`RoutingManager` rejects requests with `ENOTSUP`). Protocol extension
(`kProtocolVersion` 2):

| Message      | Direction                 | Content                                                         | Used by              |
| ------------ | ------------------------- | --------------------------------------------------------------- | -------------------- |
| `kSyncBegin` | SD daemon -> event module | Empty; marks all routes as unconfirmed                          | Option B             |
| `kSyncEnd`   | SD daemon -> event module | Empty; removes the routes still unconfirmed                     | Option B             |
| `kPing`      | SD daemon -> event module | Empty; answered by `Notify()` within `T_probe`, only while idle | Optional probe (G15) |

## 8. Replay and Buffering

Replay as a **state snapshot** (intent registry, route table): bounded, idempotent, testable. A message log replay is
rejected (unbounded, stale pairs, changing client ids). Towards the network no replay is needed: SOME/IP-SD is soft
state, and a restarted daemon must announce its reboot. Recording SD traffic (pcap) is useful for tests only.

### Replay Buffer

The client side of each link buffers what it replays. The buffer holds **state, not messages**, and its size is
limited for memory and replay time:

- **Coalescing:** one entry per key. An add overwrites the entry (e.g. the remote subscription renewed every TTL
  cycle), a remove deletes it, add and remove while disconnected cancel out. The size depends on the configuration,
  not on the outage duration or the message rate.
- **No message queue while disconnected:** only the table changes; the replay is generated from it after the
  reconnect.
- **Fixed capacity, preallocated** at startup from the configuration; no allocation at runtime or on the replay path
  (G19). The capacity is checked when the configuration is loaded.

| Buffer          | Where          | Upper bound of entries                                                                                                                                            | Entry (wire)                              |
| --------------- | -------------- | ----------------------------------------------------------------------------------------------------------------------------------------------------------------- | ----------------------------------------- |
| Intent registry | `SdClient`     | Offers + searches + subscriptions of the application, limited by `kMaxIntents` per client                                                                         | 16 B                                      |
| `ClientState`   | `SdFacade`     | `kMaxIntents` x max clients (`ServerConfig`: 64)                                                                                                                  | 16 B                                      |
| Route table     | `SdOnlyRouter` | Configured service instances; local subscriptions: events of subscribed remote services; remote subscriptions: events of local services x `kMaxRemoteSubscribers` | 22 B + 2 B x (events + fields), max 278 B |

- **Overflow:** the new entry is rejected and reported (API error, subscribe NACK to a remote subscriber, log and
  counter). An existing entry is never evicted, that would silently lose state.
- **Pacing:** the replay sends at most `N_chunk` entries per message loop iteration, limited by the free transport
  queue (`SdClient` 16, `RoutingControlClient` 64 queued sends, `RoutingManager` 256). A cursor over the ordered table
  avoids a second buffer: live changes update the table; changes behind the cursor are sent at once, the ones ahead
  are covered by the replay.
- **Budget:** worst-case replay time = entries / `N_chunk` x loop cycle; it must stay below `T_grace` (Option B), which
  limits the table size in the configuration.
- **Daemon to application:** notifications are not buffered while an application is disconnected; after the resume
  the daemon sends the current availability and subscription states from its tables.

## 9. Timing

| Phase                              | Duration                                                  |
| ---------------------------------- | --------------------------------------------------------- |
| Crash detection                    | Immediate (OS)                                            |
| Reconnect                          | Peer restart + connect retry (50 ms .. 5 s)               |
| Resync                             | Proportional to the snapshot, local IPC                   |
| Remote availability after restart  | `FindService` answer, at the latest the next cyclic offer |
| Remote subscriptions after restart | After the remote peer received the new offer              |
| SOME/IP side suspended             | `T_grace` after losing the routing control link           |

## 10. Requirement Candidates

1. `SdClient` keeps its intents independent of the connection, reconnects on its own and resends them after every
   registration.
2. `SdClient` reports instances as not available and subscriptions as lost on connection loss.
3. `SdFacade` closes a connection whose notification fails, stops offers only for the owning client and never assigns
   an id in use or below `0x0101`.
4. `RoutingControlClient` reconnects after an unexpected loss; `SdOnlyRouter` keeps the complete routing state and
   replays it after every connect.
5. `RoutingManager` closes the connection instead of discarding a command on a full queue.
6. Both clients use an own growing backoff and report a link not synchronized within `T_escalate`.
7. `SdClient` enters `Failed` on a protocol version mismatch.
8. Option B: `SdFacade` and `RoutingManager` keep the state of a running peer for a grace period and reconcile it.
9. SD daemon and event module report health monitoring checkpoints from their message loops.
10. The SD daemon suspends its SOME/IP side while the routing control link is not synchronized for `T_grace`, and
    terminates on fatal SOME/IP-SD socket errors.
11. The event module removes all routes at once when the SD daemon terminated without `kShutdown`.
12. All replay buffers have a fixed capacity derived from the configuration, reject entries on overflow and are
    replayed in chunks of at most `N_chunk`.

## 11. Verification

- Unit tests with fake connections: resync order, `Lost` notifications, backoff, queue overflow, offer ownership,
  client id reuse.
- SD e2e tests (`//score/someip/test:linux_sd_e2e_test`, `:qnx_sd_e2e_test`): kill applications, SD daemon and event
  module (`kill -9` / `slay -f`, io-sock on QNX), restart them (applications also repeatedly) and check rediscovery,
  notifications and the suspension of the SOME/IP side.
- Fault injection with running processes: close the socket in the process, fail `Send()`/`Notify()`, block a
  callback (stall), mismatching protocol version.
- Buffer limits: fill all tables to capacity, check the overflow rejection, measure the worst-case replay time
  against `T_grace` and the memory use.

## 12. Open Points

- lg-someip: immediate answer to an internal `FindService`? Reboot flag after daemon restart? `remove_subscribe_route`
  for a disconnected application? Network unsubscribe while other local subscribers remain?
- QNX: does an event module crash terminate io-sock; restart order of io-sock, module and SD daemon; pid check of the
  SD daemon inside io-sock.
- LoLa behavior when the event module crashes as provider and as consumer.
- "Accept and record" vs. the current "fail fast" of `SdClient` API calls.
- Values of `T_linger`, `T_grace`, `T_probe`, `T_escalate`, `N_breaks` relative to the SD TTLs.
- Values of `kMaxIntents`, `kMaxRemoteSubscribers` and `N_chunk`; memory budget of the SD daemon and the io-sock
  module.
- Option A first or Option B directly (A is a subset of B)?
