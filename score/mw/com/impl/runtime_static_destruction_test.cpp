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
// AI Disclosure: This file was largely AI-generated. The AI-generated
// portions are made available under CC0-1.0 and not subject to the
// project's license. The human contributor has reviewed and verified
// that the content is correct.
// SPDX-License-Identifier: Apache-2.0 AND CC0-1.0
// Assisted-by: Anthropic Claude Opus 5.5 (claude-opus-5-5)

// The LoLa service discovery worker thread is part of the static Runtime and runs until the Runtime is destroyed at
// exit. Static objects are destroyed in the reverse order of their construction, so the test arranges the order: the
// Runtime, then a gate whose destructor makes the worker handle a new instance, then the start of a search. Any
// static object that the worker first builds after the gate is destroyed before the gate, and the worker then uses a
// destroyed object.
#include "score/mw/com/impl/runtime.h"

#include "score/mw/com/impl/find_service_handle.h"
#include "score/mw/com/impl/find_service_handler.h"
#include "score/mw/com/impl/handle_type.h"
#include "score/mw/com/impl/instance_specifier.h"
#include "score/mw/com/runtime_configuration.h"

#include <dirent.h>
#include <fcntl.h>
#include <gtest/gtest.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <string>
#include <utility>

namespace score::mw::com::impl
{
namespace
{

constexpr auto kInstanceSpecifier = "test/runtime_static_destruction";
// Generous for slow targets (emulated QNX): a passing run returns as soon as the worker reports the instance.
constexpr std::chrono::seconds kEventTimeout{30};
constexpr int kExitHandlerNotCalled{3};

#ifdef __QNXNTO__
const std::string kServiceDirectory{"/tmp_discovery/mw_com_lola/service_discovery/20823"};
#else
const std::string kServiceDirectory{"/tmp/mw_com_lola/service_discovery/20823"};
#endif
const std::string kInstanceDirectory{kServiceDirectory + "/41"};

constexpr auto kConfiguration = R"({
  "serviceTypes": [
    {
      "serviceTypeName": "/test/runtime_static_destruction",
      "version": {"major": 1, "minor": 0},
      "bindings": [{"binding": "SHM", "serviceId": 20823, "events": []}]
    }
  ],
  "serviceInstances": [
    {
      "instanceSpecifier": "test/runtime_static_destruction",
      "serviceTypeName": "/test/runtime_static_destruction",
      "version": {"major": 1, "minor": 0},
      "instances": [{"asil-level": "QM", "binding": "SHM", "events": []}]
    }
  ],
  "global": {"asil-level": "QM"}
})";

// Plain POSIX calls only: no static object of the Runtime's dependencies may be built before the Runtime.
void RemoveDirectory(const std::string& path)
{
    DIR* const dir = ::opendir(path.c_str());
    if (dir == nullptr)
    {
        return;
    }
    for (const dirent* entry = ::readdir(dir); entry != nullptr; entry = ::readdir(dir))
    {
        const std::string name{entry->d_name};
        if ((name != ".") && (name != ".."))
        {
            ::unlink((path + "/" + name).c_str());
        }
    }
    ::closedir(dir);
    ::rmdir(path.c_str());
}

void CreateEmptyDirectories(const std::string& path)
{
    for (std::size_t pos = path.find('/', 1U); pos != std::string::npos; pos = path.find('/', pos + 1U))
    {
        ::mkdir(path.substr(0U, pos).c_str(), 0777);
    }
    ::mkdir(path.c_str(), 0777);
    DIR* const dir = ::opendir(path.c_str());
    if (dir == nullptr)
    {
        return;
    }
    for (const dirent* entry = ::readdir(dir); entry != nullptr; entry = ::readdir(dir))
    {
        const std::string name{entry->d_name};
        if ((name != ".") && (name != ".."))
        {
            ::unlink((path + "/" + name).c_str());
        }
    }
    ::closedir(dir);
}

class AvailabilityLatch
{
  public:
    void Set() noexcept
    {
        std::lock_guard<std::mutex> lock{mutex_};
        available_ = true;
        condition_.notify_all();
    }

    bool Wait()
    {
        std::unique_lock<std::mutex> lock{mutex_};
        return condition_.wait_for(lock, kEventTimeout, [this] {
            return available_;
        });
    }

  private:
    std::mutex mutex_{};
    std::condition_variable condition_{};
    bool available_{false};
};

