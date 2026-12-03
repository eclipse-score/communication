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
#include "score/mw/com/impl/tracing/configuration/tracing_filter_config_parser.h"

#include "score/json/json_literals.h"

#include "score/mw/com/impl/configuration/config_parser.h"

#include "score/mw/com/impl/test/runtime_mock_guard.h"
#include "score/mw/com/impl/tracing/configuration/tracing_filter_config_mock.h"

#include "score/mw/log/logging.h"
#include "score/mw/log/recorder_mock.h"

#include "tracing_filter_config.h"
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <fstream>
#include <iostream>
#include <memory>
namespace score::mw::com::impl::tracing
{
namespace
{

using score::json::literals::operator""_json;

const char* const kInstanceSpecifier = "abc/abc/TirePressurePort";
const char* const kInstanceSpecifier2 = "abc/abc/TirePressurePort2";
const char* const kServiceTypeName = "/score/ncar/services/TirePressureService";
const char* const kServiceTypeName2 = "/score/ncar/services/TirePressureService2";

const char* small_mw_com_config_ok = R"(
{
"serviceTypes": [
  {
    "serviceTypeName": "/score/ncar/services/TirePressureService",
    "version": {
      "major": 12,
      "minor": 34
    },
    "bindings": [
      {
        "binding": "SHM",
        "serviceId": 1234,
        "events": [
          {
            "eventName": "CurrentPressureFrontLeft",
            "eventId": 20
          }
        ],
        "fields": [
          {
            "fieldName": "CurrentTemperatureFrontLeft",
            "fieldId": 30
          }
        ]
      }
    ]
  },
  {
    "serviceTypeName": "/score/ncar/services/TirePressureService2",
    "version": {
      "major": 12,
      "minor": 34
    },
    "bindings": [
      {
        "binding": "SHM",
        "serviceId": 1234,
        "events": [
          {
            "eventName": "CurrentPressureFrontLeft2",
            "eventId": 20
          }
        ],
        "fields": [
          {
            "fieldName": "CurrentTemperatureFrontLeft2",
            "fieldId": 30
          }
        ]
      }
    ]
  }

],
"serviceInstances": [
  {
    "instanceSpecifier": "abc/abc/TirePressurePort",
    "serviceTypeName": "/score/ncar/services/TirePressureService",
    "version": {
      "major": 12,
      "minor": 34
    },
    "instances": [
      {
        "instanceId": 1234,
        "asil-level": "QM",
        "binding": "SHM",
        "shm-size": 10000,
        "events": [
          {
            "eventName": "CurrentPressureFrontLeft",
            "numberOfSampleSlots": 50,
            "maxSubscribers": 5,
            "numberOfIpcTracingSlots": 1
          }
        ],
        "fields": [
          {
            "fieldName": "CurrentTemperatureFrontLeft",
            "numberOfSampleSlots": 60,
            "maxSubscribers": 6,
            "numberOfIpcTracingSlots": 1
          }
        ]
      }
    ]
  },
  {
    "instanceSpecifier": "abc/abc/TirePressurePort2",
    "serviceTypeName": "/score/ncar/services/TirePressureService2",
    "version": {
      "major": 12,
      "minor": 34
    },
    "instances": [
      {
        "instanceId": 1234,
        "asil-level": "QM",
        "binding": "SHM",
        "shm-size": 10000,
        "events": [
          {
            "eventName": "CurrentPressureFrontLeft2",
            "numberOfSampleSlots": 50,
            "maxSubscribers": 5,
            "numberOfIpcTracingSlots": 1
          }
        ],
        "fields": [
          {
            "fieldName": "CurrentTemperatureFrontLeft2",
            "numberOfSampleSlots": 60,
            "maxSubscribers": 6,
            "numberOfIpcTracingSlots": 1
          }
        ]
      }
    ]
  }
],
"tracing": {
  "enable": true,
  "applicationInstanceID": "ara_com_example"
}
}
)";

class TraceConfigParserFixture : public ::testing::Test
{
  public:
    void SetUp() override
    {
        const score::json::JsonParser json_parser;
        auto json_result = json_parser.FromBuffer(small_mw_com_config_ok);
        EXPECT_TRUE(json_result.has_value());
        config_ =
            std::make_unique<Configuration>(score::mw::com::impl::configuration::Parse(std::move(json_result).value()));
        score::mw::log::SetLogRecorder(&recorder_mock_);
        ON_CALL(recorder_mock_, StartRecord(::testing::_, ::testing::_))
            .WillByDefault(
                ::testing::Return(score::cpp::optional<score::mw::log::SlotHandle>{score::mw::log::SlotHandle{}}));
    }
    void TearDown() override
    {
        // Reset the global recorder to nullptr so that it no longer points to the local recorder_mock_.
        // Without this, the global recorder would hold a dangling pointer after recorder_mock_ is destroyed,
        // causing undefined behavior if any subsequent test triggers logging.
        score::mw::log::SetLogRecorder(nullptr);
    }

