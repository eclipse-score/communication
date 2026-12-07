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

/// Stands in for the SD daemon part that answers application configuration requests from the SOME/IP deployment.

#include "score/someip/routing_module/lola_configuration/app_configuration_protocol.h"
#include "score/someip/routing_module/lola_configuration/deployment_file.h"

#include "score/message_passing/i_server_connection.h"
#include "score/message_passing/server_factory.h"

#include <array>
#include <cerrno>
#include <csignal>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

namespace
{

namespace routing = score::someip::routing_module;

score::cpp::expected_blank<score::os::Error> Answer(const routing::SomeipDeployment& deployment,
                                                     score::message_passing::IServerConnection& connection,
                                                     const score::cpp::span<const std::uint8_t> message)
{
    const auto request = routing::DecodeAppConfigurationRequest(message);
    routing::AppConfigurationReply reply{};
    if (!request.has_value())
    {
        reply.status = routing::AppConfigurationStatus::kInvalidRequest;
    }
    else if (const auto* const application = routing::FindApplication(deployment, request.value().app_id);
             application == nullptr)
    {
        reply.status = routing::AppConfigurationStatus::kUnknownApplication;
        reply.app_id = request.value().app_id;
    }
    else
    {
        const auto uid = static_cast<std::uint32_t>(connection.GetClientIdentity().uid);
        if (application->uid.has_value() && (application->uid.value() != uid))
        {
            std::cerr << "sd_config_stub: application " << application->id << " requested by uid " << uid << '\n';
        }
        reply = routing::MakeAppConfigurationReply(request.value(), application->services);
    }
    std::array<std::uint8_t, routing::kMaxAppConfigurationReplySize> buffer{};
    const auto size = routing::EncodeAppConfigurationReply(reply, buffer);
    if (!size.has_value())
    {
        return score::cpp::make_unexpected(score::os::Error::createFromErrno(EINVAL));
    }
    return connection.Reply(score::cpp::span<const std::uint8_t>{buffer.data(), size.value()});
}

}  // namespace

int main(const int argc, char* argv[])
{
    if (argc != 2)
    {
        std::cerr << "usage: sd_config_stub <someip_deployment.json>\n";
        return 2;
    }
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): argv is the C entry-point argument array.
    std::ifstream input{argv[1]};
    const std::string text{std::istreambuf_iterator<char>{input}, std::istreambuf_iterator<char>{}};
    const auto deployment = routing::ParseSomeipDeployment(text);
    if (!deployment.has_value())
    {
        std::cerr << "sd_config_stub: invalid SOME/IP deployment: " << deployment.error() << '\n';
        return 1;
    }

    sigset_t stop_signals{};
    sigemptyset(&stop_signals);
    sigaddset(&stop_signals, SIGTERM);
    sigaddset(&stop_signals, SIGINT);
    pthread_sigmask(SIG_BLOCK, &stop_signals, nullptr);

    score::message_passing::ServerFactory factory{};
    const score::message_passing::ServiceProtocolConfig protocol{routing::kAppConfigurationServiceIdentifier,
                                                                 routing::kAppConfigurationRequestSize,
                                                                 routing::kMaxAppConfigurationReplySize,
                                                                 0U};
    auto server = factory.Create(protocol, score::message_passing::IServerFactory::ServerConfig{1U, 4U, 0U});
    if (server == nullptr)
    {
        std::cerr << "sd_config_stub: creating server failed\n";
        return 1;
    }
    const auto listening = server->StartListening(
        [](score::message_passing::IServerConnection&)
            -> score::cpp::expected<score::message_passing::UserData, score::os::Error> {
            return score::message_passing::UserData{};
        },
        {},
        [](score::message_passing::IServerConnection&, score::cpp::span<const std::uint8_t>)
            -> score::cpp::expected_blank<score::os::Error> {
            return score::cpp::make_unexpected(score::os::Error::createFromErrno(ENOTSUP));
        },
        [&deployment](score::message_passing::IServerConnection& connection,
                      const score::cpp::span<const std::uint8_t> message) {
            return Answer(deployment.value(), connection, message);
        });
    if (!listening.has_value())
    {
        std::cerr << "sd_config_stub: listening failed\n";
        return 1;
    }
    int signal_number{0};
    static_cast<void>(sigwait(&stop_signals, &signal_number));
    server->StopListening();
    return 0;
}
