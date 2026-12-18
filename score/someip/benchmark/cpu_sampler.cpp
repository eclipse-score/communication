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
#include "score/someip/benchmark/cpu_sampler.h"

#include <devctl.h>
#include <dirent.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/neutrino.h>
#include <sys/procfs.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string_view>

namespace score::someip::benchmark
{
namespace
{

/// Thread name given by kthread_add() in the routing module.
constexpr std::string_view kModuleThreadName{"someip"};
constexpr std::int32_t kProcntoPid{1};

class ProcFile
{
  public:
    explicit ProcFile(const std::int32_t pid) : fd_{::open(("/proc/" + std::to_string(pid) + "/as").c_str(), O_RDONLY)}
    {
    }
    ProcFile(const ProcFile&) = delete;
    ProcFile& operator=(const ProcFile&) = delete;
    ProcFile(ProcFile&&) = delete;
    ProcFile& operator=(ProcFile&&) = delete;
    ~ProcFile()
    {
        if (fd_ >= 0)
        {
            static_cast<void>(::close(fd_));
        }
    }

    [[nodiscard]] int Get() const noexcept
    {
        return fd_;
    }

  private:
    int fd_;
};

std::string ProcessName(const std::int32_t pid)
{
    std::string path{};
    {
        const ProcFile file{pid};
        if (file.Get() >= 0)
        {
            struct
            {
                procfs_debuginfo info;
                // NOLINTNEXTLINE(modernize-avoid-c-arrays): procfs_debuginfo ends with a variable-length path.
                char buffer[PATH_MAX];
            } map{};
            if (::devctl(file.Get(), DCMD_PROC_MAPDEBUG_BASE, &map, sizeof(map), nullptr) == EOK)
            {
                // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-array-to-pointer-decay): C string from procfs.
                path = map.info.path;
            }
        }
    }
    if (path.empty())
    {
        std::ifstream file{"/proc/" + std::to_string(pid) + "/exefile"};
        std::getline(file, path);
    }
    const auto slash = path.rfind('/');
    return (slash == std::string::npos) ? path : path.substr(slash + 1U);
}

std::string ThreadName(const int fd, const std::int32_t tid)
{
    procfs_threadctl control{};
    control.tid = static_cast<std::uint32_t>(tid);
    control.cmd = _NTO_TCTL_NAME;
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): procfs passes the thread name in the data buffer.
    auto* const name = reinterpret_cast<struct _thread_name*>(control.data);
    name->new_name_len = -1;
    name->name_buf_len = static_cast<int>(sizeof(control.data) - sizeof(struct _thread_name));
    if (::devctl(fd, DCMD_PROC_THREADCTL, &control, sizeof(control), nullptr) != EOK)
    {
        return {};
    }
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-array-to-pointer-decay): C string from procfs.
    return std::string{name->name_buf, ::strnlen(name->name_buf, static_cast<std::size_t>(name->name_buf_len))};
}

}  // namespace

CpuSampler::CpuSampler(const std::int32_t module_tid)
    : module_tid_{module_tid}, own_pid_{static_cast<std::int32_t>(::getpid())}
{
    DIR* const proc = ::opendir("/proc");
    if (proc == nullptr)
    {
        return;
    }
    while (const dirent* const entry = ::readdir(proc))
    {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-array-to-pointer-decay): C string from readdir.
        const auto pid = static_cast<std::int32_t>(std::strtol(entry->d_name, nullptr, 10));
        if ((pid > 0) && (ProcessName(pid) == "io-sock"))
        {
            io_sock_pid_ = pid;
            break;
        }
    }
    static_cast<void>(::closedir(proc));
}

bool CpuSampler::Supported() const noexcept
{
    const auto snapshot = Sample();
    bool idle{false};
    bool io_sock{false};
    for (const auto& [key, thread] : snapshot)
    {
        idle = idle || (thread.group == "idle");
        io_sock = io_sock || (key.first == io_sock_pid_);
    }
    return idle && io_sock;
}

CpuSnapshot CpuSampler::Sample() const
{
    CpuSnapshot snapshot{};
    SampleProcess(kProcntoPid, "idle", snapshot);
    if (io_sock_pid_ > 0)
    {
        SampleProcess(io_sock_pid_, "io-sock", snapshot);
    }
    SampleProcess(own_pid_, "app", snapshot);
    return snapshot;
}

std::uint64_t CpuSampler::CheckAccounting(const std::uint64_t busy_ns) const
{
    const std::pair<std::int32_t, std::int32_t> self{own_pid_, static_cast<std::int32_t>(::pthread_self())};
    const auto before = Sample();
    const auto end = std::chrono::steady_clock::now() + std::chrono::nanoseconds{busy_ns};
    while (std::chrono::steady_clock::now() < end)
    {
    }
    const auto after = Sample();
    const auto first = before.find(self);
    const auto last = after.find(self);
    if ((first == before.end()) || (last == after.end()))
    {
        return 0U;
    }
    return last->second.cpu_ns - first->second.cpu_ns;
}

void CpuSampler::SampleProcess(const std::int32_t pid, const std::string& group, CpuSnapshot& snapshot) const
{
    const ProcFile file{pid};
    if (file.Get() < 0)
    {
        return;
    }
    procfs_status status{};
    status.tid = 1;
    // DCMD_PROC_TIDSTATUS returns the first thread with an ID of at least status.tid.
    while (::devctl(file.Get(), DCMD_PROC_TIDSTATUS, &status, sizeof(status), nullptr) == EOK)
    {
        const auto tid = static_cast<std::int32_t>(status.tid);
        status.tid = tid + 1;
        const std::pair<std::int32_t, std::int32_t> key{pid, tid};
        auto known = thread_names_.find(key);
        if (known == thread_names_.end())
        {
            known = thread_names_.emplace(key, ThreadName(file.Get(), tid)).first;
        }
        ThreadCpu thread{group, known->second, tid, status.sutime};
        // procnto: the idle threads have priority 0; the others serve kernel calls and process manager messages.
        if ((pid == kProcntoPid) && (status.priority != 0U))
        {
            thread.group = "procnto";
        }
        if ((pid == io_sock_pid_) &&
            ((module_tid_ > 0) ? (tid == module_tid_) : (std::string_view{thread.name} == kModuleThreadName)))
        {
            thread.group = "module";
        }
        snapshot[key] = std::move(thread);
    }
}

std::map<std::string, std::uint64_t> CpuPerGroup(const CpuSnapshot& start, const CpuSnapshot& end)
{
    std::map<std::string, std::uint64_t> groups{};
    for (const auto& [key, thread] : end)
    {
        const auto before = start.find(key);
        groups[thread.group] += thread.cpu_ns - ((before != start.end()) ? before->second.cpu_ns : 0U);
    }
    return groups;
}

std::size_t CpuCount(const CpuSnapshot& snapshot)
{
    std::size_t count{0U};
    for (const auto& entry : snapshot)
    {
        count += (entry.second.group == "idle") ? 1U : 0U;
    }
    return count;
}

}  // namespace score::someip::benchmark
