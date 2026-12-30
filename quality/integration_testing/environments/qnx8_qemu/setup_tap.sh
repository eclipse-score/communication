#!/usr/bin/env bash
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
# Creates the host device tap0 for qemu_tap_config.json, owned by the current user. Uses sudo. Can run again.
set -euo pipefail

if ! ip link show tap0 >/dev/null 2>&1; then
    sudo ip tuntap add dev tap0 mode tap user "$(id -un)"
fi
# The gateway of qemu_tap_config.json. The guest address 10.0.2.15 is set in init_x86_64.build.
sudo ip addr replace 10.0.2.2/24 dev tap0
sudo ip link set tap0 up
