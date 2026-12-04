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
#include "score/mw/com/impl/runtime.h"

#include "score/mw/com/impl/configuration/lola_service_type_deployment.h"
#include "score/mw/com/impl/configuration/service_identifier_type.h"
#include "score/mw/com/impl/handle_type.h"
#include "score/mw/com/impl/instance_specifier.h"
#include "score/mw/com/runtime_configuration.h"

#include "score/filesystem/factory/filesystem_factory.h"
#include "score/json/json_parser.h"
#include "score/utils/meyer_singleton/test/single_test_per_process_fixture.h"

#include <score/blank.hpp>
#include <score/overload.hpp>
#include <score/span.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <score/utility.hpp>

#include <cstdlib>
#include <fstream>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace score::mw::com::impl
{

// Test-only helper granting access to Runtime's private configuration_ member (befriended in runtime.h). Must live at
// score::mw::com::impl scope (not in an anonymous namespace) so its name matches the friend declaration.
class RuntimeAttorney
{
  public:
    explicit RuntimeAttorney(Runtime& runtime) noexcept : runtime_{runtime} {}
    const Configuration* GetConfigurationAddress() const noexcept
    {
        return &runtime_.configuration_;
    }

  private:
    Runtime& runtime_;
};

// Test-only helper granting read access to the static InstanceIdentifier::configuration_ pointer (befriended in
// instance_identifier.h). Must live at score::mw::com::impl scope so its name matches the friend declaration.
class InstanceIdentifierAttorney
{
  public:
    static const Configuration* GetConfiguration() noexcept
    {
        return InstanceIdentifier::configuration_;
    }
};

namespace
{

// This fixture inherity from SingleTestPerProcessFixture to allow resetting the Runtime Meyer-singleton between tests.
class RuntimeSingleTestPerProcessFixture : public singleton::test::SingleTestPerProcessFixture
{
  public:
    static const std::string get_path(const std::string& file_name)
    {
        const std::string default_path = "score/mw/com/impl/configuration/example/" + file_name;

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

  protected:
    InstanceSpecifier tire_pressure_port_{InstanceSpecifier::Create(std::string{"abc/abc/TirePressurePort"}).value()};
    std::string config_with_tire_pressure_port_{get_path("mw_com_config.json")};
    InstanceSpecifier tire_pressure_port_other_{
        InstanceSpecifier::Create(std::string{"abc/abc/TirePressurePortOther"}).value()};
    std::string config_with_tire_pressure_port_other_{get_path("mw_com_config_other.json")};
    std::string config_to_merge_{get_path("mw_com_config_to_merge.json")};
    std::string config_to_merge_second_{get_path("mw_com_config_to_merge_second.json")};
};

std::vector<std::string_view> GetEventNameListFromHandle(const HandleType& handle_type) noexcept
{
    using ReturnType = std::vector<std::string_view>;

    const auto& identifier = handle_type.GetInstanceIdentifier();
    const auto& service_type_deployment = InstanceIdentifierView{identifier}.GetServiceTypeDeployment();
    auto visitor = score::cpp::overload(
        [](const LolaServiceTypeDeployment& deployment) -> ReturnType {
            ReturnType event_names;
            std::transform(deployment.events_.cbegin(),
                           deployment.events_.cend(),
                           std::back_inserter(event_names),
                           [](const auto& event) -> std::string_view {
                               return event.first;
                           });
            return event_names;
        },
#if defined(SCORE_MW_COM_SOMEIP_BINDING_ENABLED)
        [](const SomeIpServiceTypeDeployment& deployment) -> ReturnType {
            ReturnType event_names;
            std::transform(deployment.events_.cbegin(),
                           deployment.events_.cend(),
                           std::back_inserter(event_names),
                           [](const auto& event) -> std::string_view {
                               return event.first;
                           });
            return event_names;
        },
#endif
        [](const score::cpp::blank&) noexcept -> ReturnType {
            return {};
        });
    return std::visit(visitor, service_type_deployment.binding_info_);
}

// All example configurations used by the tests below share the same LoLa deployment values, only the type / instance
// names differ.
void ExpectConfigurationContainsServiceTypeAndInstance(const RuntimeAttorney& attorney,
                                                       const std::string& service_type_name,
                                                       const std::string& instance_specifier)
{
    // Service type deployment: check that it contains expected data
    const auto service_type_deployment = attorney.GetConfigurationAddress()->GetServiceTypeDeployment(
        make_ServiceIdentifierType(service_type_name, 12U, 34U));
    ASSERT_TRUE(service_type_deployment.has_value()) << "Missing service type " << service_type_name;
    const auto* const lola_type_deployment =
        std::get_if<LolaServiceTypeDeployment>(&service_type_deployment->get().binding_info_);
    ASSERT_NE(lola_type_deployment, nullptr) << "Unexpected binding for service type " << service_type_name;
    EXPECT_EQ(lola_type_deployment->service_id_, 1234U);
    ASSERT_EQ(lola_type_deployment->events_.count("CurrentPressureFrontLeft"), 1U);
    EXPECT_EQ(lola_type_deployment->events_.at("CurrentPressureFrontLeft"), 20U);
    ASSERT_EQ(lola_type_deployment->fields_.count("CurrentTemperatureFrontLeft"), 1U);
    EXPECT_EQ(lola_type_deployment->fields_.at("CurrentTemperatureFrontLeft"), 30U);

    // Service instance deployment: check that it contains expected data
    const auto service_instance_deployment = attorney.GetConfigurationAddress()->GetServiceInstanceDeployment(
        InstanceSpecifier::Create(std::string{instance_specifier}).value());
    ASSERT_TRUE(service_instance_deployment.has_value()) << "Missing service instance " << instance_specifier;
    EXPECT_EQ(service_instance_deployment->get().service_.ToString(), service_type_name);
    const auto* const lola_instance_deployment =
        std::get_if<LolaServiceInstanceDeployment>(&service_instance_deployment->get().bindingInfo_);
    ASSERT_NE(lola_instance_deployment, nullptr) << "Unexpected binding for service instance " << instance_specifier;
    ASSERT_TRUE(lola_instance_deployment->instance_id_.has_value());
    EXPECT_EQ(lola_instance_deployment->instance_id_->GetId(), 1234U);
}

void WithConfigAtDefaultPath(const std::string& source_path)
{
    auto& filesystem = filesystem::IStandardFilesystem::instance();
    filesystem::Path dir{"etc"};
    score::cpp::ignore = filesystem.RemoveAll(dir);
    ASSERT_TRUE(filesystem.CreateDirectories(dir).has_value());
    filesystem::Path target{"etc/mw_com_config.json"};
    ASSERT_TRUE(filesystem.CopyFile(filesystem::Path{source_path}, target).has_value());
}

using RuntimeInitializationTest = RuntimeSingleTestPerProcessFixture;

TEST_F(RuntimeInitializationTest, ConstructorRegistersItsOwnConfigurationWithInstanceIdentifier)
{
    RecordProperty("Verifies", "SCR-18448357, SCR-18448382");
    RecordProperty("Description",
                   "The impl::Runtime constructor registers a pointer to its own "
                   "configuration_ member with InstanceIdentifier::SetConfiguration, so that "
                   "InstanceIdentifier::Create operates on the locked/stable runtime configuration.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    TestInSeparateProcess([this]() {
        // Given an explicitly initialized runtime
        const auto runtime_configuration = runtime::RuntimeConfiguration{config_with_tire_pressure_port_};
        Runtime::Initialize(runtime_configuration);

        // When the Runtime singleton gets constructed (locked)
        auto& runtime = static_cast<Runtime&>(Runtime::getInstance());

        // Then InstanceIdentifier holds a pointer to exactly the runtime's own configuration_ member
        const Configuration* const registered_configuration = InstanceIdentifierAttorney::GetConfiguration();
        ASSERT_NE(registered_configuration, nullptr);
        EXPECT_EQ(registered_configuration, RuntimeAttorney{runtime}.GetConfigurationAddress());
    });
}

TEST_F(RuntimeInitializationTest, ImplicitInitializationAlsoRegistersConfigurationWithInstanceIdentifier)
{
    RecordProperty("Verifies", "SCR-18448357, SCR-18448382");
    RecordProperty("Description",
                   "Also for implicit (default) initialization the Runtime constructor registers its own "
                   "configuration_ member with InstanceIdentifier, enabling InstanceIdentifier::Create.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    TestInSeparateProcess([this]() {
        // Given a configuration at the default location and implicit default initialization
        WithConfigAtDefaultPath(config_with_tire_pressure_port_);

        // When implicitly constructing the Runtime singleton
        auto& runtime = static_cast<Runtime&>(Runtime::getInstance());

        // Then InstanceIdentifier holds a pointer to exactly the runtime's own configuration_ member
        const Configuration* const registered_configuration = InstanceIdentifierAttorney::GetConfiguration();
        ASSERT_NE(registered_configuration, nullptr);
        EXPECT_EQ(registered_configuration, RuntimeAttorney{runtime}.GetConfigurationAddress());
    });
}

TEST_F(RuntimeInitializationTest, InitializationLoadsCorrectConfiguration)
{
    RecordProperty("Verifies", "SCR-6221480, SCR-21781439");
    RecordProperty("Description", "InstanceSpecifier resolution can not retrieve wrong InstanceIdentifier.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    TestInSeparateProcess([this]() {
        // Given a RuntimeConfiguration
        const auto runtime_configuration = runtime::RuntimeConfiguration{config_with_tire_pressure_port_};

        // When initializing the runtime with the call args
        Runtime::Initialize(runtime_configuration);

        // Then we can resolve this instance identifier
        auto identifiers = Runtime::getInstance().resolve(tire_pressure_port_);
        EXPECT_EQ(identifiers.size(), 1);
    });
}

