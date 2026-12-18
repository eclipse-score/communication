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
#include "score/someip/test/functional/apps/ets_mw_com/ets_mw_com_service.h"

#include "score/mw/com/runtime.h"
#include "score/mw/com/types.h"

#include <pthread.h>

#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace
{

using score::someip::test::EtsSkeleton;

/// Must match the serviceInstances entry of config/mw_com_config.json.
constexpr std::string_view kInstanceSpecifier{"score/someip/EtsMwComProvider"};
constexpr std::chrono::milliseconds kBurstTick{100};

/// test_cases/someip_itf/dut.py looks for these messages. Keep them in step.
bool ReportIfFailed(const std::string_view what, const score::Result<void>& result)
{
    if (!result.has_value())
    {
        std::cerr << "ets_mw_com: " << what << " failed: " << result.error() << std::endl;
        return false;
    }
    return true;
}

/// Sends the bursts of triggerEventUINT8 on its own thread, so that the method handler returns immediately.
class EventBurst
{
  public:
    explicit EventBurst(EtsSkeleton& skeleton) : skeleton_{skeleton} {}

    ~EventBurst()
    {
        Join();
    }

    EventBurst(const EventBurst&) = delete;
    EventBurst& operator=(const EventBurst&) = delete;
    EventBurst(EventBurst&&) = delete;
    EventBurst& operator=(EventBurst&&) = delete;

    /// Sends the counters 0, 1, ...: the first at once, then duration / debounce more, debounce ticks apart.
    /// Two requests can arrive on two threads, so the mutex guards the join and the assignment of the thread.
    void Start(const std::uint8_t duration, const std::uint8_t debounce)
    {
        std::lock_guard<std::mutex> lock{mutex_};
        JoinLocked();
        thread_ = std::thread{[this, duration, debounce]() {
            const std::uint32_t repetitions = (debounce == 0U) ? 0U : (std::uint32_t{duration} / debounce);
            for (std::uint32_t counter{0U}; counter <= repetitions; ++counter)
            {
                if (counter != 0U)
                {
                    std::this_thread::sleep_for(kBurstTick * debounce);
                }
                if (!ReportIfFailed("TestEventUINT8 Send",
                                    skeleton_.test_event_uint8_.Send(static_cast<std::uint8_t>(counter))))
                {
                    return;
                }
            }
        }};
    }

    void Join()
    {
        std::lock_guard<std::mutex> lock{mutex_};
        JoinLocked();
    }

  private:
    void JoinLocked()
    {
        if (thread_.joinable())
        {
            thread_.join();
        }
    }

    EtsSkeleton& skeleton_;
    std::mutex mutex_;
    std::thread thread_;
};

}  // namespace

int main()
{
    // Block the termination signals before any thread is started; they are consumed by sigwait below.
    sigset_t signals{};
    static_cast<void>(sigemptyset(&signals));
    static_cast<void>(sigaddset(&signals, SIGINT));
    static_cast<void>(sigaddset(&signals, SIGTERM));
    static_cast<void>(pthread_sigmask(SIG_BLOCK, &signals, nullptr));

    // Reads ./etc/mw_com_config.json.
    score::mw::com::runtime::InitializeRuntime(score::mw::com::runtime::RuntimeConfiguration{});

    auto instance_specifier = score::mw::com::InstanceSpecifier::Create(std::string{kInstanceSpecifier});
    if (!instance_specifier.has_value())
    {
        std::cerr << "ets_mw_com: instance specifier rejected: " << instance_specifier.error() << std::endl;
        return EXIT_FAILURE;
    }

    auto skeleton = EtsSkeleton::Create(std::move(instance_specifier).value());
    if (!skeleton.has_value())
    {
        std::cerr << "ets_mw_com: skeleton not created: " << skeleton.error() << std::endl;
        return EXIT_FAILURE;
    }

    EventBurst burst{*skeleton};
    const bool configured =
        ReportIfFailed(
            "triggerEventUINT8 RegisterHandler",
            skeleton->trigger_event_uint8_.RegisterHandler(
                [&burst](const std::uint8_t& /* start */, const std::uint8_t& duration, const std::uint8_t& debounce) {
                    burst.Start(duration, debounce);
                })) &&
        ReportIfFailed("echoUINT8 RegisterHandler",
                       skeleton->echo_uint8_.RegisterHandler([](std::uint8_t& out, const std::uint8_t& in) {
                           out = in;
                       }));
    if (!configured || !ReportIfFailed("offer", skeleton->OfferService()))
    {
        return EXIT_FAILURE;
    }
    std::cout << "ets_mw_com: offered" << std::endl;

    int signal_number{0};
    static_cast<void>(sigwait(&signals, &signal_number));

    // Stop the offer first, so that no handler can start a new burst.
    skeleton->StopOfferService();
    burst.Join();
    return EXIT_SUCCESS;
}
