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

load("@score_sbom//:defs.bzl", "sbom")
load(":product_targets.bzl", "SBOM_EXPERIMENTAL_TARGETS", "SBOM_PRODUCT_TARGETS")

sbom(
    name = "sbom_product",
    component_name = "score_communication",
    module_lockfiles = ["//:MODULE.bazel.lock"],
    tags = ["manual"],
    targets = SBOM_PRODUCT_TARGETS,
)

sbom(
    name = "sbom_product_experimental",
    component_name = "score_communication",
    module_lockfiles = ["//:MODULE.bazel.lock"],
    tags = ["manual"],
    targets = SBOM_PRODUCT_TARGETS + SBOM_EXPERIMENTAL_TARGETS,
)