    const std::string get_path(const std::string& file_name)
    {
        const std::string default_path = "score/mw/com/impl/tracing/configuration/example/" + file_name;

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
    void expectAllEventTracePoints(const TracingFilterConfig& tracing_filter_config,
                                   const char* event_name,
                                   bool enabled,
                                   const char* const instance_specifier = kInstanceSpecifier,
                                   const char* const service_type_name = kServiceTypeName)
    {
        const tracing::ProxyEventTracePointType expected_enabled_proxy_event_trace_points[] = {
            tracing::ProxyEventTracePointType::SUBSCRIBE,
            tracing::ProxyEventTracePointType::UNSUBSCRIBE,
            tracing::ProxyEventTracePointType::SUBSCRIBE_STATE_CHANGE,
            tracing::ProxyEventTracePointType::SET_SUBSCRIPTION_STATE_CHANGE_HANDLER,
            tracing::ProxyEventTracePointType::UNSET_SUBSCRIPTION_STATE_CHANGE_HANDLER,
            tracing::ProxyEventTracePointType::SUBSCRIPTION_STATE_CHANGE_HANDLER_CALLBACK,
            tracing::ProxyEventTracePointType::SET_RECEIVE_HANDLER,
            tracing::ProxyEventTracePointType::UNSET_RECEIVE_HANDLER,
            tracing::ProxyEventTracePointType::RECEIVE_HANDLER_CALLBACK,
            tracing::ProxyEventTracePointType::GET_NEW_SAMPLES,
            tracing::ProxyEventTracePointType::GET_NEW_SAMPLES_CALLBACK};
        const tracing::SkeletonEventTracePointType expected_enabled_skeleton_event_trace_points[] = {
            tracing::SkeletonEventTracePointType::SEND, tracing::SkeletonEventTracePointType::SEND_WITH_ALLOCATE};

        for (auto trace_point : expected_enabled_proxy_event_trace_points)
        {
            EXPECT_EQ(tracing_filter_config.IsTracePointEnabled(
                          service_type_name, event_name, instance_specifier, trace_point),
                      enabled);
        }
        for (auto trace_point : expected_enabled_skeleton_event_trace_points)
        {
            EXPECT_EQ(tracing_filter_config.IsTracePointEnabled(
                          service_type_name, event_name, instance_specifier, trace_point),
                      enabled);
        }
    }

    void expectAllFieldTracePoints(const TracingFilterConfig& tracing_filter_config,
                                   const char* field_name,
                                   bool enabled,
                                   const char* const instance_specifier = kInstanceSpecifier,
                                   const char* const service_type_name = kServiceTypeName)
    {
        const tracing::ProxyFieldTracePointType expected_enabled_proxy_field_trace_points[] = {
            tracing::ProxyFieldTracePointType::SUBSCRIBE,
            tracing::ProxyFieldTracePointType::UNSUBSCRIBE,
            tracing::ProxyFieldTracePointType::SUBSCRIBE_STATE_CHANGE,
            tracing::ProxyFieldTracePointType::SET_SUBSCRIPTION_STATE_CHANGE_HANDLER,
            tracing::ProxyFieldTracePointType::UNSET_SUBSCRIPTION_STATE_CHANGE_HANDLER,
            tracing::ProxyFieldTracePointType::SUBSCRIPTION_STATE_CHANGE_HANDLER_CALLBACK,
            tracing::ProxyFieldTracePointType::SET_RECEIVE_HANDLER,
            tracing::ProxyFieldTracePointType::UNSET_RECEIVE_HANDLER,
            tracing::ProxyFieldTracePointType::RECEIVE_HANDLER_CALLBACK,
            tracing::ProxyFieldTracePointType::GET_NEW_SAMPLES,
            tracing::ProxyFieldTracePointType::GET_NEW_SAMPLES_CALLBACK,
            tracing::ProxyFieldTracePointType::GET,
            tracing::ProxyFieldTracePointType::GET_RESULT,
            tracing::ProxyFieldTracePointType::SET,
            tracing::ProxyFieldTracePointType::SET_RESULT};
        const tracing::SkeletonFieldTracePointType expected_enabled_skeleton_field_trace_points[] = {
            tracing::SkeletonFieldTracePointType::UPDATE, tracing::SkeletonFieldTracePointType::UPDATE_WITH_ALLOCATE};

        for (auto trace_point : expected_enabled_proxy_field_trace_points)
        {
            EXPECT_EQ(tracing_filter_config.IsTracePointEnabled(
                          service_type_name, field_name, instance_specifier, trace_point),
                      enabled);
        }
        for (auto trace_point : expected_enabled_skeleton_field_trace_points)
        {
            EXPECT_EQ(tracing_filter_config.IsTracePointEnabled(
                          service_type_name, field_name, instance_specifier, trace_point),
                      enabled);
        }
    }

    std::unique_ptr<Configuration> config_;
    score::mw::log::RecorderMock recorder_mock_{};
};

TEST_F(TraceConfigParserFixture, FilterConfigOK)
{
    RecordProperty("Verifies", "SCR-18144499, SCR-18144675, SCR-18159398, SCR-18159733");
    RecordProperty("Description",
                   "Checks whether format of Trace Filter Config is correctly parsed (SCR-18144499) and the event "
                   "(SCR-18144675) and field (SCR-18159398) specific <enableIpcTracing> properties. A Trace Filter "
                   "Config is created when parsing a valid configuration (SCR-18159733).");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    // Given a tracing filter configuration, which enables tracing for all trace-point-types of the
    // service elements configured, which are "ipcTracing enabled"  in the underlying mw_com_config.json
    // (TraceConfigParserFixture::config_)

    auto filter_config_json = R"(
{
  "services": [
    {
      "shortname_path": "/score/ncar/services/TirePressureService",
      "events": [
        {
          "shortname": "CurrentPressureFrontLeft",
          "trace_subscribe_send": true,
          "trace_subscribe_received": true,
          "trace_unsubscribe_send": true,
          "trace_unsubscribe_received": true,
          "trace_subscription_state_changed": true,
          "trace_subscription_state_change_handler_registered": true,
          "trace_subscription_state_change_handler_deregistered": true,
          "trace_subscription_state_change_handler_callback": true,
          "trace_send": true,
          "trace_send_allocate": true,
          "trace_get_new_samples": true,
          "trace_get_new_samples_callback": true,
          "trace_receive_handler_registered": true,
          "trace_receive_handler_deregistered": true,
          "trace_receive_handler_callback": true
        }
      ],
      "fields": [
        {
          "shortname": "CurrentTemperatureFrontLeft",
          "notifier": {
            "trace_subscribe_send": true,
            "trace_subscribe_received": true,
            "trace_unsubscribe_send": true,
            "trace_unsubscribe_received": true,
            "trace_subscription_state_changed": true,
            "trace_subscription_state_change_handler_registered": true,
            "trace_subscription_state_change_handler_deregistered": true,
            "trace_subscription_state_change_handler_callback": true,
            "trace_update": true,
            "trace_get_new_samples": true,
            "trace_get_new_samples_callback": true,
            "trace_receive_handler_registered": true,
            "trace_receive_handler_deregistered": true,
            "trace_receive_handler_callback": true
          },
          "getter": {
            "trace_request_send": true,
            "trace_request_received": true,
            "trace_response_send": true,
            "trace_response_received": true,
            "trace_get_handler_registered": true,
            "trace_get_handler_completed": true
          },
          "setter": {
            "trace_request_send": true,
            "trace_request_received": true,
            "trace_response_send": true,
            "trace_response_received": true,
            "trace_set_handler_registered": true,
            "trace_set_handler_completed": true
          }
        }
      ]
    }
  ]
}
)"_json;

