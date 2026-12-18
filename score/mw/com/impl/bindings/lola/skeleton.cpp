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
#include "score/mw/com/impl/bindings/lola/skeleton.h"

#include "score/memory/shared/managed_memory_resource.h"
#include "score/mw/com/impl/bindings/lola/element_fq_id.h"
#include "score/mw/com/impl/bindings/lola/i_shm_path_builder.h"
#include "score/mw/com/impl/bindings/lola/messaging/i_message_passing_service.h"
#include "score/mw/com/impl/bindings/lola/methods/proxy_method_instance_identifier.h"
#include "score/mw/com/impl/bindings/lola/methods/type_erased_call_queue.h"
#include "score/mw/com/impl/bindings/lola/proxy_instance_identifier.h"
#include "score/mw/com/impl/bindings/lola/skeleton_event_properties.h"
#include "score/mw/com/impl/bindings/lola/skeleton_instance_identifier.h"
#include "score/mw/com/impl/bindings/lola/skeleton_method.h"
#include "score/mw/com/impl/bindings/lola/tracing/tracing_runtime.h"
#include "score/mw/com/impl/com_error.h"
#include "score/mw/com/impl/configuration/lola_method_id.h"
#include "score/mw/com/impl/configuration/lola_service_instance_deployment.h"
#include "score/mw/com/impl/configuration/lola_service_type_deployment.h"
#include "score/mw/com/impl/configuration/quality_type.h"
#include "score/mw/com/impl/runtime.h"
#include "score/result/result.h"

#include "score/memory/shared/flock/flock_mutex_and_lock.h"
#include "score/memory/shared/shared_memory_factory.h"
#include "score/mw/log/logging.h"
#include "score/os/stat.h"

#include <score/assert.hpp>
#include <score/span.hpp>
#include <sys/types.h>

#include <algorithm>
#include <cstddef>
#include <exception>
#include <mutex>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

