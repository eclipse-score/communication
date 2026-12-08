/*******************************************************************************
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
 *******************************************************************************/

#include "score/mw/com/test/partial_restart/consumer_restart/provider.h"

#include "score/mw/com/test/common_test_resources/check_point_control.h"
#include "score/mw/com/test/common_test_resources/general_resources.h"
#include "score/mw/com/test/partial_restart/test_datatype.h"

#include "score/mw/com/runtime.h"
#include "score/mw/com/types.h"
#include "score/scope_exit/scope_exit.h"
#include "score/string_manipulation/arguments/arguments.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>
#include <string_view>
#include <thread>

namespace score::mw::com::test
{

namespace
{

constexpr auto kSkeletonInstanceSpecifierString{"partial_restart/small_but_great"};

constexpr std::string_view kEventName{"simple_event"};

const std::chrono::milliseconds kSampleSendCycleTime{40};

/// \brief State updated by the ReceiveHandlerRegistrationChangedHandler (called from a message passing thread).
struct ReceiveHandlerRegistrationState
{
    std::atomic<std::uint32_t> handlers_registered_count{0U};
    std::atomic<std::uint32_t> handlers_removed_count{0U};
};

}  // namespace

void DoProviderActions(CheckPointControl& check_point_control,
                       score::cpp::stop_token stop_token,
                       int argc,
                       const char** argv) noexcept
{
    score::utils::ScopeExit check_point_control_error_guard{[&check_point_control]() {
        check_point_control.ErrorOccurred();
    }};

    if (argc > 0 && argv != nullptr)
    {
        std::cerr
            << "Provider: Initializing LoLa/mw::com runtime from cmd-line args handed over by parent/controller ..."
            << std::endl;
        score::mw::com::runtime::InitializeRuntime(score::string_manipulation::GetArguments(argc, argv));
        std::cerr << "Provider: Initializing LoLa/mw::com runtime done." << std::endl;
    }

    // ********************************************************************************
    // Step (P.1) - Create service instance/skeleton
    //              We use a GenericSkeleton here (opposed to the typed one used in other partial restart tests), as
    //              only the GenericSkeletonEvent allows to monitor the registration/removal of receive-handlers via
    //              SetReceiveHandlerRegistrationChangedHandler(). This is used to verify, that the provider side
    //              cleans up the event-update-notification registrations of a consumer, which got killed.
    // ********************************************************************************
    std::cout << "Provider Step (P.1): Create service instance/skeleton" << std::endl;
    auto instance_specifier_result = InstanceSpecifier::Create(std::string{kSkeletonInstanceSpecifierString});
    if (!(instance_specifier_result.has_value()))
    {
        std::cerr << "Provider: Could not create instance specifier due to error " << instance_specifier_result.error()
                  << ", exiting!" << std::endl;
        return;
    }
    const DataTypeMetaInfo meta_info{sizeof(SimpleEventDatatype), alignof(SimpleEventDatatype)};
    const std::array<EventInfo, 1U> events{EventInfo{kEventName, meta_info}};
    GenericSkeletonServiceElementInfo create_params{};
    create_params.events = events;

    // The state needs to outlive the skeleton as the handler is called from a message passing thread.
    ReceiveHandlerRegistrationState registration_state{};

    auto skeleton_result = GenericSkeleton::Create(instance_specifier_result.value(), create_params);
    if (!(skeleton_result.has_value()))
    {
        std::cerr << "Provider: Unable to construct generic skeleton: " << skeleton_result.error() << ", exiting!"
                  << std::endl;
        return;
    }
    auto& skeleton = skeleton_result.value();

    const auto event_search = skeleton.GetEvents().find(kEventName);
    if (event_search == skeleton.GetEvents().cend())
    {
        std::cerr << "Provider: Could not find event " << kEventName << " in generic skeleton, exiting!" << std::endl;
        return;
    }
    auto& generic_event = event_search->second;

    const auto set_handler_result =
        generic_event.SetReceiveHandlerRegistrationChangedHandler([&registration_state](const bool has_handlers) {
            std::cout << "Provider: ReceiveHandlerRegistrationChangedHandler called with " << has_handlers << std::endl;
            if (has_handlers)
            {
                registration_state.handlers_registered_count++;
            }
            else
            {
                registration_state.handlers_removed_count++;
            }
        });
    if (!(set_handler_result.has_value()))
    {
        std::cerr << "Provider: Unable to set ReceiveHandlerRegistrationChangedHandler: " << set_handler_result.error()
                  << ", exiting!" << std::endl;
        return;
    }

    // ********************************************************************************
    // Step (P.2) - Offer Service
    // ********************************************************************************
    std::cout << "Provider Step (P.2): Offer Service" << std::endl;
    const auto offer_service_result = skeleton.OfferService();
    if (!(offer_service_result.has_value()))
    {
        std::cerr << "Provider: Unable to offer service: " << offer_service_result.error() << ", exiting!" << std::endl;
        return;
    }

    SimpleEventDatatype event_data{1U, 1U};
    std::uint8_t reached_checkpoint{0U};
    while (!stop_token.stop_requested())
    {
        // ********************************************************************************
        // Step (P.3) - Send data until controller triggers to finish
        // ********************************************************************************
        auto sample_result = generic_event.Allocate();
        if (!sample_result.has_value())
        {
            std::cerr << "Provider Step (P.3): Allocating sample failed: " << sample_result.error().Message()
                      << std::endl;
            return;
        }
        auto* const sample_data = static_cast<SimpleEventDatatype*>(sample_result.value().Get());
        *sample_data = event_data;
        auto result = generic_event.Send(std::move(sample_result).value());
        event_data.member_1++;
        event_data.member_2++;
        if (!result.has_value())
        {
            std::cerr << "Provider Step (P.3): Sending of event failed: " << result.error().Message() << std::endl;
        }
        else
        {
            std::cout << "Provider Step (P.3): Sent data: (" << event_data.member_1 << ", " << event_data.member_2
                      << ")" << std::endl;
        }
        std::this_thread::sleep_for(kSampleSendCycleTime);

        const auto proceed_instruction = check_point_control.GetProceedInstruction();
        if (proceed_instruction == CheckPointControl::ProceedInstruction::FINISH_ACTIONS)
        {
            break;
        }
        if ((proceed_instruction != CheckPointControl::ProceedInstruction::STILL_PROCESSING) &&
            (proceed_instruction != CheckPointControl::ProceedInstruction::PROCEED_NEXT_CHECKPOINT))
        {
            std::cerr << "Provider Step (P.3): Unexpected proceed instruction received: "
                      << static_cast<int>(proceed_instruction) << std::endl;
            return;
        }

        // ********************************************************************************
        // Step (P.4) - Report to the controller, when the registration state of receive handlers has the expected
        //              state:
        //              Checkpoint 1: The consumer registered its receive-handler.
        //              Checkpoint 2: (after the controller triggered us to proceed, which it does after it killed the
        //                            consumer) The receive-handler registration of the consumer got removed, which
        //                            we get notified about, as the consumer has been disconnected.
        //              Checkpoint 3: The restarted consumer registered its receive-handler again.
        // ********************************************************************************
        if ((reached_checkpoint == 0U) && (registration_state.handlers_registered_count.load() >= 1U))
        {
            std::cout << "Provider Step (P.4): Receive handler registered. Reached checkpoint 1" << std::endl;
            reached_checkpoint = 1U;
            check_point_control.CheckPointReached(reached_checkpoint);
        }
        else if ((reached_checkpoint == 1U) &&
                 (proceed_instruction == CheckPointControl::ProceedInstruction::PROCEED_NEXT_CHECKPOINT) &&
                 (registration_state.handlers_removed_count.load() >= 1U))
        {
            std::cout << "Provider Step (P.4): Receive handler removal notified. Reached checkpoint 2" << std::endl;
            reached_checkpoint = 2U;
            check_point_control.ResetProceedNotifications();
            check_point_control.CheckPointReached(reached_checkpoint);
        }
        else if ((reached_checkpoint == 2U) && (registration_state.handlers_registered_count.load() >= 2U))
        {
            std::cout << "Provider Step (P.4): Receive handler registered again. Reached checkpoint 3" << std::endl;
            reached_checkpoint = 3U;
            check_point_control.CheckPointReached(reached_checkpoint);
        }
    }
    const auto unset_handler_result = generic_event.UnsetReceiveHandlerRegistrationChangedHandler();
    if (!(unset_handler_result.has_value()))
    {
        std::cerr << "Provider: Unable to unset ReceiveHandlerRegistrationChangedHandler: "
                  << unset_handler_result.error() << std::endl;
        return;
    }
    check_point_control_error_guard.Release();
    std::cout << "Provider: Finishing actions!" << std::endl;
}

}  // namespace score::mw::com::test