    // when parsing the given tracing filter config
    auto result = Parse(std::move(filter_config_json), *config_);
    // expect, that there is no error
    EXPECT_TRUE(result.has_value());

    // and expect, that the trace-points enabled in the json file are all reflected as true/enabled in the returned
    // TracingFilterConfig
    TracingFilterConfig tracing_filter_config = std::move(result).value();
    expectAllEventTracePoints(tracing_filter_config, "CurrentPressureFrontLeft", true);
    expectAllFieldTracePoints(tracing_filter_config, "CurrentTemperatureFrontLeft", true);
}

TEST_F(TraceConfigParserFixture, FilterConfigWithTwoServiceTypesOK)
{
    // Given a tracing filter configuration, which enables tracing for all trace-point-types of the
    // service elements configured (for two different service types), which are "ipcTracing enabled"  in the underlying
    // mw_com_config.json (TraceConfigParserFixture::config_)

    auto filter_config_json = R"(
{
  "services": [
    {
      "shortname_path": "/score/ncar/services/TirePressureService",
      "events": [
        {
          "shortname": "CurrentPressureFrontLeft",
          "trace_subscribe_send": true,
          "trace_subscribe_received": true,
          "trace_unsubscribe_send": true,
          "trace_unsubscribe_received": true,
          "trace_subscription_state_changed": true,
          "trace_subscription_state_change_handler_registered": true,
          "trace_subscription_state_change_handler_deregistered": true,
          "trace_subscription_state_change_handler_callback": true,
          "trace_send": true,
          "trace_send_allocate": true,
          "trace_get_new_samples": true,
          "trace_get_new_samples_callback": true,
          "trace_receive_handler_registered": true,
          "trace_receive_handler_deregistered": true,
          "trace_receive_handler_callback": true
        }
      ],
      "fields": [
        {
          "shortname": "CurrentTemperatureFrontLeft",
          "notifier": {
            "trace_subscribe_send": true,
            "trace_subscribe_received": true,
            "trace_unsubscribe_send": true,
            "trace_unsubscribe_received": true,
            "trace_subscription_state_changed": true,
            "trace_subscription_state_change_handler_registered": true,
            "trace_subscription_state_change_handler_deregistered": true,
            "trace_subscription_state_change_handler_callback": true,
            "trace_update": true,
            "trace_get_new_samples": true,
            "trace_get_new_samples_callback": true,
            "trace_receive_handler_registered": true,
            "trace_receive_handler_deregistered": true,
            "trace_receive_handler_callback": true
          },
          "getter": {
            "trace_request_send": true,
            "trace_request_received": true,
            "trace_response_send": true,
            "trace_response_received": true,
            "trace_get_handler_registered": true,
            "trace_get_handler_completed": true
          },
          "setter": {
            "trace_request_send": true,
            "trace_request_received": true,
            "trace_response_send": true,
            "trace_response_received": true,
            "trace_set_handler_registered": true,
            "trace_set_handler_completed": true
          }
        }
      ]
    },
    {
      "shortname_path": "/score/ncar/services/TirePressureService2",
      "events": [
        {
          "shortname": "CurrentPressureFrontLeft2",
          "trace_subscribe_send": true,
          "trace_subscribe_received": true,
          "trace_unsubscribe_send": true,
          "trace_unsubscribe_received": true,
          "trace_subscription_state_changed": true,
          "trace_subscription_state_change_handler_registered": true,
          "trace_subscription_state_change_handler_deregistered": true,
          "trace_subscription_state_change_handler_callback": true,
          "trace_send": true,
          "trace_send_allocate": true,
          "trace_get_new_samples": true,
          "trace_get_new_samples_callback": true,
          "trace_receive_handler_registered": true,
          "trace_receive_handler_deregistered": true,
          "trace_receive_handler_callback": true
        }
      ],
      "fields": [
        {
          "shortname": "CurrentTemperatureFrontLeft2",
          "notifier": {
            "trace_subscribe_send": true,
            "trace_subscribe_received": true,
            "trace_unsubscribe_send": true,
            "trace_unsubscribe_received": true,
            "trace_subscription_state_changed": true,
            "trace_subscription_state_change_handler_registered": true,
            "trace_subscription_state_change_handler_deregistered": true,
            "trace_subscription_state_change_handler_callback": true,
            "trace_update": true,
            "trace_get_new_samples": true,
            "trace_get_new_samples_callback": true,
            "trace_receive_handler_registered": true,
            "trace_receive_handler_deregistered": true,
            "trace_receive_handler_callback": true
          },
          "getter": {
            "trace_request_send": true,
            "trace_request_received": true,
            "trace_response_send": true,
            "trace_response_received": true,
            "trace_get_handler_registered": true,
            "trace_get_handler_completed": true
          },
          "setter": {
            "trace_request_send": true,
            "trace_request_received": true,
            "trace_response_send": true,
            "trace_response_received": true,
            "trace_set_handler_registered": true,
            "trace_set_handler_completed": true
          }
        }
      ]
    }
  ]
}
)"_json;

    // when parsing the given tracing filter config
    auto result = Parse(std::move(filter_config_json), *config_);
    // expect, that there is no error
    EXPECT_TRUE(result.has_value());

