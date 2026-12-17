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

load(
    "@score_tooling//bazel/rules/rules_score:rules_score.bzl",
    "assumptions_of_use",
    "dependability_analysis",
    "failure_modes",
    "fault_trees",
    "safety_analysis",
)

filegroup(
    name = "fta_files",
    srcs = [
        "FTA_Allocator_AllocateFromWrongMemoryResource.puml",
        "FTA_Allocator_AllocatesAlreadyAllocatedMemory.puml",
        "FTA_Allocator_AllocatesMemoryOutsideObject.puml",
        "FTA_Allocator_AllocatesUnalignedMemory.puml",
        "FTA_Allocator_DeallocatesMemory.puml",
        "FTA_Allocator_FailsToAllocateAvailableMemory.puml",
        "FTA_CreateOpenShmObject_DoesNotHandleLockFileMechanismCorrectly.puml",
        "FTA_CreateOpenShmObject_ResourceNotCorrectlyRegistered.puml",
        "FTA_CreateOrOpenShmObject_ExecutesInitializerForExistingObject.puml",
        "FTA_CreateShmObject_InitializerNotExecuted.puml",
        "FTA_CreateShmObject_OverwritesExistingShmObject.puml",
        "FTA_CreateShmObject_RejectsValidRequest.puml",
        "FTA_CreateShmObject_WrongCreatorUid.puml",
        "FTA_CreateShmObject_WrongPath.puml",
        "FTA_CreateShmObject_WrongPermissions.puml",
        "FTA_DoPointerTargetAccess_MissingBoundscheck.puml",
        "FTA_OffsetPtr_AccessesWrongTarget.puml",
        "FTA_OffsetPtr_EnableBoundsCheckDoesNotEnable.puml",
        "FTA_OffsetPtr_EnableBoundsCheckReturnsWrongState.puml",
        "FTA_OffsetPtr_IsValid_ReturnsTrueForInvalidPointer.puml",
        "FTA_OffsetPtr_RejectsValidTarget.puml",
        "FTA_OpenShmObject_OfNotAllowedProvider.puml",
        "FTA_OpenShmObject_RejectsValidRequest.puml",
        "FTA_OpenShmObject_WrongAccessMode.puml",
        "FTA_OpenShmObject_WrongPath.puml",
        "FTA_RemoveShmObject_DoesNotUnlinkObject.puml",
        "FTA_RemoveShmObject_DoesNotUnregisterObject.puml",
        "FTA_RemoveShmObject_WrongPath.puml",
        "FTA_SharedMemoryResource_AllocatesAlreadyAllocatedMemory.puml",
        "FTA_SharedMemoryResource_AllocatesMemoryOutsideObject.puml",
        "FTA_SharedMemoryResource_AllocatesUnalignedMemory.puml",
        "FTA_SharedMemoryResource_DeallocatesMemory.puml",
        "FTA_SharedMemoryResource_FailsToAllocateAvailableMemory.puml",
        "FTA_SharedMemoryResource_ProvidesProxyOfOtherResource.puml",
        "FTA_SharedMemoryResource_ReportsWrongMemoryType.puml",
        "FTA_SharedMemoryResource_ReturnsWrongOwnerUid.puml",
        "FTA_SharedMemoryResource_ReturnsWrongPath.puml",
    ],
)

failure_modes(
    name = "memory_shared_failure_modes",
    srcs = ["failure_modes.trlc"],
    target_compatible_with = ["@platforms//os:linux"],
    deps = ["//score/memory/shared/dependability/architectural_design:software_architectural_design"],
)

fault_trees(
    name = "memory_shared_fault_trees",
    srcs = [":fta_files"],
    fta_package = "memory_shared_fta",
    target_compatible_with = ["@platforms//os:linux"],
    deps = [":memory_shared_failure_modes"],
)

assumptions_of_use(
    name = "memory_shared_aous",
    srcs = ["aou.trlc"],
    target_compatible_with = ["@platforms//os:linux"],
)

safety_analysis(
    name = "memory_shared_safety_analysis",
    assessments = ["assessments.trlc"],
    failure_modes = [":memory_shared_failure_modes"],
    fault_trees = ":memory_shared_fault_trees",
    maturity = "development",
    safety_measures = [
        ":memory_shared_aous",
        "//score/memory/shared/dependability/requirements:component_requirements",
    ],
    visibility = ["//score/memory/shared/dependability:__pkg__"],
)

dependability_analysis(
    name = "memory_shared_dependability_analysis",
    arch_design = "//score/memory/shared/dependability/architectural_design:software_architectural_design",
    safety_analysis = [":memory_shared_safety_analysis"],
    tags = ["manual"],
    visibility = ["//score/memory/shared/dependability:__pkg__"],
)
