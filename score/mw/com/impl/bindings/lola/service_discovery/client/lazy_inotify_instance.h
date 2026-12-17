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
#ifndef SCORE_MW_COM_IMPL_BINDINGS_LOLA_SERVICE_DISCOVERY_CLIENT_LAZY_INOTIFY_INSTANCE_H
#define SCORE_MW_COM_IMPL_BINDINGS_LOLA_SERVICE_DISCOVERY_CLIENT_LAZY_INOTIFY_INSTANCE_H

#include "score/os/utils/inotify/inotify_instance.h"

#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>

namespace score::mw::com::impl::lola
{

/**
 * @brief Decorates an InotifyInstance so that it is only constructed on the first AddWatch() call.
 *
 * A pure provider never calls AddWatch(), so it never pays for an inotify instance, e.g. an open file descriptor or
 * a dependency on the OS component that services inotify. Read() blocks until the first AddWatch() call, or returns
 * once Close() is called before that happens. If constructing the real instance fails, Read() keeps blocking instead
 * of busy-failing, since a failed construction cannot be retried until the next process start.
 */
class LazyInotifyInstance final : public os::InotifyInstance
{
  public:
    /// @brief Constructs the real InotifyInstance to delegate to, once one is needed.
    using Factory = std::function<std::unique_ptr<os::InotifyInstance>()>;

    /// @brief Uses an InotifyInstanceImpl as the real instance. Use in production code.
    LazyInotifyInstance() noexcept;

    /// @brief Used to inject the real instance for tests.
    explicit LazyInotifyInstance(Factory factory) noexcept;

    LazyInotifyInstance(const LazyInotifyInstance&) = delete;
    LazyInotifyInstance& operator=(const LazyInotifyInstance&) = delete;
    LazyInotifyInstance(LazyInotifyInstance&&) = delete;
    LazyInotifyInstance& operator=(LazyInotifyInstance&&) = delete;
    ~LazyInotifyInstance() override = default;

    /// @brief Valid before the real instance is constructed; afterwards reflects the real instance.
    score::cpp::expected_blank<os::Error> IsValid() const noexcept override;

    void Close() noexcept override;

    /// @brief Constructs the real instance on the first call, then delegates to it. Fails without constructing the
    ///        real instance if Close() was called before.
    score::cpp::expected<os::InotifyWatchDescriptor, os::Error> AddWatch(
        safecpp::zstring_view pathname,
        os::Inotify::EventMask event_mask) noexcept override;

    score::cpp::expected_blank<os::Error> RemoveWatch(os::InotifyWatchDescriptor watch_descriptor) noexcept override;

    /// @brief Blocks until the real instance is constructed by AddWatch() and valid, then delegates to it. Returns
    ///        an error if Close() is called before that happens, including while waiting for a real instance whose
    ///        construction failed (e.g. because the OS component servicing inotify is not up yet) to become valid.
    score::cpp::expected<score::cpp::static_vector<os::InotifyEvent, max_events>, os::Error> Read() noexcept override;

  private:
    mutable std::mutex mutex_;
    std::condition_variable real_created_;
    bool closed_{false};
    std::unique_ptr<os::InotifyInstance> real_;
    Factory factory_;
};

}  // namespace score::mw::com::impl::lola

#endif  // SCORE_MW_COM_IMPL_BINDINGS_LOLA_SERVICE_DISCOVERY_CLIENT_LAZY_INOTIFY_INSTANCE_H