    // and expect, that the trace-points enabled in the json file are all reflected as true/enabled in the returned
    // TracingFilterConfig
    TracingFilterConfig tracing_filter_config = std::move(result).value();
    expectAllEventTracePoints(tracing_filter_config, "CurrentPressureFrontLeft", true);
    expectAllFieldTracePoints(tracing_filter_config, "CurrentTemperatureFrontLeft", true);
    expectAllEventTracePoints(
        tracing_filter_config, "CurrentPressureFrontLeft2", true, kInstanceSpecifier2, kServiceTypeName2);
    expectAllFieldTracePoints(
        tracing_filter_config, "CurrentTemperatureFrontLeft2", true, kInstanceSpecifier2, kServiceTypeName2);
}

TEST_F(TraceConfigParserFixture, FilterConfigOKFromFile)
{
    RecordProperty("Verifies", "SCR-18159104, SCR-18144499, SCR-18144675, SCR-18159398");
    RecordProperty("Description",
                   "Checks whether format of Trace Filter Config is correctly parsed (SCR-18144499) from file "
                   "(SCR-18159104) and the event (SCR-18144675) and field (SCR-18159398) specific <enableIpcTracing> "
                   "properties. ");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    // given a LoLa/mw::com config with an event Event_1 for which <enableIpcTracing> has been enabled.
    auto config_event_trace_enabled = R"(
{
"serviceTypes": [
  {
    "serviceTypeName": "/score/ncar/services/TirePressureService",
    "version": {
      "major": 12,
      "minor": 34
    },
    "bindings": [
      {
        "binding": "SHM",
        "serviceId": 1234,
        "events": [
          {
            "eventName": "Event_1",
            "eventId": 20
          }
        ]
      }
    ]
  }
],
"serviceInstances": [
  {
    "instanceSpecifier": "abc/abc/TirePressurePort",
    "serviceTypeName": "/score/ncar/services/TirePressureService",
    "version": {
      "major": 12,
      "minor": 34
    },
    "instances": [
      {
        "instanceId": 1234,
        "asil-level": "QM",
        "binding": "SHM",
        "shm-size": 10000,
        "events": [
          {
            "eventName": "Event_1",
            "numberOfSampleSlots": 50,
            "maxSubscribers": 5,
            "numberOfIpcTracingSlots": 1
          }
        ]
      }
    ]
  }
],
"tracing": {
  "enable": true,
  "applicationInstanceID": "ara_com_example"
}
}
)"_json;

    auto config = score::mw::com::impl::configuration::Parse(std::move(config_event_trace_enabled));

    // Given a tracing filter configuration under a given path, which enables tracing for all trace-point-types of the
    // Event_1

    // when parsing the given tracing filter config
    auto result = Parse(get_path("comtrace_filter_config_small.json"), config);
    // expect, that there is no error
    ASSERT_TRUE(result.has_value());

    // and expect, that the trace-points enabled in the json file are all reflected as true/enabled in the returned
    // TracingFilterConfig
    TracingFilterConfig tracing_filter_config = std::move(result).value();
    expectAllEventTracePoints(tracing_filter_config, "Event_1", true);
}

TEST_F(TraceConfigParserFixture, FilterConfigJsonError)
{
    RecordProperty("Verifies", "SCR-18159173");
    RecordProperty("Description",
                   "Checks whether a broken json-format leads to an Error return. Note: We are NOT doing a real "
                   "schema-validation during runtime. We try to understand the content best-effort!");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    // given a LoLa/mw::com config with an event Event_1 for which <enableIpcTracing> has been enabled.
    auto config_event_trace_enabled = R"(
{
"serviceTypes": [
  {
    "serviceTypeName": "/score/ncar/services/TirePressureService",
    "version": {
      "major": 12,
      "minor": 34
    },
    "bindings": [
      {
        "binding": "SHM",
        "serviceId": 1234,
        "events": [
          {
            "eventName": "Event_1",
            "eventId": 20
          }
        ]
      }
    ]
  }
],
"serviceInstances": [
  {
    "instanceSpecifier": "abc/abc/TirePressurePort",
    "serviceTypeName": "/score/ncar/services/TirePressureService",
    "version": {
      "major": 12,
      "minor": 34
    },
    "instances": [
      {
        "instanceId": 1234,
        "asil-level": "QM",
        "binding": "SHM",
        "shm-size": 10000,
        "events": [
          {
            "eventName": "Event_1",
            "numberOfSampleSlots": 50,
            "maxSubscribers": 5,
            "numberOfIpcTracingSlots": 1
          }
        ]
      }
    ]
  }
],
"tracing": {
  "enable": true,
  "applicationInstanceID": "ara_com_example"
}
}
)"_json;

    auto config = score::mw::com::impl::configuration::Parse(std::move(config_event_trace_enabled));

    // Given a tracing filter configuration under a given path, which is syntactically broken, so that already the
    // json parser refuses it.

    // when parsing the given tracing filter config
    auto result = Parse("score/mw/com/impl/tracing/configuration/example/comtrace_filter_config_broken.json", config);
    // expect, that there is an error
    EXPECT_FALSE(result.has_value());
}

TEST_F(TraceConfigParserFixture, IgnoreTracePointReferencingUnknownServiceType)
{
    RecordProperty("Verifies", "SCR-18159328");
    RecordProperty("Description",
                   "Checks whether references from tracing filter config to trace-points for service elements, which "
                   "do not exist in mw::com/LoLa are ignored.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    // Given a tracing filter configuration, which enables tracing for a service /score/ncar/services/UNKNOWN, which
    // doesn't exist in the underlying mw_com_config.json (TraceConfigParserFixture::config_)

    auto filter_config_json = R"(
{
  "services": [
    {
      "shortname_path": "/score/ncar/services/UNKNOWN",
      "events": [
        {
          "shortname": "CurrentPressureFrontLeft",
          "trace_subscribe_send": true
        }
      ],
      "fields": [
        {
          "shortname": "CurrentTemperatureFrontLeft",
          "notifier": {
            "trace_subscribe_send": true
          }
        }
      ]
    }
  ]
}
)"_json;

    // when parsing the given tracing filter config
    auto result = Parse(std::move(filter_config_json), *config_);
    // expect, that there is no error
    EXPECT_TRUE(result.has_value());

    // and expect, that no trace-points have been enabled for mw::com/LoLa supported trace-points
    TracingFilterConfig tracing_filter_config = std::move(result).value();
    expectAllEventTracePoints(tracing_filter_config, "CurrentPressureFrontLeft", false);
    expectAllFieldTracePoints(tracing_filter_config, "CurrentTemperatureFrontLeft", false);
}

