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
#include "score/mw/com/impl/plumbing/skeleton_event_binding_factory_impl.h"

#include "score/mw/com/impl/bindings/lola/skeleton_event.h"
#include "score/mw/com/impl/plumbing/skeleton_service_element_binding_factory_impl.h"

#include <optional>

namespace score::mw::com::impl
{
auto SkeletonEventBindingFactoryImpl::Create(const InstanceIdentifier& identifier,
                                             SkeletonBinding& parent_binding,
                                             const std::string_view event_name,
                                             memory::DataTypeSizeInfo sample_type_size_info)
    -> std::unique_ptr<SkeletonEventBinding>
{
    const std::optional<FieldTagsStore> empty_field_tags_store{};
    return CreateSkeletonEventOrField<SkeletonEventBinding,
                                      lola::SkeletonEvent,
                                      detail::SomeIpSkeletonEventBinding,
                                      ServiceElementType::EVENT>(
        identifier, parent_binding, event_name, sample_type_size_info, empty_field_tags_store);
}
}  // namespace score::mw::com::impl
