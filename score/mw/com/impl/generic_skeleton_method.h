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
#ifndef SCORE_MW_COM_IMPL_GENERIC_SKELETON_METHOD_H_
#define SCORE_MW_COM_IMPL_GENERIC_SKELETON_METHOD_H_

#include "score/mw/com/impl/com_error.h"
#include "score/mw/com/impl/configuration/quality_type.h"
#include "score/mw/com/impl/methods/skeleton_method_base.h"
#include "score/mw/com/impl/methods/skeleton_method_binding.h"

namespace score::mw::com::impl
{

class SkeletonBase;

class GenericSkeletonMethod : public SkeletonMethodBase
{
  public:
    GenericSkeletonMethod(SkeletonBase& skeleton_base,
                          const std::string_view method_name,
                          std::unique_ptr<SkeletonMethodBinding> binding,
                          MethodType method_type);

    template <typename Callable>
    Result<void> RegisterHandler(Callable callable);

    template <typename CallableWithQuality>
    Result<void> RegisterHandlerWithQuality(CallableWithQuality callable);
};

template <typename Callable>
Result<void> GenericSkeletonMethod::RegisterHandler(Callable callable)
{
    return RegisterHandlerWithQuality(
        [cb = std::move(callable)](QualityType,
                                   std::optional<score::cpp::span<std::byte>> in_args,
                                   std::optional<score::cpp::span<std::byte>> ret) mutable {
            cb(in_args, ret);
        });
}

template <typename CallableWithQuality>
Result<void> GenericSkeletonMethod::RegisterHandlerWithQuality(CallableWithQuality callable)
{
    if (IsServiceOffered())
    {
        return MakeUnexpected(ComErrc::kRegisterHandlerNotAllowedWhileOffered);
    }

    return binding_->RegisterHandler(
        [cb = std::move(callable)](QualityType q,
                                   std::optional<score::cpp::span<std::byte>> in,
                                   std::optional<score::cpp::span<std::byte>> ret) mutable {
            cb(q, in, ret);
        });
}

}  // namespace score::mw::com::impl

#endif  // SCORE_MW_COM_IMPL_GENERIC_SKELETON_METHOD_H_