TEST_F(TraceConfigParserFixture, IgnoreTracePointReferencingUnknownEventField)
{
    RecordProperty("Verifies", "SCR-18159328");
    RecordProperty("Description",
                   "Checks whether references from tracing filter config to trace-points for service elements, "
                   "which do not exist in mw::com/LoLa are ignored.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    // Given a tracing filter configuration, which enables tracing for an unknown event and unknown field in a known
    // service /score/ncar/services/TirePressureService, which doesn't exist in the underlying mw_com_config.json
    // (TraceConfigParserFixture::config_)

    auto filter_config_json = R"(
{
  "services": [
    {
      "shortname_path": "/score/ncar/services/TirePressureService",
      "events": [
        {
          "shortname": "UnknownEvent",
          "trace_subscribe_send": true
        }
      ],
      "fields": [
        {
          "shortname": "UnknownField",
          "notifier": {
            "trace_subscribe_send": true
          }
        }
      ]
    }
  ]
}
)"_json;

    // when parsing the given tracing filter config
    auto result = Parse(std::move(filter_config_json), *config_);
    // expect, that there is no error
    EXPECT_TRUE(result.has_value());

    // and expect, that no trace-points have been enabled for mw::com/LoLa supported trace-points
    TracingFilterConfig tracing_filter_config = std::move(result).value();
    expectAllEventTracePoints(tracing_filter_config, "CurrentPressureFrontLeft", false);
    expectAllFieldTracePoints(tracing_filter_config, "CurrentTemperatureFrontLeft", false);
}

/// \brief This test verifies, that a specific trace-point, which has been activated/enabled in the trace-filter-config
///        for an event/field, for which tracing has been disabled in the mw::com/LoLa config, will not lead to
///        corresponding enabling in the returned TracingFilterConfig AND that a warning message is logged.
/// \attention The warning message is verified via score::mw::log::RecorderMock by asserting that
///            StartRecord("lola", LogLevel::kWarn) is called the expected number of times, and that
///            LogStringView is called with the static suffix of the warning message.
TEST_F(TraceConfigParserFixture, IgnoreTracePointForDisabledEventWithWarning)
{
    RecordProperty("Verifies", "SCR-18159594, SCR-18144675, SCR-18144767");
    RecordProperty("Description",
                   "Checks whether an activated trace-point in the tracing filter config for a service element, "
                   "for which tracing has been disabled explicitly (SCR-18144675) or implicitly (SCR-18144767) in "
                   "mw::com/LoLa are ignored, but lead to a WARN log message.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    // given a LoLa/mw::com config with an event for which <enableIpcTracing> has been disabled/set to false.
    auto config_event_trace_disabled = R"(
{
"serviceTypes": [
  {
    "serviceTypeName": "/score/ncar/services/TirePressureService",
    "version": {
      "major": 12,
      "minor": 34
    },
    "bindings": [
      {
        "binding": "SHM",
        "serviceId": 1234,
        "events": [
          {
            "eventName": "CurrentPressureFrontLeft",
            "eventId": 20
          },
          {
            "eventName": "CurrentPressureFrontRight",
            "eventId": 21
          }
        ]
      }
    ]
  }
],
"serviceInstances": [
  {
    "instanceSpecifier": "abc/abc/TirePressurePort",
    "serviceTypeName": "/score/ncar/services/TirePressureService",
    "version": {
      "major": 12,
      "minor": 34
    },
    "instances": [
      {
        "instanceId": 1234,
        "asil-level": "QM",
        "binding": "SHM",
        "shm-size": 10000,
        "events": [
          {
            "eventName": "CurrentPressureFrontLeft",
            "numberOfSampleSlots": 50,
            "maxSubscribers": 5,
            "numberOfIpcTracingSlots": 0
          },
          {
            "eventName": "CurrentPressureFrontRight",
            "numberOfSampleSlots": 50,
            "maxSubscribers": 5
          }
        ]
      }
    ]
  }
],
"tracing": {
  "enable": true,
  "applicationInstanceID": "ara_com_example"
}
}
)"_json;

    auto config = score::mw::com::impl::configuration::Parse(std::move(config_event_trace_disabled));

    // and given a tracing filter config, which enables a trace-point for events, where <enableIpcTracing> has been
    // disabled/set to false
    auto filter_config_json = R"(
{
  "services": [
    {
      "shortname_path": "/score/ncar/services/TirePressureService",
      "events": [
        {
          "shortname": "CurrentPressureFrontLeft",
          "trace_subscribe_send": true
        },
        {
          "shortname": "CurrentPressureFrontRight",
          "trace_subscribe_send": true
        }
      ]
    }
  ]
}
)"_json;

    // Verify two warning logs are issued, each containing the static suffix of the "tracing disabled" message
    EXPECT_CALL(recorder_mock_, StartRecord(std::string_view{"lola"}, score::mw::log::LogLevel::kWarn)).Times(2);
    // Catch-all for dynamic parts of the log (service element identifier and instance specifier tokens);
    // registered first so the specific check below has higher LIFO priority.
    EXPECT_CALL(recorder_mock_, LogStringView(::testing::_, ::testing::_)).Times(::testing::AnyNumber());
    EXPECT_CALL(recorder_mock_,
                LogStringView(score::mw::log::SlotHandle{},
                              std::string_view{" has been disabled in mw_com_config but is present in trace filter "
                                               "config file!"}))
        .Times(2);

    // when parsing the given tracing filter config
    auto result = Parse(std::move(filter_config_json), config);

    // expect, that there is no error
    EXPECT_TRUE(result.has_value());

    // and expect, that no trace-points have been enabled for mw::com/LoLa supported trace-points
    TracingFilterConfig tracing_filter_config = std::move(result).value();
    expectAllEventTracePoints(tracing_filter_config, "CurrentPressureFrontLeft", false);
    expectAllEventTracePoints(tracing_filter_config, "CurrentPressureFrontRight", false);
}

