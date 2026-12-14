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
#ifndef SCORE_SOMEIP_TEST_CONFIG_CONCEPT_APP_COMMON_H
#define SCORE_SOMEIP_TEST_CONFIG_CONCEPT_APP_COMMON_H

#include "score/mw/com/types.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace score::someip::config_concept
{

void Require(bool condition, const char* message);

/// LoLa provider of one event; for a SOME/IP event the routing module subscribes to it and sends it to the network.
class EventProvider
{
  public:
    EventProvider(std::string_view instance_specifier, std::string_view event_name, std::size_t sample_size);
    EventProvider(const EventProvider&) = delete;
    EventProvider& operator=(const EventProvider&) = delete;
    EventProvider(EventProvider&&) = delete;
    EventProvider& operator=(EventProvider&&) = delete;
    ~EventProvider();

    /// Publishes a SOME/IP payload as routing_module::EventSample.
    bool PublishSomeip(const std::vector<std::uint8_t>& payload);
    /// Publishes raw bytes for a non-SOME/IP (IPC) event.
    bool PublishRaw(const std::vector<std::uint8_t>& bytes);

  private:
    std::string event_name_;
    std::optional<mw::com::GenericSkeleton> skeleton_{};
    mw::com::GenericSkeletonEvent* event_{nullptr};
};

/// LoLa consumer of a SOME/IP event provided by the routing module, subscribed with config::kAppMaxSamples.
class SomeipEventConsumer
{
  public:
    SomeipEventConsumer(std::string_view instance_specifier, std::string_view event_name);
    SomeipEventConsumer(const SomeipEventConsumer&) = delete;
    SomeipEventConsumer& operator=(const SomeipEventConsumer&) = delete;
    SomeipEventConsumer(SomeipEventConsumer&&) = delete;
    SomeipEventConsumer& operator=(SomeipEventConsumer&&) = delete;
    ~SomeipEventConsumer();

    /// Finds and subscribes once the routing module offers the service; returns whether subscribed.
    bool TryConnect();
    /// Returns the payloads of the new samples.
    std::vector<std::vector<std::uint8_t>> Receive();

  private:
    std::string instance_specifier_;
    std::string event_name_;
    std::optional<mw::com::GenericProxy> proxy_{};
    mw::com::GenericProxyEvent* event_{nullptr};
};

}  // namespace score::someip::config_concept

#endif  // SCORE_SOMEIP_TEST_CONFIG_CONCEPT_APP_COMMON_H
