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

load("//quality/integration_testing:integration_testing.bzl", "integration_test")

integration_test(
    name = "close_on_exec",
    srcs = ["test_close_on_exec.py"],
    filesystem = "//score/mw/com/test/close_on_exec:close-on-exec-test-pkg",
    # The test application relies on the Linux /proc/self/fd and /proc/self/exe entries.
    target_compatible_with = ["@platforms//os:linux"],
)