TEST_F(RuntimeInitializationTest, SecondInitializationUpdatesRuntimeIfRuntimeHasNotYetBeenUsed)
{
    TestInSeparateProcess([this]() {
        // Given two RuntimeConfigurations containing different configuration file paths
        const auto runtime_configuration_1 = runtime::RuntimeConfiguration{config_with_tire_pressure_port_};
        const auto runtime_configuration_2 = runtime::RuntimeConfiguration{config_with_tire_pressure_port_other_};

        // and that the runtime has been initialised with the first configuration
        Runtime::Initialize(runtime_configuration_1);

        // When initializing the runtime with the second configuration before the runtime is used
        Runtime::Initialize(runtime_configuration_2);

        // Then we can only resolve the second instance specifier
        auto identifiers_1 = Runtime::getInstance().resolve(tire_pressure_port_);
        EXPECT_EQ(identifiers_1.size(), 0);
        auto identifiers_2 = Runtime::getInstance().resolve(tire_pressure_port_other_);
        EXPECT_EQ(identifiers_2.size(), 1);
    });
}

TEST_F(RuntimeInitializationTest, SecondInitializationDoesNotUpdateRuntimeIfRuntimeHasAlreadyBeenUsed)
{
    TestInSeparateProcess([this]() {
        // Given two RuntimeConfigurations containing different configuration file paths
        const auto runtime_configuration_1 = runtime::RuntimeConfiguration{config_with_tire_pressure_port_};
        const auto runtime_configuration_2 = runtime::RuntimeConfiguration{config_with_tire_pressure_port_other_};

        // and that the runtime has been initialised with the first configuration
        Runtime::Initialize(runtime_configuration_1);

        // and that the runtime has been used
        score::cpp::ignore = Runtime::getInstance().resolve(tire_pressure_port_);

        // When initializing the runtime with the second configuration
        Runtime::Initialize(runtime_configuration_2);

        // Then we can only resolve the first instance specifier
        auto identifiers = Runtime::getInstance().resolve(tire_pressure_port_other_);
        EXPECT_EQ(identifiers.size(), 0);
        identifiers = Runtime::getInstance().resolve(tire_pressure_port_);
        EXPECT_EQ(identifiers.size(), 1);
    });
}

