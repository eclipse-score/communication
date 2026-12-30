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

"""Test-only generation from trusted ECU-model pickle fixtures."""

load("//score/mw/com/impl/bindings/someip/serialization/generators:generator.bzl", _someip_cpp_artifacts = "someip_cpp_artifacts")

visibility(["//score/mw/com/impl/bindings/someip/serialization/generators/test/..."])

def score_someip_cpp_test_artifacts_gen(name, model, testonly = False, **kwargs):
    """Generate artifacts from a trusted pickle for internal test-only targets."""
    if not testonly:
        fail("score_someip_cpp_test_artifacts_gen requires testonly = True")
    _someip_cpp_artifacts(
        name = name,
        model = model,
        testonly = True,
        visibility = kwargs.pop("visibility", ["//visibility:private"]),
        **kwargs
    )
