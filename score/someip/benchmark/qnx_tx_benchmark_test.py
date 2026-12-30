# *******************************************************************************
# Copyright (c) 2026 Contributors to the Eclipse Foundation
#
# See the NOTICE file(s) distributed with this work for additional
# information regarding copyright ownership.
#
# This program and the accompanying materials are made available under the
# terms of the Apache License Version 2.0 which is available at
# https://www.apache.org/licenses/LICENSE-2.0
#
# SPDX-License-Identifier: Apache-2.0
# *******************************************************************************

"""CPU load of the io-sock routing module's TX path: zero-copy LoLa attachment versus payload copy.

Each test boots its own QEMU VM, because the module cannot be unloaded from io-sock.
The results are written to test.outputs/tx_benchmark_<label>.jsonl and logged as a table.
QEMU timing is not representative; compare the two variants with each other, not with a target.
"""

import json
import logging
import os
import socket
from collections import Counter, defaultdict
from contextlib import contextmanager, nullcontext
from statistics import median
from threading import Event, Thread

INSTALL_ROOT = "/opt/someip_tx_benchmark"
# The gateway of the QEMU user network; datagrams to it leave through the vtnet driver.
GATEWAY = "10.0.2.2"
DESTINATION_PORT = 30510
INTERFACE = "vtnet0"
# <payload>:<rate_hz>:<seconds>; the total run time must stay below the 180 s limit of target.execute().
RUNS = ("16:1000:5", "256:1000:5", "1400:500:5", "1400:1000:5", "1400:2000:5")

logger = logging.getLogger(__name__)


def _parse(text, prefix):
    return [json.loads(line[len(prefix) :]) for line in text.splitlines() if line.startswith(prefix)]


@contextmanager
def _receive_notifications():
    counts = Counter()
    stopping = Event()
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as receiver:
        receiver.bind(("127.0.0.1", 0))
        receiver.settimeout(0.1)

        def receive():
            while True:
                try:
                    packet = receiver.recv(65535)
                except TimeoutError:
                    if stopping.is_set():
                        return
                    continue
                if len(packet) >= 16 and packet.startswith(b"\xb0\x00\x80\x01"):
                    counts[len(packet) - 16] += 1

        worker = Thread(target=receive)
        worker.start()
        try:
            yield receiver.getsockname()[1], counts
        finally:
            stopping.set()
            worker.join()


def _net_stack_us(result, idle_stack_ms_per_s):
    return (result["cpu_ms"]["stack"] - idle_stack_ms_per_s * result["window_s"]) * 1000.0 / result["published"]


def _net_us(result, baseline, group):
    idle_ms_per_s = baseline["cpu_ms"].get(group, 0.0) / baseline["window_s"]
    return (result["cpu_ms"].get(group, 0.0) - idle_ms_per_s * result["window_s"]) * 1000.0 / result["published"]


def _table(results):
    baseline = next((result for result in results if result["phase"] == "baseline"), None)
    idle_stack_ms_per_s = baseline["cpu_ms"]["stack"] / baseline["window_s"] if baseline else 0.0
    lines = [
        f"{'label':>14} {'payload':>7} {'rate':>5} {'sent':>6} {'if_pkts':>7} {'alloc_fail':>10} "
        f"{'module %':>8} {'io-sock %':>9} {'procnto %':>9} {'app %':>6} {'busy %':>6} "
        f"{'module us/ev':>12} {'stack us/ev':>11} {'stack net us/ev':>15}"
    ]
    for result in results:
        published = result["published"]
        net = _net_stack_us(result, idle_stack_ms_per_s) if published else 0.0
        lines.append(
            f"{result['label']:>14} {result['payload']:>7} {result['rate_hz']:>5} {published:>6} "
            f"{result['if_opackets']:>7} {result['allocate_failed']:>10} "
            f"{result['cpu_pct']['module']:>8.2f} {result['cpu_pct']['io-sock']:>9.2f} "
            f"{result['cpu_pct'].get('procnto', 0.0):>9.2f} "
            f"{result['cpu_pct']['app']:>6.2f} {result['cpu_pct']['busy']:>6.2f} "
            f"{result['us_per_event']['module']:>12.2f} {result['us_per_event']['stack']:>11.2f} {net:>15.2f}"
        )
    return "\n".join(lines)


def _spread(values, precision):
    return f"{median(values):.{precision}f} [{min(values):.{precision}f}, {max(values):.{precision}f}]"