TEST_F(RuntimeInitializationTest, ImplicitInitializationLoadsCorrectConfiguration)
{
    TestInSeparateProcess([this]() {
        // Given a configuration with one instance specifier provided at default location
        WithConfigAtDefaultPath(config_with_tire_pressure_port_);

        // When implicitly default-initializing the runtime
        auto& runtime = Runtime::getInstance();

        // Then we can resolve this instance identifier
        auto identifiers = runtime.resolve(tire_pressure_port_);
        EXPECT_EQ(identifiers.size(), 1);
    });
}

TEST_F(RuntimeInitializationTest, ConfigurationGetsMergedAndLoadedIfInitialConfigurationHasBeenLoadedEarlier)
{
    TestInSeparateProcess([this]() {
        // Given an initial complete configuration has been loaded earlier
        const auto configuration = runtime::RuntimeConfiguration{config_with_tire_pressure_port_other_};
        Runtime::Initialize(configuration);

        // When loading an add-on configuration with AddConfiguration
        const auto addon_init_result = Runtime::AddConfiguration(runtime::RuntimeConfiguration{config_to_merge_});

        auto& updated_runtime = static_cast<Runtime&>(Runtime::getInstance());

        const RuntimeAttorney attorney{updated_runtime};

        // Then both configurations are loaded and merged into the runtime's configuration
        EXPECT_TRUE(addon_init_result.has_value());
        ExpectConfigurationContainsServiceTypeAndInstance(
            attorney, "/score/ncar/services/TirePressureService", "abc/abc/TirePressurePortOther");
        ExpectConfigurationContainsServiceTypeAndInstance(
            attorney, "/score/ncar/services/TirePressureExtendedService", "abc/abc/TirePressurePort");
    });
}

