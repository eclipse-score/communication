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
#include "score/mw/com/impl/plumbing/skeleton_binding_factory_impl.h"

#include "score/mw/com/impl/bindings/lola/partial_restart_path_builder.h"
#include "score/mw/com/impl/bindings/lola/shm_path_builder.h"
#include "score/mw/com/impl/bindings/lola/skeleton.h"
#if defined(SCORE_MW_COM_SOMEIP_BINDING_ENABLED)
#include "score/mw/com/impl/bindings/someip/skeleton.h"
#endif

#include "score/filesystem/filesystem.h"

#include <score/assert.hpp>
#include <score/blank.hpp>
#include <score/overload.hpp>

#include <memory>
#include <utility>
#include <variant>

namespace score::mw::com::impl
{

namespace
{

const LolaServiceTypeDeployment& GetLolaServiceTypeDeploymentFromInstanceIdentifier(
    const InstanceIdentifier& identifier) noexcept
{
    const auto& service_type_depl_info = InstanceIdentifierView{identifier}.GetServiceTypeDeployment();
    const auto* lola_service_type_deployment =
        std::get_if<LolaServiceTypeDeployment>(&service_type_depl_info.binding_info_);
    SCORE_LANGUAGE_FUTURECPP_ASSERT_PRD_MESSAGE(lola_service_type_deployment != nullptr,
                                                "GetLolaServiceTypeDeploymentFromInstanceIdentifier: failed to get "
                                                "LolaServiceTypeDeployment from binding_info_ variant.");
    return *lola_service_type_deployment;
}

}  // namespace

auto SkeletonBindingFactoryImpl::Create(const InstanceIdentifier& identifier) noexcept
    -> std::unique_ptr<SkeletonBinding>
{
    const InstanceIdentifierView identifier_view{identifier};

    auto visitor = score::cpp::overload(
        [&identifier](
            const LolaServiceInstanceDeployment& lola_service_instance_deployment) -> std::unique_ptr<SkeletonBinding> {
            score::filesystem::Filesystem filesystem = filesystem::FilesystemFactory{}.CreateInstance();
            auto shm_path_builder = std::make_unique<lola::ShmPathBuilder>(
                GetLolaServiceTypeDeploymentFromInstanceIdentifier(identifier).service_id_,
                lola_service_instance_deployment.inter_vm_support_);
            auto partial_restart_path_builder = std::make_unique<lola::PartialRestartPathBuilder>(
                GetLolaServiceTypeDeploymentFromInstanceIdentifier(identifier).service_id_);
            return lola::Skeleton::Create(
                identifier, filesystem, std::move(shm_path_builder), std::move(partial_restart_path_builder));
        },
#if defined(SCORE_MW_COM_SOMEIP_BINDING_ENABLED)
        // coverity[autosar_cpp14_a7_1_7_violation]
        [&identifier](const SomeIpServiceInstanceDeployment&) noexcept -> std::unique_ptr<SkeletonBinding> {
            return someip::Skeleton::Create(identifier);
        },
#endif
        // coverity[autosar_cpp14_a7_1_7_violation]
        [](const score::cpp::blank&) noexcept -> std::unique_ptr<SkeletonBinding> {
            return nullptr;
        });
    const auto& service_instance_deployment = identifier_view.GetServiceInstanceDeployment();
    return std::visit(visitor, service_instance_deployment.bindingInfo_);
}

}  // namespace score::mw::com::impl