namespace score::mw::com::impl::lola
{

namespace
{

const LolaServiceTypeDeployment& GetLolaServiceTypeDeployment(const InstanceIdentifier& identifier)
{
    const auto& service_type_depl_info = InstanceIdentifierView{identifier}.GetServiceTypeDeployment();
    const auto* lola_service_type_deployment_ptr =
        std::get_if<LolaServiceTypeDeployment>(&service_type_depl_info.binding_info_);
    if (lola_service_type_deployment_ptr == nullptr)
    {
        score::mw::log::LogError("lola") << "GetLolaServiceTypeDeployment: Wrong Binding! ServiceTypeDeployment "
                                            "doesn't contain a LoLa deployment!";
        std::terminate();
    }
    return *lola_service_type_deployment_ptr;
}

const LolaServiceInstanceDeployment& GetLolaServiceInstanceDeployment(const InstanceIdentifier& identifier)
{
    const auto& instance_depl_info = InstanceIdentifierView{identifier}.GetServiceInstanceDeployment();
    const auto* lola_service_instance_deployment_ptr =
        std::get_if<LolaServiceInstanceDeployment>(&instance_depl_info.bindingInfo_);
    if (lola_service_instance_deployment_ptr == nullptr)
    {
        score::mw::log::LogError("lola")
            << "GetLolaServiceInstanceDeployment: Wrong Binding! ServiceInstanceDeployment "
               "doesn't contain a LoLa deployment!";
        std::terminate();
    }
    return *lola_service_instance_deployment_ptr;
}

bool CreatePartialRestartDirectory(const score::filesystem::Filesystem& filesystem,
                                   const IPartialRestartPathBuilder& partial_restart_path_builder)
{
    const auto partial_restart_dir_path = partial_restart_path_builder.GetLolaPartialRestartDirectoryPath();

    constexpr auto permissions =
        os::Stat::Mode::kReadWriteExecUser | os::Stat::Mode::kReadWriteExecGroup | os::Stat::Mode::kReadWriteExecOthers;
    const auto create_dir_result = filesystem.utils->CreateDirectories(partial_restart_dir_path, permissions);
    if (!create_dir_result.has_value())
    {
        score::mw::log::LogError("lola") << create_dir_result.error().Message()
                                         << ":CreateDirectories failed:" << create_dir_result.error().UserMessage();
        return false;
    }
    return true;
}

std::optional<memory::shared::LockFile> CreateOrOpenServiceInstanceExistenceMarkerFile(
    const LolaServiceInstanceId::InstanceId lola_instance_id,
    const IPartialRestartPathBuilder& partial_restart_path_builder)
{
    auto service_instance_existence_marker_file_path =
        partial_restart_path_builder.GetServiceInstanceExistenceMarkerFilePath(lola_instance_id);

    // The instance existence marker file can be opened in the case that another skeleton of the same service
    // currently exists or that a skeleton of the same service previously crashed. We cannot determine which is true
    // until we try to flock the file. Therefore, we do not take ownership on construction and take ownership later
    // if we can exclusively flock the file.
    bool take_ownership{false};
    return memory::shared::LockFile::CreateOrOpen(std::move(service_instance_existence_marker_file_path),
                                                  take_ownership);
}

std::optional<memory::shared::LockFile> CreateOrOpenServiceInstanceUsageMarkerFile(
    const LolaServiceInstanceId::InstanceId lola_instance_id,
    const IPartialRestartPathBuilder& partial_restart_path_builder)
{
    auto service_instance_usage_marker_file_path =
        partial_restart_path_builder.GetServiceInstanceUsageMarkerFilePath(lola_instance_id);

    // The instance usage marker file should be created if the skeleton is starting up for the very first time and
    // opened in all other cases.
    // Initially, when creating/opening the usage marker file, we do not take ownership of it!
    // Because we don't want to have automatic file-system unlinking in place, when we destroy/stop-offer the
    // skeleton instance! We decide, whether to unlink the file or not, in the PrepareStopOffer() method of the
    // Skeleton, based on whether there are still active proxies connected to the skeleton instance or not.
    constexpr bool take_ownership{false};
    return memory::shared::LockFile::CreateOrOpen(service_instance_usage_marker_file_path, take_ownership);
}

template <typename T>
T& DereferenceWithNullCheck(std::unique_ptr<T>& ptr)
{
    SCORE_LANGUAGE_FUTURECPP_PRECONDITION_PRD_MESSAGE(ptr != nullptr, "Cannot dereference pointer as it is Null");
    return *ptr;
}

}  // namespace

Skeleton::ShmReuseStrategy Skeleton::DetermineShmReuseStrategy(
    const bool previous_shm_region_unused_by_proxies) const noexcept
{
    // In case of inter-VM forwarded services, always open existing SHM created by the gateway on the other VM
    if (lola_service_instance_deployment_.inter_vm_support_ && lola_service_instance_deployment_.inter_vm_forwarded_)
    {
        return ShmReuseStrategy::kOpenGatewayForwardedShm;
    }

    // If we can exclusively lock the usage marker file, the previous SHM region is not being used by proxies.
    // This means either:
    // (1) Previous skeleton stopped cleanly with no proxies, or
    // (2) Previous skeleton crashed
    // In both cases, we recreate the SHM to ensure a clean state.
    // Exception: inter-VM SHM may still be used by proxies on another VM, which can't lock our usage marker file. So
    // an existing inter-VM SHM region is reused and only created if there is none.
    if (previous_shm_region_unused_by_proxies)
    {
        if (CreatesInterVmShm())
        {
            return ShmReuseStrategy::kReuseOrCreateInterVmShm;
        }
        return ShmReuseStrategy::kRecreateShm;
    }

    // If we cannot lock the usage marker file, proxies are still using the previous SHM region.
    // This means the previous skeleton crashed while proxies were subscribed, so we reuse the existing SHM.
    return ShmReuseStrategy::kReuseExistingShm;
}

Skeleton::ShmRemovalStrategy Skeleton::DetermineShmRemovalStrategy(
    const bool can_exclusively_lock_usage_file) const noexcept
{
    // If we cannot lock the usage marker file that means that the proxies are still subscribed and using the SHM
    if (!can_exclusively_lock_usage_file)
    {
        return ShmRemovalStrategy::kRemoveNeitherShmNorMarkerFile;
    }

    // Gateway-forwarded services don't own the SHM (it's on the other VM), so only remove the marker file.
    // Inter-VM SHM may still be used by proxies on another VM, which can't lock our usage marker file, so it is kept.
    if (IsGatewayForwardedSkeleton() || CreatesInterVmShm())
    {
        return ShmRemovalStrategy::kRemoveMarkerFileOnly;
    }

    // Regular skeleton: we own the SHM, so remove both SHM and marker file
    return ShmRemovalStrategy::kRemoveShmAndMarkerFile;
}

// Suppress "AUTOSAR C++14 A15-5-3" rule findings. This rule states: "The std::terminate() function shall not be
// called implicitly". std::terminate() is implicitly called from 'service_instance_existence_marker_file.value()'
// in case the 'service_instance_existence_marker_file' doesn't have value but as we check before with 'has_value()'
// so no way for throwing std::bad_optional_access which leds to std::terminate().
// coverity[autosar_cpp14_a15_5_3_violation : FALSE]
std::unique_ptr<Skeleton> Skeleton::Create(const InstanceIdentifier& identifier,
                                           score::filesystem::Filesystem filesystem,
                                           std::unique_ptr<IShmPathBuilder> shm_path_builder,
                                           std::unique_ptr<IPartialRestartPathBuilder> partial_restart_path_builder)
{
    SCORE_LANGUAGE_FUTURECPP_PRECONDITION_PRD_MESSAGE(partial_restart_path_builder != nullptr,
                                                      "Skeleton::Create: partial restart path builder pointer is Null");
    const auto partial_restart_dir_creation_result =
        CreatePartialRestartDirectory(filesystem, *partial_restart_path_builder);
    if (!partial_restart_dir_creation_result)
    {
        score::mw::log::LogError("lola") << "Could not create partial restart directory.";
        return nullptr;
    }
    const auto& lola_service_instance_deployment = GetLolaServiceInstanceDeployment(identifier);
    const auto lola_instance_id = lola_service_instance_deployment.instance_id_.value().GetId();
    auto service_instance_existence_marker_file =
        CreateOrOpenServiceInstanceExistenceMarkerFile(lola_instance_id, *partial_restart_path_builder);

    if (!service_instance_existence_marker_file.has_value())
    {
        score::mw::log::LogError("lola") << "Could not create or open service instance existence marker file.";
        return nullptr;
    }
    auto service_instance_existence_mutex_and_lock =
        std::make_unique<memory::shared::FlockMutexAndLock<memory::shared::ExclusiveFlockMutex>>(
            *service_instance_existence_marker_file);
    if (!service_instance_existence_mutex_and_lock->TryLock())
    {
        score::mw::log::LogError("lola")
            << "Flock try_lock failed: Another Skeleton could have already flocked the marker file and is "
               "actively offering the same service instance.";
        return nullptr;
    }
    const auto& lola_service_type_deployment = GetLolaServiceTypeDeployment(identifier);
    // Since we were able to flock the existence marker file, it means that either we created it or the skeleton
    // that created it previously crashed. Either way, we take ownership of the LockFile so that it's destroyed when
    // this Skeleton is destroyed.
    service_instance_existence_marker_file.value().TakeOwnership();
    return std::make_unique<lola::Skeleton>(identifier,
                                            lola_service_instance_deployment,
                                            lola_service_type_deployment,
                                            std::move(filesystem),
                                            std::move(shm_path_builder),
                                            std::move(partial_restart_path_builder),
                                            std::move(service_instance_existence_marker_file),
                                            std::move(service_instance_existence_mutex_and_lock));
}

Skeleton::Skeleton(InstanceIdentifier identifier,
                   const LolaServiceInstanceDeployment& lola_service_instance_deployment,
                   const LolaServiceTypeDeployment& lola_service_type_deployment,
                   score::filesystem::Filesystem filesystem,
                   std::unique_ptr<IShmPathBuilder> shm_path_builder,
                   std::unique_ptr<IPartialRestartPathBuilder> partial_restart_path_builder,
                   std::optional<memory::shared::LockFile> service_instance_existence_marker_file,
                   std::unique_ptr<memory::shared::FlockMutexAndLock<memory::shared::ExclusiveFlockMutex>>
                       service_instance_existence_flock_mutex_and_lock)
    : SkeletonBinding{},
      identifier_{std::move(identifier)},
      quality_type_{InstanceIdentifierView{identifier_}.GetServiceInstanceDeployment().asilLevel_},
      lola_instance_id_{lola_service_instance_deployment.instance_id_.value().GetId()},
      lola_service_id_{lola_service_type_deployment.service_id_},
      lola_service_instance_deployment_{lola_service_instance_deployment},
      shm_path_builder_{std::move(shm_path_builder)},
      memory_manager_{GetInstanceQualityType(),
                      DereferenceWithNullCheck(shm_path_builder_),
                      lola_service_instance_deployment,
                      lola_service_type_deployment,
                      lola_instance_id_,
                      lola_service_id_},
      partial_restart_path_builder_{std::move(partial_restart_path_builder)},
      service_instance_existence_marker_file_{std::move(service_instance_existence_marker_file)},
      service_instance_usage_marker_file_{},
      service_instance_existence_flock_mutex_and_lock_{std::move(service_instance_existence_flock_mutex_and_lock)},
      on_service_methods_subscribed_mutex_{},
      method_resources_{},
      skeleton_methods_{},
      method_subscription_registration_guard_qm_{},
      method_subscription_registration_guard_asil_b_{},
      was_old_shm_region_reopened_{false},
      use_gateway_forwarded_shm_{false},
      filesystem_{std::move(filesystem)},
      prepare_offer_called_{false},
      prepare_stop_offer_called_{false},
      method_call_handler_scope_{},
      on_service_method_subscribed_handler_scope_{}
{
    SCORE_LANGUAGE_FUTURECPP_PRECONDITION_PRD_MESSAGE(shm_path_builder_ != nullptr,
                                                      "Shared memory path builder pointer is Null");
}

auto Skeleton::PrepareOffer(SkeletonEventBindings& events,
                            SkeletonFieldBindings& fields,
                            std::optional<RegisterShmObjectTraceCallback> register_shm_object_trace_callback)
    -> Result<void>
{
    SCORE_LANGUAGE_FUTURECPP_PRECONDITION_PRD_MESSAGE(
        partial_restart_path_builder_ != nullptr,
        "Skeleton::PrepareOffer: partial restart path builder pointer is Null");
    service_instance_usage_marker_file_ =
        CreateOrOpenServiceInstanceUsageMarkerFile(lola_instance_id_, *partial_restart_path_builder_);
    if (!service_instance_usage_marker_file_.has_value())
    {
        score::mw::log::LogError("lola") << "Could not create or open service instance usage marker file.";
        /// \todo Use logical error code
        return MakeUnexpected(ComErrc::kBindingFailure);
    }

    memory::shared::ExclusiveFlockMutex service_instance_usage_mutex{*service_instance_usage_marker_file_};
    std::unique_lock<memory::shared::ExclusiveFlockMutex> service_instance_usage_lock{service_instance_usage_mutex,
                                                                                      std::defer_lock};
    const bool previous_shm_region_unused_by_proxies = service_instance_usage_lock.try_lock();
    const auto strategy = DetermineShmReuseStrategy(previous_shm_region_unused_by_proxies);

    Result<void> shm_setup_result{};
    switch (strategy)
    {
        case ShmReuseStrategy::kOpenGatewayForwardedShm:
        {
            score::mw::log::LogDebug("lola") << "Using SHM of Skeleton (S:" << lola_service_id_
                                             << "I:" << lola_instance_id_ << ") for gateway-forwarded service";
            // It is important to update was_old_shm_region_reopened_ BEFORE
            // calling memory_manager_.OpenExistingSharedMemory, because it relies on this member being set correctly.
            was_old_shm_region_reopened_ = false;
            use_gateway_forwarded_shm_ = true;
            shm_setup_result = memory_manager_.OpenExistingSharedMemory(std::move(register_shm_object_trace_callback));
            if (!shm_setup_result.has_value())
            {
                score::mw::log::LogError("lola")
                    << "Could not open existing shared memory region for gateway-forwarded service.";
                return MakeUnexpected(ComErrc::kBindingFailure,
                                      "Could not open existing shared memory region for gateway-forwarded service.");
            }
            break;
        }

        case ShmReuseStrategy::kRecreateShm:
            score::mw::log::LogDebug("lola")
                << "Recreating SHM of Skeleton (S:" << lola_service_id_ << "I:" << lola_instance_id_ << ")";
            // It is important to update was_old_shm_region_reopened_ BEFORE
            // calling memory_manager_.CreateSharedMemory, because it relies on this member being set correctly.
            was_old_shm_region_reopened_ = false;
            use_gateway_forwarded_shm_ = false;
            memory_manager_.RemoveStaleSharedMemoryArtefacts();
            shm_setup_result =
                memory_manager_.CreateSharedMemory(events, fields, std::move(register_shm_object_trace_callback));
            if (!(shm_setup_result.has_value()))
            {
                score::mw::log::LogError("lola") << "Could not create shared memory region for Skeleton.";
            }
            break;

        case ShmReuseStrategy::kReuseExistingShm:
            score::mw::log::LogDebug("lola")
                << "Reusing SHM of Skeleton (S:" << lola_service_id_ << "I:" << lola_instance_id_ << ")";
            // It is important to update was_old_shm_region_reopened_ BEFORE
            // calling memory_manager_.OpenExistingSharedMemory, because it relies on this member being set correctly.
            was_old_shm_region_reopened_ = true;
            use_gateway_forwarded_shm_ = false;
            shm_setup_result = memory_manager_.OpenExistingSharedMemory(std::move(register_shm_object_trace_callback));
            if (!shm_setup_result.has_value())
            {
                score::mw::log::LogError("lola") << "Could not open existing shared memory region for Skeleton.";
            }
            else
            {
                memory_manager_.CleanupSharedMemoryAfterCrash();
            }
            break;

        case ShmReuseStrategy::kReuseOrCreateInterVmShm:
            use_gateway_forwarded_shm_ = false;
            // The register_shm_object_trace_callback is only handed over to CreateSharedMemory: An opened inter-VM SHM
            // object is never reported as being in typed memory, so OpenExistingSharedMemory wouldn't call it anyway.
            shm_setup_result = memory_manager_.OpenExistingSharedMemory(std::nullopt);
            if (shm_setup_result.has_value())
            {
                score::mw::log::LogDebug("lola")
                    << "Reusing inter-VM SHM of Skeleton (S:" << lola_service_id_ << "I:" << lola_instance_id_ << ")";
                was_old_shm_region_reopened_ = true;
                memory_manager_.CleanupSharedMemoryAfterCrash();
                break;
            }
            score::mw::log::LogDebug("lola") << "No inter-VM SHM of Skeleton (S:" << lola_service_id_
                                             << "I:" << lola_instance_id_ << ") to reuse, creating it";
            was_old_shm_region_reopened_ = false;
            // Releases (and unlinks) SHM objects of an incomplete region, which might have been opened above.
            memory_manager_.RemoveSharedMemory();
            memory_manager_.RemoveStaleSharedMemoryArtefacts();
            shm_setup_result =
                memory_manager_.CreateSharedMemory(events, fields, std::move(register_shm_object_trace_callback));
            if (!(shm_setup_result.has_value()))
            {
                score::mw::log::LogError("lola") << "Could not create inter-VM shared memory region for Skeleton.";
            }
            break;

        // LCOV_EXCL_START (DetermineShmReuseStrategy always returns a valid strategy; kUnknownStrategy is unreachable)
        case ShmReuseStrategy::kUnknownStrategy:
        default:
            // Reachable in principle, but must not be reached in production: A kUnknownStrategy is never returned by
            // DetermineShmReuseStrategy in production.
            SCORE_LANGUAGE_FUTURECPP_UNREACHABLE_MESSAGE("Unknown SHM reuse strategy.");
            break;
            // LCOV_EXCL_STOP
    }

    if (!shm_setup_result.has_value())
    {
        return shm_setup_result;
    }

    // If there are no registered SkeletonMethods, then we don't need to register a method subscribed handler and
    // can therefore exit early.
    if (skeleton_methods_.empty())
    {
        return {};
    }

    auto& lola_runtime = GetBindingRuntime<lola::IRuntime>(BindingType::kLoLa);
    auto& lola_message_passing = lola_runtime.GetLolaMessaging();
    const SkeletonInstanceIdentifier skeleton_instance_identifier{lola_service_id_, lola_instance_id_};

    // Once StopOfferService is called these scopes are expired, thus we need to reinitialize them here
    on_service_method_subscribed_handler_scope_ = score::safecpp::Scope<>();
    method_call_handler_scope_ = score::safecpp::Scope<>();

    // Register subscribe and unsubscribe handlers for QM proxies. Always required when methods are present.
    auto qm_handlers_result =
        RegisterMethodHandlers(QualityType::kASIL_QM, skeleton_instance_identifier, lola_message_passing);
    if (!qm_handlers_result.has_value())
    {
        return MakeUnexpected<void>(qm_handlers_result.error());
    }

    if (quality_type_ == QualityType::kASIL_B)
    {
        auto asil_b_handlers_result =
            RegisterMethodHandlers(QualityType::kASIL_B, skeleton_instance_identifier, lola_message_passing);
        if (!asil_b_handlers_result.has_value())
        {
            return MakeUnexpected<void>(asil_b_handlers_result.error());
        }
        auto asil_b_handlers = std::move(asil_b_handlers_result).value();
        std::ignore = method_subscription_registration_guard_asil_b_.emplace(std::move(asil_b_handlers.first));
        std::ignore = method_unsubscription_registration_guard_asil_b_.emplace(std::move(asil_b_handlers.second));
    }

    auto qm_handlers = std::move(qm_handlers_result).value();
    std::ignore = method_subscription_registration_guard_qm_.emplace(std::move(qm_handlers.first));
    std::ignore = method_unsubscription_registration_guard_qm_.emplace(std::move(qm_handlers.second));
    prepare_offer_called_ = true;

    return {};
}

auto Skeleton::PrepareStopOffer(std::optional<UnregisterShmObjectTraceCallback> unregister_shm_object_callback) -> void
{
    prepare_stop_offer_called_ = true;

    if (unregister_shm_object_callback.has_value())
    {
        // Suppress "AUTOSAR C++14 A15-4-2" rule finding. This rule states: "I a function is declared to be
        // , (true) or (<true condition>), then it shall not exit with an exception"
        // we can't add  to score::cpp::callback signature.
        // coverity[autosar_cpp14_a15_4_2_violation]
        unregister_shm_object_callback.value()(
            tracing::TracingRuntime::kDummyElementNameForShmRegisterCallback,
            // Suppress "AUTOSAR C++14 A4-5-1" rule findings. This rule states: "Expressions with type enum or enum
            // class shall not be used as operands to built-in and overloaded operators other than the subscript
            // operator [ ], the assignment operator =, the equality operators == and ! =, the unary & operator, and
            // the relational operators <,
            // <=, >, >=.". The enum is not an operand, it is a function parameter.
            // coverity[autosar_cpp14_a4_5_1_violation : FALSE]
            tracing::TracingRuntime::kDummyElementTypeForShmRegisterCallback);
    }

    // Normally already done by SkeletonBase::StopOfferService() before events and fields are torn down; repeating it
    // is harmless. A failed OfferService() only gets here after its events and fields were torn down.
    StopMethodHandling();

    // Destroy our pointers to all opened shared memory regions. We can call this without locking a mutex since
    // OnServiceMethodsSubscribed (in which method_resources_ is also modified) cannot be called after its scope
    // (on_service_method_subscribed_handler_scope_) is expired in StopMethodHandling().
    method_resources_.Clear();

    memory::shared::ExclusiveFlockMutex service_instance_usage_mutex{*service_instance_usage_marker_file_};
    std::unique_lock<memory::shared::ExclusiveFlockMutex> service_instance_usage_lock{service_instance_usage_mutex,
                                                                                      std::defer_lock};
    const bool can_exclusively_lock_usage_file = service_instance_usage_lock.try_lock();
    const auto strategy = DetermineShmRemovalStrategy(can_exclusively_lock_usage_file);
    switch (strategy)
    {
        case ShmRemovalStrategy::kRemoveNeitherShmNorMarkerFile:
            score::mw::log::LogInfo("lola")
                << "Skeleton::PrepareStopOffer(): Could not exclusively lock service instance usage "
                   "marker file indicating that some proxies are still subscribed. Will not remove shared memory.";
            return;

        case ShmRemovalStrategy::kRemoveMarkerFileOnly:
            score::mw::log::LogDebug("lola")
                << "Skeleton::PrepareStopOffer(): Gateway-forwarded or inter-VM service - removing marker file only (S:"
                << lola_service_id_ << " I:" << lola_instance_id_ << ")";
            service_instance_usage_marker_file_.value().TakeOwnership();
            service_instance_usage_lock.unlock();
            service_instance_usage_marker_file_.reset();
            break;

        case ShmRemovalStrategy::kRemoveShmAndMarkerFile:
            score::mw::log::LogDebug("lola")
                << "Skeleton::PrepareStopOffer(): Removing SHM and marker file (S:" << lola_service_id_
                << " I:" << lola_instance_id_ << ")";
            memory_manager_.RemoveSharedMemory();
            service_instance_usage_marker_file_.value().TakeOwnership();
            service_instance_usage_lock.unlock();
            service_instance_usage_marker_file_.reset();
            break;

        // LCOV_EXCL_START (DetermineShmRemovalStrategy always returns a valid strategy; kUnknownStrategy is
        // unreachable)
        case ShmRemovalStrategy::kUnknownStrategy:
        default:
            // Reachable in principle, but must not be reached in production: A kUnknownStrategy is never returned by
            // DetermineShmRemovalStrategy in production.
            SCORE_LANGUAGE_FUTURECPP_UNREACHABLE_MESSAGE("Unknown SHM removal strategy.");
            break;
            // LCOV_EXCL_STOP
    }

    memory_manager_.Reset();
}

void Skeleton::StopMethodHandling()
{
    // Unregister any MethodCallHandlers that were registered by the SkeletonMethods and destroy registration guards
    // which will destroy any registered ServiceMethodSubscribedHandlers. Expiring the scopes below will try to
    // acquire a write lock on a mutex, while any calls to handlers will try to acquire a read lock. Therefore, if
    // handlers can still be called while calling Expire(), then it's possible that the Expire() call will be
    // blocked for a longer period of time (in case we get new handler calls) depending on thread/mutex scheduling.
    // Therefore, we first unregister all handlers and then expire the scopes.
    method_subscription_registration_guard_qm_.reset();
    method_subscription_registration_guard_asil_b_.reset();
    method_unsubscription_registration_guard_qm_.reset();
    method_unsubscription_registration_guard_asil_b_.reset();
    for (auto& skeleton_method : skeleton_methods_)
    {
        skeleton_method.second.get().UnregisterMethodCallHandlers();
    }

    // Expiring the method subscribed handler scope will wait until any current subscription calls are finished and
    // will block any new subscription calls once it returns.
    on_service_method_subscribed_handler_scope_.Expire();

    // Expiring the method call handler scope will wait until all current method calls are finished and will block
    // any new handlers from being called once it returns.
    method_call_handler_scope_.Expire();
}

Skeleton::~Skeleton() noexcept
{
    if (prepare_offer_called_ && !prepare_stop_offer_called_)
    {
        score::mw::log::LogFatal("lola")
            << "Skeleton was offered but destroyed without prior PrepareStopOffer. Terminating.";
        std::terminate();
    }
}

QualityType Skeleton::GetInstanceQualityType() const
{
    return quality_type_;
}

// Suppress "AUTOSAR C++14 A15-5-3" rule findings. This rule states: "The std::terminate() function shall not be
// called implicitly". This is a false positive, there is no way for calling std::terminate().
// coverity[autosar_cpp14_a15_5_3_violation : FALSE]
void Skeleton::CleanupSharedMemoryAfterCrash()
{
    memory_manager_.CleanupSharedMemoryAfterCrash();
}

void Skeleton::DisconnectQmConsumers()
{
    SCORE_LANGUAGE_FUTURECPP_ASSERT_PRD_MESSAGE(GetInstanceQualityType() == QualityType::kASIL_B,
                                                "DisconnectQmConsumers() called on a QualityType::kASIL_QM instance!");

    auto result = impl::Runtime::getInstance().GetServiceDiscovery().StopOfferService(
        identifier_, IServiceDiscovery::QualityTypeSelector::kAsilQm);
    if (!result.has_value())
    {
        score::mw::log::LogWarn("lola")
            << __func__ << __LINE__
            << "Disconnecting unsafe QM consumers via StopOffer of ASIL-QM part of service instance failed.";
    }
}

void Skeleton::RegisterMethod(const UniqueMethodIdentifier method_id, SkeletonMethod& skeleton_method)
{
    const auto [ignorable, was_inserted] = skeleton_methods_.insert({method_id, skeleton_method});
    score::cpp::ignore = ignorable;
    SCORE_LANGUAGE_FUTURECPP_ASSERT_PRD_MESSAGE(was_inserted, "Method IDs must be unique!");
}

bool Skeleton::VerifyAllMethodHandlersRegistered() const
{
    return std::all_of(skeleton_methods_.begin(), skeleton_methods_.end(), [](const auto& method_pair) {
        return method_pair.second.get().IsRegistered();
    });
}

auto Skeleton::Register(const ElementFqId element_fq_id,
                        const SkeletonEventProperties& element_properties,
                        const memory::DataTypeSizeInfo data_type_size_info,
                        const std::optional<InitializeSampleCallback>& initialize_sample_callback) -> RegistrationResult
{
    if (use_gateway_forwarded_shm_ || was_old_shm_region_reopened_)
    {
        auto [event_data_control_qm, event_data_control_asil_b] =
            memory_manager_.RetrieveEventControlsFromOpenedSharedMemory(element_fq_id);

        if (was_old_shm_region_reopened_)
        {
            // We can have transactions in the TransactionLogs relating to tracing (QM only) or field getter logic (QM
            // and / or ASIL-B). We try rolling back all TransactionLogSets which are found.
            // We rollback any transactions in the TransactionLog that correspond to the SkeletonEvent even if
            // tracing is disabled in the current process. It's possible that we could have tracing disabled in this
            // process but the crashed process had tracing enabled and therefore may have transactions that need to be
            // rolled back. If tracing was also disabled in the previous process or if there are no transactions to
            // rollback, RollbackSkeletonTracingTransactions will simply do nothing.
            memory_manager_.RollbackSkeletonTracingTransactions(event_data_control_qm);
            if (event_data_control_asil_b != nullptr)
            {
                memory_manager_.RollbackSkeletonTracingTransactions(*event_data_control_asil_b);
            }
        }

        auto& event_data_storage = memory_manager_.RetrieveEventDataFromOpenedSharedMemory(element_fq_id);
        return {event_data_storage, event_data_control_qm, event_data_control_asil_b};
    }

    auto& event_data_storage = memory_manager_.CreateEventDataInCreatedSharedMemory(
        element_fq_id, element_properties, data_type_size_info, initialize_sample_callback);
    auto [event_data_control_qm, event_data_control_asil_b] =
        memory_manager_.CreateEventControlsInCreatedSharedMemory(element_fq_id, element_properties);

    return {event_data_storage, event_data_control_qm, event_data_control_asil_b};
}

auto Skeleton::RegisterMethodHandlers(const QualityType asil_level,
                                      const SkeletonInstanceIdentifier& skeleton_instance_identifier,
                                      IMessagePassingService& lola_message_passing)
    -> Result<std::pair<MethodSubscriptionRegistrationGuard, MethodUnsubscriptionRegistrationGuard>>
{
    auto allowed_consumers = GetAllowedConsumers(asil_level);
    // Register a handler with message passing which will open methods shared memory regions when the proxy notifies via
    // message passing that it has finished setting up the regions. We always register a handler for QM proxies and also
    // register a handler for ASIL-B proxies if this skeleton is ASIL-B.
    auto subscription_result = lola_message_passing.RegisterOnServiceMethodSubscribedHandler(
        asil_level,
        skeleton_instance_identifier,
        IMessagePassingService::ServiceMethodSubscribedHandler{
            on_service_method_subscribed_handler_scope_,
            [this, asil_level](const ProxyInstanceIdentifier proxy_instance_identifier,
                               const uid_t proxy_uid,
                               const pid_t proxy_pid) -> Result<void> {
                return OnServiceMethodsSubscribed(proxy_instance_identifier, proxy_uid, asil_level, proxy_pid);
            }},
        allowed_consumers);
    if (!subscription_result.has_value())
    {
        score::mw::log::LogError("lola") << "Could not register " << ToString(asil_level)
                                         << " service method subscribed handler. Returning error.";
        return MakeUnexpected<std::pair<MethodSubscriptionRegistrationGuard, MethodUnsubscriptionRegistrationGuard>>(
            subscription_result.error());
    }

    // Register an unsubscription handler for QM proxies. The handler uses the same scope as the subscribe handler
    // (on_service_method_subscribed_handler_scope_) so that unsubscriptions arriving after StopOffer are silently
    // ignored (the scope will have been expired).
    auto unsubscription_result = lola_message_passing.RegisterOnServiceMethodUnsubscribedHandler(
        asil_level,
        skeleton_instance_identifier,
        IMessagePassingService::ServiceMethodUnsubscribedHandler{
            on_service_method_subscribed_handler_scope_,
            [this](const ProxyInstanceIdentifier proxy_instance_identifier) -> Result<void> {
                return OnServiceMethodsUnsubscribed(proxy_instance_identifier);
            }});
    if (!unsubscription_result.has_value())
    {
        score::mw::log::LogError("lola") << "Could not register " << ToString(asil_level)
                                         << " service method unsubscribed handler. Returning error.";
        return MakeUnexpected<std::pair<MethodSubscriptionRegistrationGuard, MethodUnsubscriptionRegistrationGuard>>(
            unsubscription_result.error());
    }

    return std::make_pair(std::move(subscription_result).value(), std::move(unsubscription_result).value());
}

Result<void> Skeleton::OnServiceMethodsSubscribed(const ProxyInstanceIdentifier& proxy_instance_identifier,
                                                  const uid_t proxy_uid,
                                                  const QualityType asil_level,
                                                  const pid_t proxy_pid)
{
    // Note. we currently call the entirety of the funcitonality within OnServiceMethodsSubscribed within the mutex.
    // We potentially could optimise this and call some functionality outside of the mutex. However, we haven't
    // currenlty analysed all of the potential race conditions that could occur when all of these actions are not
    // synchronised. So, for the moment, we leave all actions within the mutex and will optimise in future if we
    // identify that this is a performance bottleneck.
    std::lock_guard lock{on_service_methods_subscribed_mutex_};
    if (method_resources_.Contains(proxy_instance_identifier, proxy_pid))
    {
        score::mw::log::LogDebug("lola") << "Method" << proxy_instance_identifier.application_id << "/"
                                         << proxy_instance_identifier.proxy_instance_counter << "with PID:" << proxy_pid
                                         << "already subscribed. Not re-opening shared memory region";
        return {};
    }

    const auto method_channel_shm_name =
        shm_path_builder_->GetMethodChannelShmName(lola_instance_id_, proxy_instance_identifier);
    const bool is_read_write{true};

    std::ignore = method_resources_.CleanUpOldRegions(proxy_instance_identifier, proxy_pid);  // Per Proxy

    const std::vector<uid_t> allowed_providers{proxy_uid};
    auto opened_shm_region =
        memory::shared::SharedMemoryFactory::Open(method_channel_shm_name, is_read_write, allowed_providers);
    if (opened_shm_region == nullptr)
    {
        score::mw::log::LogError("lola") << "Failed to open methods shared memory region at" << method_channel_shm_name;
        return MakeUnexpected(ComErrc::kBindingFailure);
    }

    const auto resource_it = method_resources_.Insert(proxy_instance_identifier, proxy_pid, opened_shm_region);

    auto& method_data = GetMethodData(*(resource_it->second));

    const auto [subscription_result, method_ids_to_unsubscribe] =
        SubscribeMethods(method_data, proxy_instance_identifier, proxy_uid, proxy_pid, asil_level);
    if (!(subscription_result.has_value()))
    {
        UnsubscribeMethods(method_ids_to_unsubscribe, proxy_instance_identifier);
        return subscription_result;
    }
    return {};
}

Result<void> Skeleton::OnServiceMethodsUnsubscribed(const ProxyInstanceIdentifier& proxy_instance_identifier)
{
    std::lock_guard lock{on_service_methods_subscribed_mutex_};

    // Close the proxy's shared memory region
    method_resources_.Remove(proxy_instance_identifier);

    // Unregister the method call handler for each SkeletonMethod corresponding to this proxy
    for (auto& [method_id, skeleton_method_ref] : skeleton_methods_)
    {
        const ProxyMethodInstanceIdentifier proxy_method_instance_identifier{proxy_instance_identifier, method_id};
        // We are looping over all SkeletonMethods, not just the ones corresponding to the ProxyMethod which is
        // unsubscribing. Therefore, it's expected that some of the calls to OnProxyMethodUnsubscribe will not
        // unregister anything so we don't assert on the return.
        std::ignore = skeleton_method_ref.get().OnProxyMethodUnsubscribe(proxy_method_instance_identifier);
    }

    return {};
}

auto Skeleton::SubscribeMethods(const MethodData& method_data,
                                const ProxyInstanceIdentifier proxy_instance_identifier,
                                const uid_t proxy_uid,
                                const pid_t proxy_pid,
                                const QualityType asil_level) -> std::pair<score::Result<void>, MethodIdsToUnsubscribe>
{
    const auto& method_call_queues = method_data.method_call_queues_;
    for (std::size_t method_idx = 0U; method_idx != method_call_queues.size(); method_idx++)
    {
        const auto& [unique_method_identifier, type_erased_call_queue] = method_call_queues[method_idx];

        // Defensive check for skeleton method population.
        // The skeleton_methods_ map is populated at skeleton construction time
        // by the lola::SkeletonMethod constructor calling Skeleton::RegisterMethod().
        // Under normal circumstances, this condition is never reached.
        // Note : Skeleton must always provide all methods in its interface. Only on proxy side can we be selective with
        // which method a specific proxy method wants to use.
        SCORE_LANGUAGE_FUTURECPP_ASSERT_PRD_MESSAGE(
            (skeleton_methods_.count(unique_method_identifier) != 0U),
            "Each regular method stored in shared memory by the proxy must be registered with the Skeleton!");

        auto& skeleton_method = skeleton_methods_.at(unique_method_identifier);
        const ProxyMethodInstanceIdentifier proxy_method_instance_identifier{proxy_instance_identifier,
                                                                             unique_method_identifier};
        const auto result =
            skeleton_method.get().OnProxyMethodSubscribeFinished(type_erased_call_queue.GetTypeErasedElementInfo(),
                                                                 type_erased_call_queue.GetInArgValuesQueueStorage(),
                                                                 type_erased_call_queue.GetReturnValueQueueStorage(),
                                                                 proxy_method_instance_identifier,
                                                                 method_call_handler_scope_,
                                                                 proxy_uid,
                                                                 proxy_pid,
                                                                 asil_level);
        if (!(result.has_value()))
        {
            score::mw::log::LogError("lola")
                << "Calling OnProxyMethodSubscribeFinished on SkeletonMethod: ProxyMethodInstanceIdentifier:"
                << proxy_method_instance_identifier << "] failed!";

            // If subscription failed for any of the methods, then subscription fails for the entire Proxy. Therefore,
            // we can unsubscribe the methods that were already successfully subscribed.
            std::vector<UniqueMethodIdentifier> method_ids_to_unsubscribe{};
            method_ids_to_unsubscribe.reserve(method_idx);
            for (std::size_t registered_method_idx = 0U; registered_method_idx < method_idx; ++registered_method_idx)
            {
                method_ids_to_unsubscribe.push_back(method_call_queues[registered_method_idx].first);
            }

            return {result, method_ids_to_unsubscribe};
        }
    }
    return {};
}

void Skeleton::UnsubscribeMethods(const std::vector<UniqueMethodIdentifier>& method_ids,
                                  const ProxyInstanceIdentifier& proxy_instance_identifier)
{
    for (const auto& method_id : method_ids)
    {
        auto& skeleton_method = skeleton_methods_.at(method_id);
        const ProxyMethodInstanceIdentifier proxy_method_instance_identifier{proxy_instance_identifier, method_id};
        // A precondition of this function is that all provided method_ids were successfully registered.
        const bool element_erased = skeleton_method.get().OnProxyMethodUnsubscribe(proxy_method_instance_identifier);
        SCORE_LANGUAGE_FUTURECPP_PRECONDITION_PRD(element_erased);
    }
}

IMessagePassingService::AllowedConsumerUids Skeleton::GetAllowedConsumers(const QualityType asil_level) const
{
    const auto& lola_service_instance_deployment = GetLolaServiceInstanceDeployment(identifier_);
    const auto& allowed_consumers = lola_service_instance_deployment.allowed_consumer_;
    const auto strict_permissions = lola_service_instance_deployment.strict_permissions_;

    const auto allowed_consumer_list_it = allowed_consumers.find(asil_level);
    if (allowed_consumer_list_it == allowed_consumers.cend())
    {
        // If strict_permissions is false, then an empty allowed_consumers list means that anyone is an allowed
        // consumer. Otherwise, it means that noone is an allowed consumer.
        if (strict_permissions)
        {
            score::mw::log::LogDebug("lola") << "Quality type:" << ToString(asil_level)
                                             << "does not exist in allowed_consumer list in configuration!";
            return std::set<uid_t>{};
        }
        else
        {
            return std::optional<std::set<uid_t>>{};
        }
    }

    // Check if the proxy_uid is in the allowed consumer list for the specified quality
    const auto& allowed_consumer_vector = allowed_consumer_list_it->second;
    return std::set<uid_t>{allowed_consumer_vector.begin(), allowed_consumer_vector.end()};
}

MethodData& Skeleton::GetMethodData(const memory::shared::ManagedMemoryResource& resource)
{
    auto* const method_data_storage = static_cast<MethodData*>(resource.getUsableBaseAddress());
    SCORE_LANGUAGE_FUTURECPP_ASSERT_PRD_MESSAGE(method_data_storage != nullptr,
                                                "Could not retrieve method data within shared-memory.");
    return *method_data_storage;
}

}  // namespace score::mw::com::impl::lola