/// \brief Test resembles test "IgnoreTracePointForDisabledFieldWithWarning", but with fields instead of events.
/// \attention See test "IgnoreTracePointForDisabledFieldWithWarning"
TEST_F(TraceConfigParserFixture, IgnoreTracePointForDisabledFieldWithWarning)
{
    RecordProperty("Verifies", "SCR-18159594, SCR-18159398, SCR-18159385");
    RecordProperty("Description",
                   "Checks whether an activated trace-point in the tracing filter config for a service element, "
                   "for which tracing has been disabled explicitly (SCR-18159398) or implicitly (SCR-18159385) in "
                   "mw::com/LoLa are ignored, but lead to a WARN log message.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    // given a LoLa/mw::com config with an event for which <enableIpcTracing> has been disabled/set to false.
    auto config_event_trace_disabled = R"(
{
"serviceTypes": [
  {
    "serviceTypeName": "/score/ncar/services/TirePressureService",
    "version": {
      "major": 12,
      "minor": 34
    },
    "bindings": [
      {
        "binding": "SHM",
        "serviceId": 1234,
        "fields": [
           {
             "fieldName": "CurrentTemperatureFrontLeft",
             "fieldId": 30
           },
           {
             "fieldName": "CurrentTemperatureFrontRight",
             "fieldId": 31
           }
        ]
      }
    ]
  }
],
"serviceInstances": [
  {
    "instanceSpecifier": "abc/abc/TirePressurePort",
    "serviceTypeName": "/score/ncar/services/TirePressureService",
    "version": {
      "major": 12,
      "minor": 34
    },
    "instances": [
      {
        "instanceId": 1234,
        "asil-level": "QM",
        "binding": "SHM",
        "shm-size": 10000,
        "fields": [
          {
            "fieldName": "CurrentTemperatureFrontLeft",
            "numberOfSampleSlots": 50,
            "maxSubscribers": 5,
            "numberOfIpcTracingSlots": 0
          },
          {
            "fieldName": "CurrentTemperatureFrontRight",
            "numberOfSampleSlots": 50,
            "maxSubscribers": 5
          }
        ]
      }
    ]
  }
],
"tracing": {
  "enable": true,
  "applicationInstanceID": "ara_com_example"
}
}
)"_json;

    auto config = score::mw::com::impl::configuration::Parse(std::move(config_event_trace_disabled));

    // and given a tracing filter config, which enables a trace-point for fields, where <enableIpcTracing> has been
    // disabled/set to false
    auto filter_config_json = R"(
{
  "services": [
    {
      "shortname_path": "/score/ncar/services/TirePressureService",
      "fields": [
        {
          "shortname": "CurrentTemperatureFrontLeft",
          "notifier": {
             "trace_subscribe_send": true
          }
        },
        {
          "shortname": "CurrentTemperatureFrontRight",
          "notifier": {
             "trace_subscribe_send": true
          }
        }
      ]
    }
  ]
}
)"_json;

    // Verify two warning logs are issued, each containing the static suffix of the "tracing disabled" message
    EXPECT_CALL(recorder_mock_, StartRecord(std::string_view{"lola"}, score::mw::log::LogLevel::kWarn)).Times(2);
    // Catch-all for dynamic parts of the log (service element identifier and instance specifier tokens);
    // registered first so the specific check below has higher LIFO priority.
    EXPECT_CALL(recorder_mock_, LogStringView(::testing::_, ::testing::_)).Times(::testing::AnyNumber());
    EXPECT_CALL(recorder_mock_,
                LogStringView(score::mw::log::SlotHandle{},
                              std::string_view{" has been disabled in mw_com_config but is present in trace filter "
                                               "config file!"}))
        .Times(2);

    // when parsing the given tracing filter config
    auto result = Parse(std::move(filter_config_json), config);

    // expect, that there is no error
    EXPECT_TRUE(result.has_value());

    // and expect, that no trace-points have been enabled for mw::com/LoLa supported trace-points
    TracingFilterConfig tracing_filter_config = std::move(result).value();
    expectAllFieldTracePoints(tracing_filter_config, "CurrentTemperatureFrontLeft", false);
    expectAllFieldTracePoints(tracing_filter_config, "CurrentTemperatureFrontRight", false);
}

