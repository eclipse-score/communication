/********************************************************************************
 * Copyright (c) 2025 Contributors to the Eclipse Foundation
 *
 * See the NOTICE file(s) distributed with this work for additional
 * information regarding copyright ownership.
 *
 * This program and the accompanying materials are made available under the
 * terms of the Apache License Version 2.0 which is available at
 * https://www.apache.org/licenses/LICENSE-2.0
 *
 * SPDX-License-Identifier: Apache-2.0
 ********************************************************************************/
#ifndef SCORE_LIB_MEMORY_SHARED_USER_PERMISSION_H
#define SCORE_LIB_MEMORY_SHARED_USER_PERMISSION_H

#if !defined(__ANDROID__)
#include "score/os/acl.h"
#endif

#include <cstdint>
#include <sys/types.h>

#include <unordered_map>
#include <variant>
#include <vector>

namespace score::memory::shared::permission
{

struct WorldReadable
{
};
struct WorldWritable
{
};
#if defined(__ANDROID__)
// ACL is not supported on Android. The permission keys use a local enum with the same values as
// score::os::Acl::Permission.
enum class Permission : std::int32_t
{
    kExecute,
    kRead,
    kWrite,
};
#else
using Permission = score::os::Acl::Permission;
#endif
using UserPermissionsMap = std::unordered_map<Permission, std::vector<uid_t>>;
using UserPermissions = std::variant<UserPermissionsMap, WorldReadable, WorldWritable>;

}  // namespace score::memory::shared::permission

#endif  // SCORE_LIB_MEMORY_SHARED_USER_PERMISSION_H
