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
#include "score/mw/com/impl/plumbing/skeleton_field_binding_factory_impl.h"

#include "score/mw/com/impl/bindings/lola/skeleton_event.h"
#include "score/mw/com/impl/plumbing/skeleton_service_element_binding_factory_impl.h"

namespace score::mw::com::impl
{
auto SkeletonFieldBindingFactoryImpl::CreateEventBinding(const InstanceIdentifier& identifier,
                                                         SkeletonBinding& parent_binding,
                                                         const std::string_view field_name,
                                                         memory::DataTypeSizeInfo sample_type_size_info,
                                                         const FieldTagsStore field_tags_store)
    -> std::unique_ptr<SkeletonEventBinding>
{
    return CreateSkeletonEventOrField<SkeletonEventBinding,
                                      lola::SkeletonEvent,
                                      detail::SomeIpSkeletonEventBinding,
                                      ServiceElementType::FIELD>(
        identifier, parent_binding, field_name, sample_type_size_info, field_tags_store);
}
}  // namespace score::mw::com::impl