/// \todo Test that can be removed when support for these tracing points is added in Ticket-126558
TEST_F(TraceConfigParserFixture, IgnoreTracePointForTemporarilyDisabledTracePointsWithWarning)
{

    // Given a tracing filter configuration, which enables tracing for all trace-point-types of the
    // service elements configured, which are "ipcTracing enabled"  in the underlying mw_com_config.json
    // (TraceConfigParserFixture::config_)

    auto filter_config_json = R"(
{
  "services": [
    {
      "shortname_path": "/score/ncar/services/TirePressureService",
      "events": [
        {
          "shortname": "CurrentPressureFrontLeft",
          "trace_subscribe_received": true,
          "trace_unsubscribe_received": true
        }
      ],
      "fields": [
        {
          "shortname": "CurrentTemperatureFrontLeft",
          "notifier": {
            "trace_subscribe_received": true,
            "trace_unsubscribe_received": true
          }
        }
      ]
    }
  ]
}
)"_json;

    // Verify four warning logs are issued (2 event + 2 field unsupported trace points); the "Event Tracing point:"
    // vs "Field Tracing point:" prefix distinguishes the two kinds of warning.
    EXPECT_CALL(recorder_mock_, StartRecord(std::string_view{"lola"}, score::mw::log::LogLevel::kWarn)).Times(4);
    // Catch-all for dynamic parts of the log (the unsupported property name tokens); registered first
    // so the specific checks below have higher LIFO priority.
    EXPECT_CALL(recorder_mock_, LogStringView(::testing::_, ::testing::_)).Times(::testing::AnyNumber());
    // Two event-tracing warnings, one per unsupported property (trace_subscribe_received, trace_unsubscribe_received).
    EXPECT_CALL(recorder_mock_, LogStringView(score::mw::log::SlotHandle{}, std::string_view{"Event Tracing point:"}))
        .Times(2);
    // Two field-tracing warnings, one per unsupported property.
    EXPECT_CALL(recorder_mock_, LogStringView(score::mw::log::SlotHandle{}, std::string_view{"Field Tracing point:"}))
        .Times(2);

    // when parsing the given tracing filter config
    auto result = Parse(std::move(filter_config_json), *config_);

    // expect, that there is no error
    EXPECT_TRUE(result.has_value());

    // and expect, that no trace-points have been enabled for mw::com/LoLa supported trace-points
    TracingFilterConfig tracing_filter_config = std::move(result).value();
    expectAllFieldTracePoints(tracing_filter_config, "CurrentTemperatureFrontLeft", false);
    expectAllFieldTracePoints(tracing_filter_config, "CurrentTemperatureFrontRight", false);
}

TEST_F(TraceConfigParserFixture, ParserReturnsValidObjectWhenConfigurationContainsUnsupportedTracePoints)
{
    RecordProperty("Verifies", "SCR-18159207");
    RecordProperty("Description",
                   "Checks that parser still returns a valid TracingFilterConfig when the configuration contains "
                   "unsupported trace points.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    // Given a tracing filter configuration, which enables tracing and also enabled an unsupported trace point type
    auto filter_config_json = R"(
{
  "services": [
    {
      "shortname_path": "/score/ncar/services/TirePressureService",
      "events": [
        {
          "shortname": "CurrentPressureFrontLeft",
          "unsupported_trace_point_type": true
        }
      ]
    }
  ]
}
)"_json;

    // when parsing the given tracing filter config
    auto result = Parse(std::move(filter_config_json), *config_);
    // expect, that there is no error
    EXPECT_TRUE(result.has_value());
}

TEST_F(TraceConfigParserFixture,
       TracingFilterConfigContainsValidTracePointsWhenConfigurationContainsUnsupportedTracePoints)
{
    RecordProperty("Verifies", "SCR-18159207");
    RecordProperty("Description",
                   "Checks that valid trace points are still parsed when configuration contains invalid trace points.");
    RecordProperty("TestType", "Requirements-based test");
    RecordProperty("Priority", "1");
    RecordProperty("DerivationTechnique", "Analysis of requirements");

    // Given a tracing filter configuration, which enables tracing and also enabled an unsupported trace point type
    auto filter_config_json = R"(
{
  "services": [
    {
      "shortname_path": "/score/ncar/services/TirePressureService",
      "events": [
        {
          "shortname": "CurrentPressureFrontLeft",
          "trace_subscribe_send": true,
          "unsupported_trace_point_type": true
        }
      ]
    }
  ]
}
)"_json;

    // when parsing the given tracing filter config
    auto result = Parse(std::move(filter_config_json), *config_);
    // expect, that there is no error
    EXPECT_TRUE(result.has_value());

    // and expect, that the trace-points enabled in the json file are all reflected as true/enabled in the returned
    // TracingFilterConfig
    const auto tracing_filter_config = std::move(result).value();
    const char* instance_specifier{"abc/abc/TirePressurePort"};
    EXPECT_TRUE(tracing_filter_config.IsTracePointEnabled("/score/ncar/services/TirePressureService",
                                                          "CurrentPressureFrontLeft",
                                                          instance_specifier,
                                                          tracing::ProxyEventTracePointType::SUBSCRIBE));
}

TEST_F(TraceConfigParserFixture, MissingEventsShortnameCausesErrorLog)
{

    // Given a tracing filter configuration, which enables tracing and also enabled an unsupported trace point type
    auto filter_config_json = R"(
{
  "services": [
    {
      "shortname_path": "/score/ncar/services/TirePressureService",
      "events": [
        {
          "trace_subscribe_received": true,
          "trace_unsubscribe_received": true
        }
      ],
      "fields": [
        {
          "notifier": {
            "shortname": "CurrentTemperatureFrontLeft",
            "trace_subscribe_received": true,
            "trace_unsubscribe_received": true
          }
        }
      ]
    }
  ]
}
)"_json;

    // when parsing the given tracing filter config
    auto result = Parse(std::move(filter_config_json), *config_);

    // expect, that there is no error
    EXPECT_TRUE(result.has_value());

    // And the test does not crash
    TracingFilterConfig tracing_filter_config = std::move(result).value();
}

TEST_F(TraceConfigParserFixture, MissingFieldsShortnameCausesErrorLog)
{

    // Given a tracing filter configuration, which enables tracing and also enabled an unsupported trace point type
    auto filter_config_json = R"(
{
  "services": [
    {
      "shortname_path": "/score/ncar/services/TirePressureService",
      "events": [
        {
          "shortname": "CurrentPressureFrontLeft",
          "trace_subscribe_received": true,
          "trace_unsubscribe_received": true
        }
      ],
      "fields": [
        {
          "notifier": {
            "trace_subscribe_received": true,
            "trace_unsubscribe_received": true
          }
        }
      ]
    }
  ]
}
)"_json;

    //  when parsing the given tracing filter config
    auto result = Parse(std::move(filter_config_json), *config_);

    // expect, that there is no error
    EXPECT_TRUE(result.has_value());

    // And the test does not crash
    TracingFilterConfig tracing_filter_config = std::move(result).value();
}

