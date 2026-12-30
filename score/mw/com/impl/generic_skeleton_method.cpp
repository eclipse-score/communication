/********************************************************************************
 * Copyright (c) 2026 Contributors to the Eclipse Foundation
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
#include "score/mw/com/impl/generic_skeleton_method.h"
#include "score/mw/com/impl/com_error.h"
#include "score/mw/com/impl/skeleton_base.h"

namespace score::mw::com::impl
{

GenericSkeletonMethod::GenericSkeletonMethod(SkeletonBase& skeleton_base,
                                             const std::string_view method_name,
                                             std::unique_ptr<SkeletonMethodBinding> binding,
                                             MethodType method_type)
    : SkeletonMethodBase(method_name, std::move(binding), method_type)
{
    SkeletonBaseView{skeleton_base}.RegisterMethod(method_name_, GetReferenceToMoveable());
}
}  // namespace score::mw::com::impl
