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
"""Builds the routing module with benchmark flags, so production BUILD files need no variant targets."""

visibility("private")

_COPY_PAYLOAD = "//score/someip/flags:benchmark_tx_copy_payload"
_TX_MAX_SAMPLE_COUNT = "//score/someip/flags:tx_max_sample_count"

def _module_variant_transition_impl(settings, attr):
    return {
        _COPY_PAYLOAD: attr.copy_payload,
        _TX_MAX_SAMPLE_COUNT: attr.tx_max_sample_count or settings[_TX_MAX_SAMPLE_COUNT],
    }

_module_variant_transition = transition(
    implementation = _module_variant_transition_impl,
    inputs = [_TX_MAX_SAMPLE_COUNT],
    outputs = [
        _COPY_PAYLOAD,
        _TX_MAX_SAMPLE_COUNT,
    ],
)

def _module_variant_impl(ctx):
    module = ctx.attr.module[0][DefaultInfo].files.to_list()
    if len(module) != 1:
        fail("module must provide exactly one file, got {}".format(module))
    out = ctx.actions.declare_file(ctx.attr.out)
    ctx.actions.symlink(output = out, target_file = module[0])
    return [DefaultInfo(files = depset([out]))]

module_variant = rule(
    implementation = _module_variant_impl,
    doc = "The module built with the given benchmark flags, installed under the file name `out`.",
    attrs = {
        "copy_payload": attr.bool(doc = "Copy TX payloads instead of attaching LoLa samples."),
        "module": attr.label(cfg = _module_variant_transition, mandatory = True),
        "out": attr.string(mandatory = True),
        "tx_max_sample_count": attr.int(doc = "TX window in samples; 0 keeps the flag value."),
    },
)
