<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# SOME/IP Routing Module TX Benchmark

Measures the CPU time of the routing module's TX path inside io-sock for these module variants:

| Module | TX payload handling |
| --- | --- |
| `mods-someip-routing.so` | Production: attaches the LoLa sample to the mbuf chain (`MEXTADD`), released by the mbuf free callback |
| `mods-someip-routing-tx-copy.so` | Benchmark only: copies header and payload into one mbuf or cluster and releases the sample immediately |
| `mods-someip-routing-large-tx-window.so` | Zero-copy with a TX window of 255 samples instead of 3 |
| `mods-someip-routing-tx-copy-large-tx-window.so` | Copy with a TX window of 255 samples |

The variants are the production module built with the flags `benchmark_tx_copy_payload` and `tx_max_sample_count` of `//score/someip/flags`, set by a transition in [module_variant.bzl](module_variant.bzl).

The TX window is the number of LoLa samples the module holds while their datagrams are in flight.
Delayed TX mbuf reclamation can exhaust a window of 3 samples and stall forwarding, as observed with QEMU `vtnet`.
Compare CPU cost with the large-window variants; both pay the same lease bookkeeping.
LoLa supports at most 255 samples per subscription, so zero-copy can still stall on drivers whose TX reclaim policy keeps that many samples in flight.

`someip_tx_benchmark` offers a LoLa event, registers it with the routing module and subscribes a UDP destination.
It then publishes samples at a fixed rate and reads the CPU time per thread from QNX procfs (`DCMD_PROC_TIDSTATUS`) before and after each window.

| Group | Threads |
| --- | --- |
| `module` | The module's kernel thread `someip` in io-sock |
| `io-sock` | All other io-sock threads: network stack, driver interrupt thread, resource manager, LoLa message passing |
| `stack` | `module` + `io-sock` |
| `app` | The benchmark process |
| `procnto` | The procnto threads except the idle threads: process manager messages such as `mem_offset()` |
| `busy` | CPUs × window − idle time of procnto |

Each window prints one `TX_BENCH_RESULT {json}` line with the published samples, LoLa allocation failures, the packets counted on `--interface`, CPU ms, % of one CPU and µs CPU per published sample.
`TX_BENCH_INFO` reports an accounting check (200 ms busy wait versus the CPU time procfs accounted for it) and the io-sock threads.
Compare `stack` per sample between the variants: the zero-copy free callback runs in io-sock threads, not in the module thread.
Compare `busy` too: work that io-sock requests from procnto is not part of `stack`.

## QEMU

```sh
bazel test --config=qnx_x86_64 --config=someip //score/someip/benchmark:qnx_tx_benchmark_large_tx_window \
    --test_output=all --nocache_test_results \
    --test_env=TX_BENCH_REPEATS=3 --test_env=TX_BENCH_UDP_RECEIVER=1
```

`//score/someip/benchmark:qnx_tx_benchmark` runs the production-window variants.
Each variant boots its own VM, because the module cannot be unloaded.
The datagrams go to the QEMU user network gateway through `vtnet0`.
`TX_BENCH_REPEATS` (1 to 5) repeats all runs and logs the median and range per run, excluding windows whose interface packet count differs from the published samples by more than 1 %.
`TX_BENCH_UDP_RECEIVER=1` counts the received notifications on the host.
Results: `bazel-testlogs/score/someip/benchmark/qnx_tx_benchmark_<variant>_test/test.outputs/tx_benchmark_<label>.jsonl`.
Change the load in `RUNS` of [qnx_tx_benchmark_test.py](qnx_tx_benchmark_test.py).
QEMU timing is not representative; compare the variants with each other.

## QNX target

```sh
bazel build --config=qnx_arm64 --config=someip //score/someip/benchmark:tx_benchmark_archive
```

Copy `bazel-bin/score/someip/benchmark/tx_benchmark_archive.tar` to the target and unpack it, then as root:

```sh
ROOT=<unpack dir>/opt/someip_tx_benchmark
mount -T io-sock $ROOT/bin/mods-someip-routing.so       # or mods-someip-routing-tx-copy.so
LC_ALL=C $ROOT/bin/someip_tx_benchmark --label zero-copy \
    --destination <peer ip>:30510 --interface <interface> \
    --run 16:1000:10 --run 1400:1000:10 --run 1400:4000:10
```

- Restart io-sock or the target before loading the other variant.
- The destination needs no receiver, but it must be resolvable through ARP, otherwise the datagrams do not reach the driver.
- The module opens UDP port 30509; io-sock must be allowed to attach `someip_routing_module` and the LoLa endpoints (secpol).
- Stop other load on the target and repeat each variant a few times; differences below the spread between repetitions are not significant.
