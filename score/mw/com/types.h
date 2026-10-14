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
#ifndef SCORE_MW_COM_TYPES_H
#define SCORE_MW_COM_TYPES_H

#if defined(SCORE_MW_COM_E2E_PROTECTION_ENABLED)
#include "score/mw/com/impl/e2e/e2e_result.h"
#endif
#include "score/mw/com/impl/methods/method_signature_element_ptr.h"
#include "score/mw/com/impl/plumbing/sample_allocatee_ptr.h"
#include "score/mw/com/impl/plumbing/sample_ptr.h"

#include "score/mw/com/impl/event_receive_handler.h"
#include "score/mw/com/impl/field_tags.h"
#include "score/mw/com/impl/find_service_handle.h"
#include "score/mw/com/impl/find_service_handler.h"
#include "score/mw/com/impl/generic_proxy.h"
#include "score/mw/com/impl/generic_proxy_event.h"
#include "score/mw/com/impl/generic_skeleton.h"
#include "score/mw/com/impl/generic_skeleton_event.h"
#include "score/mw/com/impl/handle_type.h"
#include "score/mw/com/impl/instance_identifier.h"
#include "score/mw/com/impl/instance_specifier.h"
#include "score/mw/com/impl/receive_handler_registration_changed_handler.h"
#include "score/mw/com/impl/skeleton_base.h"
#include "score/mw/com/impl/subscription_state.h"
#include "score/mw/com/impl/traits.h"

#include <vector>
/// \api
/// \brief The Types header file includes the data type definitions which are specific for the
/// mw::com API.
/// \requirement SWS_CM_01018, SWS_CM_01013

namespace score::mw::com
{
/// \api
/// \brief Represents a specific instance of a service.
/// \requirement SWS_CM_01019
using InstanceIdentifier = ::score::mw::com::impl::InstanceIdentifier;

/// \api
/// \brief Identifier for an application port. Maps design to deployment.
/// \requirement SWS_CM_00350
using InstanceSpecifier = ::score::mw::com::impl::InstanceSpecifier;

/// \api
/// \brief The container holds a list of instance identifiers and is used as
/// a return value of the ResolveInstanceIDs method.
/// \requirement SWS_CM_00319
using InstanceIdentifierContainer = std::vector<InstanceIdentifier>;

/// \api
/// \brief Handle for service discovery operations.
/// See StartFindService() and StopFindService() for more information.
using FindServiceHandle = ::score::mw::com::impl::FindServiceHandle;

/// \api
/// \brief Handle to a service instance.
using HandleType = ::score::mw::com::impl::HandleType;

/// \api
/// \brief Container with handles representing currently available service instances.
/// See StartFindService() for more information.
template <typename T>
using ServiceHandleContainer = ::score::mw::com::impl::ServiceHandleContainer<T>;

/// \api
/// \brief Callback that notifies the callee about service availability changes.
/// See ProxyBase::StartFindService for more information.
template <typename T>
using FindServiceHandler = ::score::mw::com::impl::FindServiceHandler<T>;

/// \api
/// \brief Subscription state of a proxy event.
/// See ProxyEvent::GetSubscriptionStatus for slightly more information.
using SubscriptionState = ::score::mw::com::impl::SubscriptionState;

/// Carries the received data on proxy side
template <typename SampleType>
using SamplePtr = impl::SamplePtr<SampleType>;

#if defined(SCORE_MW_COM_E2E_PROTECTION_ENABLED)
/// \api
/// \brief Result of the E2E checks done for a received sample. Retrievable via SamplePtr::GetE2EResult().
using E2EResult = impl::e2e::E2EResult;

/// \api
/// \brief Result of the E2E data integrity check of a received sample.
using DataIntegrityStatus = impl::e2e::DataIntegrityStatus;

/// \api
/// \brief Result of the E2E sequence check of a received sample.
using SequenceStatus = impl::e2e::SequenceStatus;

/// \api
/// \brief Result of the historical E2E health tracking.
using HistoricalHealthStatus = impl::e2e::HistoricalHealthStatus;

/// \api
/// \brief Aggregated E2E result for applications that do not need E2E detail.
using E2ESummary = impl::e2e::Summary;
#endif

/// Carries a reference to the allocated memory that will hold the data that is to be sent to the receivers after having
/// been filled by the sending application.
template <typename SampleType>
using SampleAllocateePtr = impl::SampleAllocateePtr<SampleType>;

/// \api
/// A pointer type which carries a pointer to the method return value in shared memory.
template <typename ReturnType>
using MethodReturnTypePtr = impl::MethodReturnTypePtr<ReturnType>;

/// \api
/// A pointer type which carries a pointer to a method input argument value in shared memory.
template <typename ReturnType>
using MethodInArgTypePtr = impl::MethodInArgPtr<ReturnType>;

/// \api
/// \brief Callback for event notifications on proxy side.
/// \requirement SWS_CM_00309
using EventReceiveHandler = impl::EventReceiveHandler;

/// \api
/// \brief Field tag type used in service-interface definitions to enable Get on a field.
using WithGetter = impl::WithGetter;

/// \api
/// \brief Field tag type used in service-interface definitions to enable Set on a field.
using WithSetter = impl::WithSetter;

/// \api
/// \brief Field tag type used in service-interface definitions to enable Notifier on a field.
using WithNotifier = impl::WithNotifier;

/// \api
/// \brief Interpret an interface that follows our traits as proxy (cf. impl/traits.h)
template <template <class> class T>
using AsProxy = impl::AsProxy<T>;

/// \api
/// \brief Interpret an interface that follows our traits as skeleton (cf. impl/traits.h)
template <template <class> class T>
using AsSkeleton = impl::AsSkeleton<T>;

/// \api
/// \brief A type erased proxy that can be used to read the raw data from a skeleton without knowing the SampleType
using GenericProxy = impl::GenericProxy;

/// \api
/// \brief A type erased proxy event that can be used to receive data without knowing the SampleType.
using GenericProxyEvent = impl::GenericProxyEvent;

/// \api
/// \brief A type erased skeleton that can be used to offer a service without knowing the SampleType
using GenericSkeleton = impl::GenericSkeleton;

/// \api
/// \brief Meta information about a data type, used for generic services.
using DataTypeMetaInfo = impl::DataTypeMetaInfo;

/// \api
/// \brief Information required to create a generic event.
using EventInfo = impl::EventInfo;

/// \api
/// \brief Parameters for creating a GenericSkeleton.
using GenericSkeletonServiceElementInfo = impl::GenericSkeletonServiceElementInfo;

/// \api
/// \brief A type erased skeleton event that can be used to send data without knowing the SampleType.
using GenericSkeletonEvent = impl::GenericSkeletonEvent;

/// \api
/// \brief A callback that can be registered on a SkeletonEvent or a GenericSkeletonEvent to be notified about changes
/// in the availability of receive-handlers for this event.
using ReceiveHandlerRegistrationChangedCallback = impl::ReceiveHandlerRegistrationChangedCallback;

}  // namespace score::mw::com

#endif  // SCORE_MW_COM_TYPES_H
