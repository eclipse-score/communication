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
#ifndef SCORE_SOMEIP_ROUTING_MODULE_LOLA_CONFIGURATION_LOLA_CONFIGURATION_H
#define SCORE_SOMEIP_ROUTING_MODULE_LOLA_CONFIGURATION_LOLA_CONFIGURATION_H

#include "score/someip/routing_module/lola_configuration/lola_add_on.h"

#include "score/json/json_parser.h"

#include <score/callback.hpp>

#include <map>
#include <set>
#include <string>
#include <string_view>

/// Application side: merges the LoLa add-ons of the SOME/IP service instances an application gets from the SD daemon
/// into its mw::com runtime at initialization (spike SWP-292907).
namespace score::someip::routing_module
{

/// Merges add-ons into the mw::com runtime with score::mw::com::runtime::AddConfiguration().
[[nodiscard]] bool MergeIntoRuntime(score::json::Any add_on) noexcept;

/// Checks add-ons before merging them, since mw::com terminates the process on a conflicting or inconsistent one.
class LolaConfigurationGuard final
{
  public:
    using MergeFunction = score::cpp::callback<bool(score::json::Any)>;

    explicit LolaConfigurationGuard(MergeFunction merge) noexcept;

    /// Merges an add-on with exactly one service type or one service instance with events only. Repeating a
    /// merged add-on changes nothing. Rejects without merging: invalid JSON, a global or tracing section, a type or
    /// instance merged before with other content, an instance of a type not merged before, with events the type
    /// lacks, with another binding than SHM or with another ASIL level than QM.
    [[nodiscard]] bool Add(std::string_view add_on) noexcept;

  private:
    struct MergedType
    {
        score::json::Any entry;
        std::set<std::string> events;
    };

    /// entry is the only element of document, which is moved to the merge function.
    bool AddType(score::json::Any& document, const score::json::Any& entry) noexcept;
    bool AddInstance(score::json::Any& document, const score::json::Any& entry) noexcept;

    MergeFunction merge_;
    std::map<std::string, MergedType> types_;
    std::map<std::string, score::json::Any> instances_;
};

/// Merges the LoLa service type (unless merged before with the same content) and the service instance.
[[nodiscard]] bool AddServiceDeployment(LolaConfigurationGuard& guard, const LolaServiceDeployment& deployment) noexcept;

}  // namespace score::someip::routing_module

#endif  // SCORE_SOMEIP_ROUTING_MODULE_LOLA_CONFIGURATION_LOLA_CONFIGURATION_H
