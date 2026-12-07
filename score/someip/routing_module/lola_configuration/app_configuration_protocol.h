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
#ifndef SCORE_SOMEIP_ROUTING_MODULE_LOLA_CONFIGURATION_APP_CONFIGURATION_PROTOCOL_H
#define SCORE_SOMEIP_ROUTING_MODULE_LOLA_CONFIGURATION_APP_CONFIGURATION_PROTOCOL_H

#include "score/someip/routing_module/lola_configuration/service_deployment.h"

#include <score/expected.hpp>
#include <score/span.hpp>

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

/// Request/reply over score::message_passing with which an application gets its SOME/IP service deployments from the
/// SD daemon at initialization. The application identifies itself with an ID generated from its SOME/IP deployment.
namespace score::someip::routing_module
{

constexpr std::string_view kAppConfigurationServiceIdentifier{"someip_sd_app_configuration"};
constexpr std::uint8_t kAppConfigurationVersion{1U};
constexpr std::size_t kAppConfigurationRequestSize{4U};
constexpr std::size_t kAppConfigurationReplyHeaderSize{8U};
/// Fits one QNX score::message_passing message.
constexpr std::size_t kMaxAppConfigurationReplySize{2048U};

enum class AppConfigurationStatus : std::uint8_t
{
    kOk = 0x00U,
    kUnknownApplication = 0x01U,
    kInvalidRequest = 0x02U,
};

/// Asks for the deployments of application app_id from position first_index on; a reply holds as many as fit.
struct AppConfigurationRequest
{
    std::uint16_t app_id{0U};
    std::uint8_t first_index{0U};
};

struct AppConfigurationReply
{
    AppConfigurationStatus status{AppConfigurationStatus::kOk};
    std::uint16_t app_id{0U};
    /// Number of deployments of the application; more requests are needed while first_index + size < total_count.
    std::uint8_t total_count{0U};
    std::uint8_t first_index{0U};
    std::vector<LolaServiceDeployment> deployments{};
};

/// Layout: version, first index, application ID (little endian).
[[nodiscard]] score::cpp::expected<std::size_t, DeploymentError> EncodeAppConfigurationRequest(
    const AppConfigurationRequest& request,
    score::cpp::span<std::uint8_t> buffer) noexcept;

[[nodiscard]] score::cpp::expected<AppConfigurationRequest, DeploymentError> DecodeAppConfigurationRequest(
    score::cpp::span<const std::uint8_t> data) noexcept;

/// Layout: version, status, application ID, total count, first index, count, reserved, then the encoded deployments.
[[nodiscard]] score::cpp::expected<std::size_t, DeploymentError> EncodeAppConfigurationReply(
    const AppConfigurationReply& reply,
    score::cpp::span<std::uint8_t> buffer) noexcept;

[[nodiscard]] score::cpp::expected<AppConfigurationReply, DeploymentError> DecodeAppConfigurationReply(
    score::cpp::span<const std::uint8_t> data);

/// The reply to request for an application with the given deployments, filled with as many as fit one reply.
[[nodiscard]] AppConfigurationReply MakeAppConfigurationReply(const AppConfigurationRequest& request,
                                                              const std::vector<LolaServiceDeployment>& deployments);

}  // namespace score::someip::routing_module

#endif  // SCORE_SOMEIP_ROUTING_MODULE_LOLA_CONFIGURATION_APP_CONFIGURATION_PROTOCOL_H