TEST_F(RuntimeInitializationTest, AddConfigurationFromJsonMergesIntoLoadedConfiguration)
{
    TestInSeparateProcess([this]() {
        // Given an initial complete configuration has been loaded earlier
        const auto configuration = runtime::RuntimeConfiguration{config_with_tire_pressure_port_other_};
        Runtime::Initialize(configuration);

        // and an add-on configuration which is available as an already parsed json object
        const score::json::JsonParser json_parser{};
        auto addon_json = json_parser.FromFile(config_to_merge_);
        ASSERT_TRUE(addon_json.has_value());

        // When loading the add-on configuration with AddConfiguration(json::Any)
        const auto addon_init_result = Runtime::AddConfiguration(std::move(addon_json).value());

        auto& updated_runtime = static_cast<Runtime&>(Runtime::getInstance());

        const RuntimeAttorney attorney{updated_runtime};

        // Then both configurations are loaded and merged into the runtime's configuration
        EXPECT_TRUE(addon_init_result.has_value());
        ExpectConfigurationContainsServiceTypeAndInstance(
            attorney, "/score/ncar/services/TirePressureService", "abc/abc/TirePressurePortOther");
        ExpectConfigurationContainsServiceTypeAndInstance(
            attorney, "/score/ncar/services/TirePressureExtendedService", "abc/abc/TirePressurePort");
    });
}

TEST_F(RuntimeInitializationTest, ConcurrentAddonConfigurationInitializationSucceeds)
{
    TestInSeparateProcess([this]() {
        // Given an initial configuration has been loaded
        const auto configuration = runtime::RuntimeConfiguration{config_with_tire_pressure_port_other_};
        Runtime::Initialize(configuration);

        // When two threads concurrently add non-conflicting addon configurations
        std::optional<Result<void>> result_thread_1{};
        std::optional<Result<void>> result_thread_2{};

        std::thread thread_1{[&result_thread_1, this]() {
            result_thread_1 = Runtime::AddConfiguration(runtime::RuntimeConfiguration{config_to_merge_});
        }};

        std::thread thread_2{[&result_thread_2, this]() {
            result_thread_2 = Runtime::AddConfiguration(runtime::RuntimeConfiguration{config_to_merge_second_});
        }};

        thread_1.join();
        thread_2.join();

        // Then both addon configurations are successfully merged
        ASSERT_TRUE(result_thread_1.has_value());
        ASSERT_TRUE(result_thread_2.has_value());
        EXPECT_TRUE(result_thread_1->has_value());
        EXPECT_TRUE(result_thread_2->has_value());

        auto& runtime = static_cast<Runtime&>(Runtime::getInstance());
        const RuntimeAttorney attorney{runtime};

        // And all three configurations (initial + 2 addons) are present
        ExpectConfigurationContainsServiceTypeAndInstance(
            attorney, "/score/ncar/services/TirePressureService", "abc/abc/TirePressurePortOther");
        ExpectConfigurationContainsServiceTypeAndInstance(
            attorney, "/score/ncar/services/TirePressureExtendedService", "abc/abc/TirePressurePort");
        ExpectConfigurationContainsServiceTypeAndInstance(
            attorney, "/score/ncar/services/BrakePressureService", "abc/abc/BrakePressurePort");
    });
}

