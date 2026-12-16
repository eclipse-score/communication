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

# Public cc and rust libraries under //score, without test, mock, fake, example and benchmark code.
sbom(
    name = "sbom_product",
    component_name = "score_communication",
    module_lockfiles = ["//:MODULE.bazel.lock"],
    tags = ["manual"],
    targets = [
        "//score/memory/shared/flock:exclusive_flock_mutex",
        "//score/memory/shared/flock:flock_mutex_and_lock",
        "//score/memory/shared/flock:shared_flock_mutex",
        "//score/memory/shared/typedshm/typedshm_wrapper:typedmemory",
        "//score/memory/shared:i_shared_memory_resource",
        "//score/memory/shared:lock_file",
        "//score/memory/shared:managed_memory_resource",
        "//score/memory/shared:map",
        "//score/memory/shared:memory_region_map",
        "//score/memory/shared:memory_resource_proxy",
        "//score/memory/shared:memory_resource_registry",
        "//score/memory/shared:new_delete_delegate_resource",
        "//score/memory/shared:offset_ptr",
        "//score/memory/shared:offset_ptr_bounds_check",
        "//score/memory/shared:offset_ref",
        "//score/memory/shared:pointer_arithmetic_util",
        "//score/memory/shared:polymorphic_offset_ptr_allocator",
        "//score/memory/shared:shared",
        "//score/memory/shared:string",
        "//score/memory/shared:vector",
        "//score/message_passing:message_passing",
        "//score/mw/com/rust/score_com_cpp_bridge:register_interface",
        "//score/mw/com/rust:score_com",
        "//score/mw/com:com",
        "//score/mw/service/backend/mw_com:multiple_instantiation_strategy",
        "//score/mw/service/backend/mw_com:single_instantiation_strategy",
        "//score/mw/service/utils/shared_optional_proxy_holder:shared_optional_proxy_holder",
        "//score/mw/service:factory",
        "//score/mw/service:find_service_strategy",
        "//score/mw/service:managed_service",
        "//score/mw/service:multi_instance_holder",
        "//score/mw/service:provided_services_container",
        "//score/mw/service:proxy_builder_base",
        "//score/mw/service:proxy_data",
        "//score/mw/service:proxy_future",
        "//score/mw/service:service",
        "//score/mw/service:single_instance_holder",
    ],
)
