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
#include "score/mw/com/impl/bindings/lola/service_discovery/client/lazy_inotify_instance.h"

#include "score/os/utils/inotify/inotify_instance_impl.h"

#include <cerrno>
#include <utility>

namespace score::mw::com::impl::lola
{

LazyInotifyInstance::LazyInotifyInstance() noexcept
    : LazyInotifyInstance{[]() -> std::unique_ptr<os::InotifyInstance> {
          return std::make_unique<os::InotifyInstanceImpl>();
      }}
{
}

LazyInotifyInstance::LazyInotifyInstance(Factory factory) noexcept : factory_{std::move(factory)} {}

score::cpp::expected_blank<os::Error> LazyInotifyInstance::IsValid() const noexcept
{
    const std::lock_guard<std::mutex> lock{mutex_};
    if (real_ == nullptr)
    {
        return {};
    }
    return real_->IsValid();
}

void LazyInotifyInstance::Close() noexcept
{
    const std::lock_guard<std::mutex> lock{mutex_};
    closed_ = true;
    if (real_ != nullptr)
    {
        real_->Close();
    }
    real_created_.notify_all();
}

score::cpp::expected<os::InotifyWatchDescriptor, os::Error> LazyInotifyInstance::AddWatch(
    safecpp::zstring_view pathname,
    os::Inotify::EventMask event_mask) noexcept
{
    os::InotifyInstance* real{nullptr};
    {
        const std::lock_guard<std::mutex> lock{mutex_};
        if (real_ == nullptr)
        {
            if (closed_)
            {
                // Fail like a closed InotifyInstanceImpl instead of opening an instance that is never read or closed.
                return score::cpp::make_unexpected(os::Error::createFromErrno(EBADF));
            }
            real_ = factory_();
            real_created_.notify_all();
        }
        real = real_.get();
    }
    return real->AddWatch(pathname, event_mask);
}

score::cpp::expected_blank<os::Error> LazyInotifyInstance::RemoveWatch(
    os::InotifyWatchDescriptor watch_descriptor) noexcept
{
    os::InotifyInstance* real{nullptr};
    {
        const std::lock_guard<std::mutex> lock{mutex_};
        real = real_.get();
    }
    if (real == nullptr)
    {
        // RemoveWatch() is only ever called with a descriptor returned by a prior AddWatch() on this instance, which
        // would have already constructed the real instance.
        return score::cpp::make_unexpected(os::Error::createFromErrno(EINVAL));
    }
    return real->RemoveWatch(watch_descriptor);
}

score::cpp::expected<score::cpp::static_vector<os::InotifyEvent, os::InotifyInstance::max_events>, os::Error>
LazyInotifyInstance::Read() noexcept
{
    os::InotifyInstance* real{nullptr};
    {
        std::unique_lock<std::mutex> lock{mutex_};
        real_created_.wait(lock, [this] {
            return (real_ != nullptr) || closed_;
        });
        if (real_ == nullptr)
        {
            // Close() was called before the first AddWatch(); there is nothing to read from.
            return score::cpp::make_unexpected(os::Error::createFromErrno(EINTR));
        }
        // Constructing the real instance can fail, e.g. because the OS component servicing inotify is not up yet.
        // That cannot be retried, so block like an unconstructed instance instead of busy-failing on every Read().
        real_created_.wait(lock, [this] {
            return real_->IsValid().has_value() || closed_;
        });
        if (!real_->IsValid().has_value())
        {
            return score::cpp::make_unexpected(os::Error::createFromErrno(EINTR));
        }
        real = real_.get();
    }
    return real->Read();
}

}  // namespace score::mw::com::impl::lola
