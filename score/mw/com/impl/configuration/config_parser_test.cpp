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
#include "score/mw/com/impl/configuration/config_parser.h"

#include "score/json/json_literals.h"

#if defined(SCORE_MW_COM_FLATBUFFERS_CONFIGURATION_ENABLED)
#include "score/mw/com/impl/configuration/configuration_flatbuffer_parsing_strategy.h"
#endif
#include "score/mw/com/impl/configuration/configuration_json_parsing_strategy.h"
#include "score/mw/com/impl/configuration/service_identifier_type.h"

#include "gmock/gmock.h"
#include <gtest/gtest.h>

#include <score/assert_support.hpp>

#include <cstdlib>
#include <fstream>
#include <string>
#include <utility>
#include <variant>

namespace score::mw::com::impl
{

namespace
{

using score::json::literals::operator""_json;

// The detailed parsing behaviour is verified in configuration_parsing_strategy_test.cpp. The tests here only
// verify that the free Parse() functions delegate to ConfigurationJsonParsingStrategy or
// ConfigurationFlatbufferParsingStrategy and that Parse() selects the strategy by file extension.
class ConfigParserFixture : public ::testing::Test
{
  public:
    const std::string get_path(const std::string& file_name)
    {
        return get_configuration_path("example/" + file_name);
    }

    const std::string get_configuration_path(const std::string& relative_path)
    {
        const std::string default_path = "score/mw/com/impl/configuration/" + relative_path;

        std::ifstream file(default_path);
        if (file.is_open())
        {
            file.close();
            return default_path;
        }
        else
        {
            return "external/safe_posix_platform/" + default_path;
        }
    }
};

TEST_F(ConfigParserFixture, ParseFromPathDelegatesToStrategy)
{
    RecordProperty("Description",
                   "Checks that the free Parse(path) function delegates to ConfigurationJsonParsingStrategy.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    const auto path = get_path("mw_com_config.json");

    const auto config_from_free_function = configuration::Parse(path);
    const auto config_from_strategy = configuration::ConfigurationJsonParsingStrategy{}.Parse(path);

    EXPECT_EQ(config_from_free_function.GetNumberOfServiceInstances(),
              config_from_strategy.GetNumberOfServiceInstances());
    EXPECT_EQ(config_from_free_function.GetNumberOfServiceTypes(), config_from_strategy.GetNumberOfServiceTypes());
}

TEST_F(ConfigParserFixture, ParseFromJsonDelegatesToStrategy)
{
    RecordProperty("Description",
                   "Checks that the free Parse(json) function delegates to ConfigurationJsonParsingStrategy.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    auto json = R"({
        "serviceTypes": [],
        "serviceInstances": []
    })"_json;

    const auto config = configuration::Parse(std::move(json));

    EXPECT_TRUE(config.IsServiceInstancesEmpty());
    EXPECT_TRUE(config.IsServiceTypesEmpty());
}

TEST_F(ConfigParserFixture, ParseJsonFileWithJsonStrategy)
{
    RecordProperty("Description", "Checks that Parse() parses a .json file with ConfigurationJsonParsingStrategy.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    const auto path = get_path("mw_com_config.json");

    const auto config_from_selection = configuration::Parse(path);
    const auto config_from_strategy = configuration::ConfigurationJsonParsingStrategy{}.Parse(path);

    EXPECT_EQ(config_from_selection.GetNumberOfServiceInstances(), config_from_strategy.GetNumberOfServiceInstances());
    EXPECT_EQ(config_from_selection.GetNumberOfServiceTypes(), config_from_strategy.GetNumberOfServiceTypes());
}

#if defined(SCORE_MW_COM_FLATBUFFERS_CONFIGURATION_ENABLED)

TEST_F(ConfigParserFixture, ParseBinFileWithFlatbufferStrategy)
{
    RecordProperty("Description",
                   "Checks that Parse() parses a .bin file with "
                   "ConfigurationFlatbufferParsingStrategy when the FlatBuffers configuration flag is enabled.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    const auto path = get_configuration_path("converter/mw_com_config.bin");

    const auto config_from_selection = configuration::Parse(path);
    const auto config_from_strategy = configuration::ConfigurationFlatbufferParsingStrategy{}.Parse(path);

    EXPECT_FALSE(config_from_selection.IsServiceInstancesEmpty());
    EXPECT_EQ(config_from_selection.GetNumberOfServiceInstances(), config_from_strategy.GetNumberOfServiceInstances());
    EXPECT_EQ(config_from_selection.GetNumberOfServiceTypes(), config_from_strategy.GetNumberOfServiceTypes());
}

#else

TEST_F(ConfigParserFixture, ParseBinFileWithoutFlatbuffersSupportWillDie)
{
    RecordProperty("Description",
                   "Checks that Parse() terminates for a .bin file instead of parsing it as JSON when the FlatBuffers "
                   "configuration flag is disabled.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    // Given a valid JSON configuration, which has the extension of a FlatBuffer
    const auto path = get_configuration_path("json_content_with_bin_extension.bin");

    // When parsing it
    // That the application will terminate
    SCORE_LANGUAGE_FUTURECPP_EXPECT_CONTRACT_VIOLATED(configuration::Parse(path));
}

#endif

}  // namespace

}  // namespace score::mw::com::impl