/// Destroyed at exit after the static objects first built by the search and before the Runtime: offers the instance
/// by creating its directory and flag file, and waits until the worker handled them. The new directory makes the
/// worker scan it (os::Dirent, os::Stat) and build its search path.
class ExitGate
{
  public:
    ExitGate(std::string flag_file, AvailabilityLatch& latch) : flag_file_{std::move(flag_file)}, latch_{latch} {}

    ~ExitGate()
    {
        const auto start = std::chrono::steady_clock::now();
        ::mkdir(kInstanceDirectory.c_str(), 0777);
        const int fd = ::open(flag_file_.c_str(), O_CREAT | O_WRONLY, 0644);
        if (fd >= 0)
        {
            ::close(fd);
        }
        const bool handled = latch_.Wait();
        const auto waited =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
        std::fprintf(stderr,
                     "worker reported the instance: %s after %lld ms\n",
                     handled ? "yes" : "no",
                     static_cast<long long>(waited.count()));
        // Only the file: the worker treats a deleted instance directory as outside tampering and aborts.
        ::unlink(flag_file_.c_str());
        if (!handled)
        {
            std::_Exit(kExitHandlerNotCalled);
        }
    }

    ExitGate(const ExitGate&) = delete;
    ExitGate& operator=(const ExitGate&) = delete;
    ExitGate(ExitGate&&) = delete;
    ExitGate& operator=(ExitGate&&) = delete;

  private:
    std::string flag_file_;
    AvailabilityLatch& latch_;
};

[[noreturn]] void StartASearchAndExitWhileTheWorkerHandlesAnEvent()
{
    const char* const test_tmpdir = std::getenv("TEST_TMPDIR");
    const std::string configuration_path{std::string{(test_tmpdir != nullptr) ? test_tmpdir : "/tmp"} +
                                         "/runtime_static_destruction_test.json"};
    std::ofstream{configuration_path} << kConfiguration;
    CreateEmptyDirectories(kServiceDirectory);
    RemoveDirectory(kInstanceDirectory);

    // Outlives the Runtime: the worker may call the handler until the Runtime is destroyed.
    static AvailabilityLatch latch{};
    Runtime::Initialize(runtime::RuntimeConfiguration{filesystem::Path{configuration_path}});
    auto& runtime = Runtime::getInstance();
    // The flag file of an offer by another process (any pid but ours).
    static ExitGate gate{kInstanceDirectory + "/" + std::to_string(::getpid() + 1) + "_asil-qm_7", latch};

    const auto result = runtime.GetServiceDiscovery().StartFindService(
        [](ServiceHandleContainer<HandleType> handles, FindServiceHandle) noexcept {
            if (!handles.empty())
            {
                latch.Set();
            }
        },
        InstanceSpecifier::Create(std::string{kInstanceSpecifier}).value());
    std::exit(result.has_value() ? EXIT_SUCCESS : EXIT_FAILURE);
}

TEST(RuntimeStaticDestructionTest, DiscoveryWorkerHandlesAnEventDuringStaticDestructionWithoutTouchingDestroyedObjects)
{
    RecordProperty("Description",
                   "A discovery event handled during static destruction must not use destroyed static objects: the "
                   "process exits normally and the search is told the instance is available.");
    RecordProperty("TestType", "Fault injection test");
    RecordProperty("DerivationTechnique", "Analysis of boundary values");

    // A child process of its own (fresh static objects), forked while this process has a single thread. Not a gtest
    // death test: it must check how the child ended, not only that it ended.
    const pid_t child = ::fork();
    ASSERT_NE(child, -1);
    if (child == 0)
    {
        StartASearchAndExitWhileTheWorkerHandlesAnEvent();
    }
    int status{0};
    ASSERT_EQ(::waitpid(child, &status, 0), child);
    RemoveDirectory(kInstanceDirectory);
    ASSERT_TRUE(WIFEXITED(status)) << "child ended by signal " << (WIFSIGNALED(status) ? WTERMSIG(status) : 0);
    EXPECT_EQ(WEXITSTATUS(status), 0) << "exit code " << WEXITSTATUS(status) << " (" << kExitHandlerNotCalled
                                      << ": the worker did not report the instance during exit; " << EXIT_FAILURE
                                      << ": the search did not start)";
}

}  // namespace
}  // namespace score::mw::com::impl
