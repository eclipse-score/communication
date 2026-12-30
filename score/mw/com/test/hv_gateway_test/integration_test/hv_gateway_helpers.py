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

import time

SUCCESS_SENTINEL = "/tmp/hv_gateway_test_success"
SENTINEL_TIMEOUT_SECONDS = 60
SENTINEL_POLL_INTERVAL_SECONDS = 2

RESTART_TIMEOUT_SECONDS = 60
RESTART_POLL_INTERVAL_SECONDS = 2
MIN_SAMPLES_AFTER_RESTART = 3
RECEIVED_SAMPLE_MARKER = "Received sample value:"


def consumer_app(target, config, **kwargs):
    args = ["--service_instance_manifest", f"./etc/{config}"]
    return target.wrap_exec("bin/consumer_app", args, cwd="/opt/consumer_app", **kwargs)


def provider_app(target, config, **kwargs):
    args = ["--service_instance_manifest", f"./etc/{config}"]
    return target.wrap_exec("bin/provider_app", args, cwd="/opt/provider_app", **kwargs)


def consumer_gateway(target, config, gateway_config, **kwargs):
    args = [
        "--service-instance-manifest",
        f"./etc/{config}",
        "--gateway-config",
        f"./etc/{gateway_config}",
        "--mode",
        "receiver",
    ]
    return target.wrap_exec("bin/gateway_app", args, cwd="/opt/gateway_app", **kwargs)


def provider_gateway(target, config, gateway_config, **kwargs):
    args = [
        "--service-instance-manifest",
        f"./etc/{config}",
        "--gateway-config",
        f"./etc/{gateway_config}",
        "--mode",
        "sender",
    ]
    return target.wrap_exec("bin/gateway_app", args, cwd="/opt/gateway_app", **kwargs)


# Sentinel file used to detect that consumer app has received the samples successfully
def wait_for_sentinel(target, path, timeout_seconds, interval_seconds):
    """Poll (via SSH) until *path* exists on *target*, or raise on timeout."""
    deadline = time.monotonic() + timeout_seconds
    while time.monotonic() < deadline:
        rc, _ = target.execute(f"test -e {path}")
        if rc == 0:
            return
        time.sleep(interval_seconds)
    raise TimeoutError(f"Success sentinel {path!r} did not appear within {timeout_seconds}s")


def count_received_samples(consumer_process):
    return consumer_process.get_output().count(RECEIVED_SAMPLE_MARKER)


def wait_for_additional_samples(consumer_process, baseline_count, timeout_seconds, interval_seconds, restarted_process):
    """Poll consumer_app's captured stdout until new samples arrive past *baseline_count*."""
    deadline = time.monotonic() + timeout_seconds
    while time.monotonic() < deadline:
        if count_received_samples(consumer_process) >= baseline_count + MIN_SAMPLES_AFTER_RESTART:
            return
        time.sleep(interval_seconds)
    raise TimeoutError(
        f"consumer_app did not receive {MIN_SAMPLES_AFTER_RESTART} additional samples within "
        f"{timeout_seconds}s after {restarted_process} restart (baseline={baseline_count}, "
        f"last_seen={count_received_samples(consumer_process)})"
    )