using RuntimeInitializationDeathTest = RuntimeInitializationTest;
TEST_F(RuntimeInitializationDeathTest, InitializationFailsIfNoAppConfigurationHasBeenLoadedYet)
{
    // EXPECT_DEATH forks a child process and GTest only allows one stderr capturer at a time
    tested_in_separate_process_ = true;

    EXPECT_DEATH(
        {
            // Given no configuration has been loaded
            const auto runtime_configuration = runtime::RuntimeConfiguration{config_with_tire_pressure_port_};
            // When loading an add-on configuration via AddConfiguration()
            std::ignore = Runtime::AddConfiguration(runtime_configuration);
            // Then the process terminates via std::terminate()
        },
        ".*");
}

TEST_F(RuntimeInitializationDeathTest, AddOnConfigurationInitializationFailsIfMergingTheConfigurationFails)
{
    // EXPECT_DEATH forks a child process and GTest only allows one stderr capturer at a time
    tested_in_separate_process_ = true;

    EXPECT_DEATH(
        {
            // Given an add-on configuration has been loaded, and it is being locked by accessing the Runtime instance
            const auto runtime_configuration = runtime::RuntimeConfiguration{config_with_tire_pressure_port_};
            Runtime::Initialize(runtime_configuration);
            std::ignore = static_cast<Runtime&>(Runtime::getInstance());
            // When loading the same configuration via AddConfiguration()
            const auto add_on_configuration = runtime::RuntimeConfiguration{config_with_tire_pressure_port_};
            std::ignore = Runtime::AddConfiguration(add_on_configuration);
            // Then the process terminates via std::terminate() because there is a clash of service identifiers
        },
        ".*");
}

TEST_F(RuntimeInitializationDeathTest, InitializationFailsIfConfigurationValidationFails)
{
    // EXPECT_DEATH forks a child process and GTest only allows one stderr capturer at a time
    tested_in_separate_process_ = true;

    EXPECT_DEATH(
        {
            // Given a configuration which fails the validation: it contains a service instance with ASIL-B, but the
            // process ASIL level defaults to QM since the configuration has no global section
            const auto runtime_configuration = runtime::RuntimeConfiguration{config_to_merge_};
            // When initializing the runtime with this configuration
            Runtime::Initialize(runtime_configuration);
            // Then the process terminates because the configuration validation fails
        },
        ".*");
}

TEST_F(RuntimeInitializationDeathTest, AddOnConfigurationInitializationFailsIfValidationOfMergedConfigurationFails)
{
    // EXPECT_DEATH forks a child process and GTest only allows one stderr capturer at a time
    tested_in_separate_process_ = true;

    EXPECT_DEATH(
        {
            // Given a valid configuration has been loaded
            const auto runtime_configuration = runtime::RuntimeConfiguration{config_with_tire_pressure_port_};
            Runtime::Initialize(runtime_configuration);
            // and an add-on configuration which contains a service instance referencing a service type that is not
            // configured
            const score::json::JsonParser json_parser{};
            auto add_on_json = json_parser.FromBuffer(R"({
                "serviceTypes": [],
                "serviceInstances": [{
                    "instanceSpecifier": "abc/abc/UnknownServiceTypePort",
                    "serviceTypeName": "/score/ncar/services/UnknownService",
                    "version": {"major": 12, "minor": 34},
                    "instances": [{
                        "instanceId": 5678,
                        "asil-level": "QM",
                        "binding": "SHM"
                    }]
                }]
            })");
            ASSERT_TRUE(add_on_json.has_value());
            // When loading the add-on configuration via AddConfiguration()
            std::ignore = Runtime::AddConfiguration(std::move(add_on_json).value());
            // Then the process terminates because the validation of the merged configuration fails
        },
        ".*");
}

using RuntimeTest = RuntimeSingleTestPerProcessFixture;

TEST_F(RuntimeTest, CannotResolveUnknownInstanceSpecifier)
{
    RecordProperty("Verifies", "SCR-6221480, SCR-21781439");
    RecordProperty("Description", "InstanceSpecifier resolution can not retrieve wrong InstanceIdentifier.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    TestInSeparateProcess([this]() {
        // Given aconfiguration without the tire_pressure_port_other_ instance specifier
        WithConfigAtDefaultPath(config_with_tire_pressure_port_);

        // When resolving this instance specifier
        auto identifiers = Runtime::getInstance().resolve(tire_pressure_port_other_);

        // Then no instance identifiers are returned
        EXPECT_TRUE(identifiers.empty());
    });
}

