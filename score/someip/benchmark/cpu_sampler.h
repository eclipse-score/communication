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
#ifndef SCORE_SOMEIP_BENCHMARK_CPU_SAMPLER_H
#define SCORE_SOMEIP_BENCHMARK_CPU_SAMPLER_H

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>

namespace score::someip::benchmark
{

/// CPU time of one thread, accumulated since the thread started.
struct ThreadCpu
{
    std::string group;
    std::string name;
    std::int32_t tid{0};
    std::uint64_t cpu_ns{0U};
};

/// Key: pid and tid.
using CpuSnapshot = std::map<std::pair<std::int32_t, std::int32_t>, ThreadCpu>;

/// Reads the CPU time (system + user) of single threads from QNX procfs and groups them:
/// - "module": the routing module's kernel thread inside io-sock,
/// - "io-sock": all other io-sock threads (network stack, driver, resource manager),
/// - "idle": the idle threads of procnto, one per CPU,
/// - "procnto": the other procnto threads (kernel calls and process manager),
/// - "app": the calling process.
/// Reading io-sock needs access to /proc/<pid>/as of io-sock (root).
class CpuSampler
{
  public:
    /// module_tid: tid of the module thread in io-sock; 0 identifies it by its thread name.
    explicit CpuSampler(std::int32_t module_tid);

    /// False if io-sock or procnto cannot be read; Sample() then misses these groups.
    [[nodiscard]] bool Supported() const noexcept;

    [[nodiscard]] CpuSnapshot Sample() const;

    /// Busy-waits on the calling thread and returns the CPU time that procfs accounted for it.
    [[nodiscard]] std::uint64_t CheckAccounting(std::uint64_t busy_ns) const;

  private:
    void SampleProcess(std::int32_t pid, const std::string& group, CpuSnapshot& snapshot) const;

    std::int32_t module_tid_;
    std::int32_t own_pid_;
    std::int32_t io_sock_pid_{0};
    mutable std::map<std::pair<std::int32_t, std::int32_t>, std::string> thread_names_{};
};

/// CPU time per group between two snapshots; threads created in between count completely.
[[nodiscard]] std::map<std::string, std::uint64_t> CpuPerGroup(const CpuSnapshot& start, const CpuSnapshot& end);

/// Number of idle threads, which is the number of CPUs.
[[nodiscard]] std::size_t CpuCount(const CpuSnapshot& snapshot);

}  // namespace score::someip::benchmark

#endif  // SCORE_SOMEIP_BENCHMARK_CPU_SAMPLER_H