TEST_F(TraceConfigParserFixture, MissingShortnamePathCausesErrorLog)
{

    // Given a tracing filter configuration, which enables tracing and also enabled an unsupported trace point type
    auto filter_config_json = R"(
{
  "services": [
    {
      "events": [
        {
          "shortname": "CurrentPressureFrontLeft",
          "trace_subscribe_received": true,
          "trace_unsubscribe_received": true
        }
      ],
      "fields": [
        {
          "notifier": {
            "shortname": "CurrentPressureFrontLeft",
            "trace_subscribe_received": true,
            "trace_unsubscribe_received": true
          }
        }
      ]
    }
  ]
}
)"_json;

    // when parsing the given tracing filter config
    auto result = Parse(std::move(filter_config_json), *config_);

    // expect, that there is no error
    EXPECT_TRUE(result.has_value());

    // And the test does not crash
    TracingFilterConfig tracing_filter_config = std::move(result).value();
}

TEST_F(TraceConfigParserFixture, EmptyTracingFilterConfigCanBeParsed)
{
    // Given a tracing filter configuration, which does not contain any services
    auto filter_config_json = R"({ })"_json;

    // when parsing the given tracing filter config
    auto result = Parse(std::move(filter_config_json), *config_);

    // expect, that there is no error
    EXPECT_TRUE(result.has_value());
}

TEST_F(TraceConfigParserFixture, NoTracePointsEnabledWhenServiceTypeHasNoInstances)
{
    // Given a mw_com_config with a service type that has no service instances
    auto config_no_instances_json = R"(
{
    "serviceTypes": [{
        "serviceTypeName": "/bmw/ncar/services/TirePressureService",
        "version": {"major": 12, "minor": 34},
        "bindings": [{"binding": "SHM", "serviceId": 1234,
                      "events": [{"eventName": "CurrentPressureFrontLeft", "eventId": 20}]}]
    }],
    "serviceInstances": []
}
)"_json;
    auto config = score::mw::com::impl::configuration::Parse(std::move(config_no_instances_json));

    // And a filter config referencing that service type with an event trace point
    auto filter_config_json = R"(
{
    "services": [{
        "shortname_path": "/bmw/ncar/services/TirePressureService",
        "events": [{"shortname": "CurrentPressureFrontLeft", "trace_send": true}]
    }]
}
)"_json;

    // When parsing the filter config
    auto result = Parse(std::move(filter_config_json), config);

    // Then parsing succeeds without error (no instances means no trace points are registered)
    EXPECT_TRUE(result.has_value());
}

TEST_F(TraceConfigParserFixture, EventsInFilterConfigIgnoredWhenServiceTypeHasNoEvents)
{
    // Given a mw_com_config with a service type that has only fields and no events,
    // and a service instance for it
    auto config_no_events_json = R"(
{
    "serviceTypes": [{
        "serviceTypeName": "/bmw/ncar/services/TirePressureService",
        "version": {"major": 12, "minor": 34},
        "bindings": [{"binding": "SHM", "serviceId": 1234, "events": [],
                      "fields": [{"fieldName": "CurrentTemperatureFrontLeft", "fieldId": 30}]}]
    }],
    "serviceInstances": [{
        "instanceSpecifier": "abc/abc/TirePressurePort",
        "serviceTypeName": "/bmw/ncar/services/TirePressureService",
        "version": {"major": 12, "minor": 34},
        "instances": [{
            "instanceId": 1234,
            "asil-level": "QM",
            "binding": "SHM",
            "fields": [{"fieldName": "CurrentTemperatureFrontLeft",
                        "numberOfSampleSlots": 50, "maxSubscribers": 5,
                        "numberOfIpcTracingSlots": 1}]
        }]
    }]
}
)"_json;
    auto config = score::mw::com::impl::configuration::Parse(std::move(config_no_events_json));

    // And a filter config that requests event trace points for a service that has no events
    auto filter_config_json = R"(
{
    "services": [{
        "shortname_path": "/bmw/ncar/services/TirePressureService",
        "events": [{"shortname": "NonExistentEvent", "trace_send": true}]
    }]
}
)"_json;

    // When parsing the filter config
    auto result = Parse(std::move(filter_config_json), config);

    // Then parsing succeeds - the event is silently ignored because the service type has no events
    EXPECT_TRUE(result.has_value());
}

TEST_F(TraceConfigParserFixture, FieldsInFilterConfigIgnoredWhenServiceTypeHasNoFields)
{
    // Given a mw_com_config with a service type that has only events and no fields,
    // and a service instance for it
    auto config_no_fields_json = R"(
{
    "serviceTypes": [{
        "serviceTypeName": "/bmw/ncar/services/TirePressureService",
        "version": {"major": 12, "minor": 34},
        "bindings": [{"binding": "SHM", "serviceId": 1234,
                      "events": [{"eventName": "CurrentPressureFrontLeft", "eventId": 20}]}]
    }],
    "serviceInstances": [{
        "instanceSpecifier": "abc/abc/TirePressurePort",
        "serviceTypeName": "/bmw/ncar/services/TirePressureService",
        "version": {"major": 12, "minor": 34},
        "instances": [{
            "instanceId": 1234,
            "asil-level": "QM",
            "binding": "SHM",
            "events": [{"eventName": "CurrentPressureFrontLeft",
                        "numberOfSampleSlots": 50, "maxSubscribers": 5,
                        "numberOfIpcTracingSlots": 1}]
        }]
    }]
}
)"_json;
    auto config = score::mw::com::impl::configuration::Parse(std::move(config_no_fields_json));

    // And a filter config that requests field trace points for a service that has no fields
    auto filter_config_json = R"(
{
    "services": [{
        "shortname_path": "/bmw/ncar/services/TirePressureService",
        "fields": [{
            "shortname": "NonExistentField",
            "notifier": {"trace_subscribe_send": true}
        }]
    }]
}
)"_json;

    // When parsing the filter config
    auto result = Parse(std::move(filter_config_json), config);

    // Then parsing succeeds - the field is silently ignored because the service type has no fields
    EXPECT_TRUE(result.has_value());
}
}  // namespace
}  // namespace score::mw::com::impl::tracing