TEST_F(RuntimeTest, CanRetrieveConfiguredBinding)
{
    TestInSeparateProcess([this]() {
        // Given a configuration, which contains lola bindings
        WithConfigAtDefaultPath(config_with_tire_pressure_port_);

        // When retrieving the lola binding
        const auto* unit = Runtime::getInstance().GetBindingRuntime(BindingType::kLoLa);

        // Then the lola binding can be retrieved
        EXPECT_NE(unit, nullptr);
    });
}

TEST_F(RuntimeTest, CannotRetrieveUnconfiguredBinding)
{
    TestInSeparateProcess([this]() {
        // Given a configuration, which does not contain Fake bindings
        WithConfigAtDefaultPath(config_with_tire_pressure_port_);

        // When retrieving the fake binding
        const auto* unit = Runtime::getInstance().GetBindingRuntime(BindingType::kFake);

        // Then no fake binding can be retrieved
        EXPECT_EQ(unit, nullptr);
    });
}

TEST_F(RuntimeTest, HandleTypeContainsEventsSpecifiedInConfiguration)
{
    RecordProperty("lobster-tracing", "Communication.EventListSource");
    RecordProperty("Description",
                   "A HandleType containing the events in the Lola configuration file can be created from the "
                   "configuration file.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    TestInSeparateProcess([this]() {
        // Given a configuration with an instance specifier
        WithConfigAtDefaultPath(config_with_tire_pressure_port_);

        // When creating a handle from the InstanceSpecifier
        auto identifiers = Runtime::getInstance().resolve(tire_pressure_port_);
        ASSERT_EQ(identifiers.size(), 1);
        auto handle_type = make_HandleType(identifiers[0]);
        const auto event_name_list = GetEventNameListFromHandle(handle_type);

        // Then the handle will contain the events specified in the configuration.
        ASSERT_EQ(event_name_list.size(), 1);
        EXPECT_THAT(event_name_list, ::testing::Contains("CurrentPressureFrontLeft"));
    });
}

TEST_F(RuntimeTest, TracingIsDisabledWhenTraceFilterConfigPathIsInvalid)
{
    RecordProperty("Verifies", "SCR-18159104");
    RecordProperty("Description",
                   "Checks that tracing is disabled (indicated by lack of tracing runtime) when TraceFilterConfig path "
                   "does not point to a valid tracing configuration.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    TestInSeparateProcess([]() {
        // Given a configuration file which contains a TraceFilterConfigPath that does not point to a valid tracing
        // configuration
        WithConfigAtDefaultPath(get_path("mw_com_config_invalid_trace_config_path.json"));

        // When implicitly default-initializing the runtime
        score::cpp::ignore = Runtime::getInstance();

        // Then tracing will be disabled
        EXPECT_EQ(Runtime::getInstance().GetTracingRuntime(), nullptr);
    });
}

TEST_F(RuntimeTest, TracingRuntimeIsDisabledWhenTracingDisabledInConfig)
{
    TestInSeparateProcess([]() {
        // Given a configuration with valid and disabled tracing configuration
        WithConfigAtDefaultPath(get_path("mw_com_config_disabled_trace_config.json"));

        // When implicitly default-initializing the runtime
        score::cpp::ignore = Runtime::getInstance();

        // Then tracing will be disabled
        EXPECT_EQ(Runtime::getInstance().GetTracingRuntime(), nullptr);
    });
}

TEST_F(RuntimeTest, TracingRuntimeIsCreatedIfConfiguredCorrectly)
{
    TestInSeparateProcess([]() {
        // Given a configuration with valid and enabled tracing configuration
        auto default_path = get_path("mw_com_config_valid_trace_config.json");
        auto json_path = default_path.find("external") != std::string::npos
                             ? get_path("mw_com_config_valid_trace_config_external.json")
                             : default_path;
        WithConfigAtDefaultPath(json_path);

        // When implicitly default-initializing the runtime
        score::cpp::ignore = Runtime::getInstance();

        // Then tracing runtime will exist
        EXPECT_NE(Runtime::getInstance().GetTracingRuntime(), nullptr);
    });
}

}  // namespace
}  // namespace score::mw::com::impl
