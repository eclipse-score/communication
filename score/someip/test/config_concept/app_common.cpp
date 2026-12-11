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

#include "score/someip/test/config_concept/app_common.h"

#include "score/someip/config/someip_config.h"
#include "score/someip/routing_module/lola_mapping/lola_mapping.h"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace score::someip::config_concept
{
namespace
{
namespace com = score::mw::com;
using score::someip::routing_module::EventSample;
}  // namespace

void Require(const bool condition, const char* const message)
{
    if (!condition)
    {
        throw std::runtime_error{message};
    }
}

EventProvider::EventProvider(const std::string_view instance_specifier,
                             const std::string_view event_name,
                             const std::size_t sample_size)
    : event_name_{event_name}
{
    const auto specifier = com::InstanceSpecifier::Create(std::string{instance_specifier});
    Require(specifier.has_value(), "invalid provider instance specifier");
    const com::EventInfo event_info{event_name_, com::DataTypeMetaInfo{sample_size, alignof(EventSample)}};
    com::GenericSkeletonServiceElementInfo elements{};
    elements.events = score::cpp::span<const com::EventInfo>{&event_info, 1U};
    auto skeleton = com::GenericSkeleton::Create(specifier.value(), elements);
    Require(skeleton.has_value(), "creating provider failed");
    skeleton_.emplace(std::move(skeleton).value());
    auto events = skeleton_->GetEvents();
    const auto found = events.find(event_name_);
    Require(found != events.end(), "provider event missing");
    event_ = &found->second;
    Require(skeleton_->OfferService().has_value(), "offering provider failed");
}

EventProvider::~EventProvider()
{
    skeleton_->StopOfferService();
}

bool EventProvider::PublishSomeip(const std::vector<std::uint8_t>& payload)
{
    auto allocation = event_->Allocate();
    if (!allocation.has_value())
    {
        return false;
    }
    auto slot = std::move(allocation).value();
    auto* const sample = static_cast<EventSample*>(slot.Get());
    *sample = EventSample{};
    sample->size = static_cast<std::uint32_t>(payload.size());
    std::copy(payload.cbegin(), payload.cend(), sample->payload.begin());
    return event_->Send(std::move(slot)).has_value();
}

bool EventProvider::PublishRaw(const std::vector<std::uint8_t>& bytes)
{
    auto allocation = event_->Allocate();
    if (!allocation.has_value())
    {
        return false;
    }
    auto slot = std::move(allocation).value();
    std::copy(bytes.cbegin(), bytes.cend(), static_cast<std::uint8_t*>(slot.Get()));
    return event_->Send(std::move(slot)).has_value();
}

SomeipEventConsumer::SomeipEventConsumer(const std::string_view instance_specifier, const std::string_view event_name)
    : instance_specifier_{instance_specifier}, event_name_{event_name}
{
}

SomeipEventConsumer::~SomeipEventConsumer()
{
    if (event_ != nullptr)
    {
        event_->Unsubscribe();
    }
}

bool SomeipEventConsumer::TryConnect()
{
    if (event_ != nullptr)
    {
        return true;
    }
    const auto specifier = com::InstanceSpecifier::Create(std::string{instance_specifier_});
    Require(specifier.has_value(), "invalid consumer instance specifier");
    const auto handles = com::GenericProxy::FindService(specifier.value());
    Require(handles.has_value(), "finding service failed");
    if (handles.value().empty())
    {
        return false;
    }
    auto proxy = com::GenericProxy::Create(handles.value().front());
    Require(proxy.has_value(), "creating proxy failed");
    proxy_.emplace(std::move(proxy).value());
    const auto found = proxy_->GetEvents().find(event_name_);
    Require(found != proxy_->GetEvents().end(), "consumer event missing");
    event_ = &found->second;
    Require(event_->Subscribe(config::kAppMaxSamples).has_value(), "subscribing failed");
    return true;
}

std::vector<std::vector<std::uint8_t>> SomeipEventConsumer::Receive()
{
    std::vector<std::vector<std::uint8_t>> payloads{};
    if (event_ == nullptr)
    {
        return payloads;
    }
    static_cast<void>(event_->GetNewSamples(
        [&payloads](com::SamplePtr<void> sample) noexcept {
            const auto* const event_sample = static_cast<const EventSample*>(sample.Get());
            const auto size = std::min<std::size_t>(event_sample->size, event_sample->payload.size());
            payloads.emplace_back(event_sample->payload.cbegin(),
                                  std::next(event_sample->payload.cbegin(), static_cast<std::ptrdiff_t>(size)));
        },
        config::kAppMaxSamples));
    return payloads;
}

}  // namespace score::someip::config_concept