def _repeat_summary(baseline, runs):
    idle_stack_ms_per_s = baseline["cpu_ms"]["stack"] / baseline["window_s"]
    samples = defaultdict(list)
    system_samples = defaultdict(list)
    rejected = defaultdict(int)
    for result in runs:
        key = (result["payload"], result["rate_hz"])
        values = samples[key]
        published = result["published"]
        if (
            abs(result["if_opackets"] - published) * 100 > published
            or result["allocate_failed"]
            or result["send_failed"]
            or result["if_oerrors"]
        ):
            rejected[key] += 1
            continue
        values.append(_net_stack_us(result, idle_stack_ms_per_s))
        system_samples[key].append((_net_us(result, baseline, "busy"), _net_us(result, baseline, "procnto")))

    lines = []
    for key, values in samples.items():
        payload, rate = key
        line = f"{payload:4} B @ {rate:4} Hz: cpu {_spread(values, 2) if values else 'no valid windows'} us"
        if system_samples[key]:
            busy, procnto = zip(*system_samples[key])
            line += f" (busy {median(busy):.1f}, procnto {median(procnto):.1f})"
        lines.append(f"{line} (n={len(values)}, rejected={rejected[key]})")
    return "\n".join(lines)


def _run_benchmark(target, module, label):
    repeats = int(os.environ.get("TX_BENCH_REPEATS", "1"))
    assert 1 <= repeats <= 5, "TX_BENCH_REPEATS must be between 1 and 5"
    exit_code, output = target.execute(f"mount -T io-sock {INSTALL_ROOT}/bin/{module}")
    assert exit_code == 0, output.decode(errors="replace")
    workloads = RUNS * repeats
    run_args = " ".join(f"--run {run}" for run in workloads)
    receive = os.environ.get("TX_BENCH_UDP_RECEIVER") == "1"
    with _receive_notifications() if receive else nullcontext((DESTINATION_PORT, None)) as (port, received):
        exit_code, output = target.execute(
            f"{INSTALL_ROOT}/bin/someip_tx_benchmark --label {label} --destination {GATEWAY}:{port} "
            f"--interface {INTERFACE} {run_args}"
        )
    text = output.decode(errors="replace")
    assert exit_code == 0, text
    if received is not None:
        logger.info("Host UDP notifications by payload size (includes warmup): %s", dict(sorted(received.items())))
        assert received, "the host receiver saw no SOME/IP notifications via the QEMU gateway"

    info = _parse(text, "TX_BENCH_INFO ")
    results = _parse(text, "TX_BENCH_RESULT ")
    outputs = os.environ.get("TEST_UNDECLARED_OUTPUTS_DIR")
    if outputs:
        with open(os.path.join(outputs, f"tx_benchmark_{label}.jsonl"), "w", encoding="utf-8") as file:
            for line in info + results:
                file.write(json.dumps(line) + "\n")
    logger.info("TX benchmark info: %s", json.dumps(info))
    logger.info("TX benchmark results (CPU %% of one CPU, us CPU per published sample):\n%s", _table(results))

    assert info and info[0]["cpu_supported"], "CPU time of io-sock not readable from procfs"
    assert any(thread["group"] == "module" for thread in info[0]["io_sock_threads"]), (
        "module thread not found in io-sock, pass --module-tid"
    )
    baselines = [result for result in results if result["phase"] == "baseline"]
    assert len(baselines) == 1 and baselines[0]["window_s"] > 0, text
    runs = [result for result in results if result["phase"] == "run"]
    assert [(result["payload"], result["rate_hz"]) for result in runs] == [
        tuple(map(int, run.split(":")[:2])) for run in workloads
    ], text
    assert all(result["published"] > 0 for result in runs), text
    if any(result["if_opackets"] * 100 < result["published"] * 99 for result in runs):
        _, diagnostic = target.execute(f"ifconfig {INTERFACE}; sysctl dev.vtnet.0; slog2info")
        logger.info("Guest diagnostics after interface TX shortfall:\n%s", diagnostic.decode(errors="replace"))
    if repeats > 1:
        logger.info(
            "Baseline-adjusted CPU per published sample (us), median [min, max] for io-sock, medians for system busy "
            "time and procnto; excludes send/interface errors and packet counts off by more than 1%%:\n%s",
            _repeat_summary(baselines[0], runs),
        )


def test_zero_copy(target_init):
    _run_benchmark(target_init, "mods-someip-routing.so", "zero-copy")


def test_copy(target_init):
    _run_benchmark(target_init, "mods-someip-routing-tx-copy.so", "copy")


def test_zero_copy_large_tx_window(target_init):
    _run_benchmark(target_init, "mods-someip-routing-large-tx-window.so", "zero-copy-255")


def test_copy_large_tx_window(target_init):
    _run_benchmark(target_init, "mods-someip-routing-tx-copy-large-tx-window.so", "copy-255")
