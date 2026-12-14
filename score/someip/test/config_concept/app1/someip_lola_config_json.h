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
#ifndef SCORE_SOMEIP_TEST_CONFIG_CONCEPT_APP1_SOMEIP_LOLA_CONFIG_JSON_H
#define SCORE_SOMEIP_TEST_CONFIG_CONCEPT_APP1_SOMEIP_LOLA_CONFIG_JSON_H

#include <string_view>

namespace score::someip::config_concept::app1
{

/// SOME/IP LoLa configuration of App1, to be generated from the ECU model and someip_config.h (written by hand for
/// now). Tx: provides event_A (service 0x1001, event 0x8001) with kTxSampleSlots and kTxMaxSubscribers.
/// Rx: consumes event_B (service 0x2002, event 0x8002), whose slots are configured by the routing module.
constexpr std::string_view kSomeipLolaConfigJson{R"json({
  "serviceTypes": [{
    "serviceTypeName": "/someip/1001",
    "version": {"major": 1, "minor": 0},
    "bindings": [{
      "binding": "SHM",
      "serviceId": 4097,
      "events": [{"eventName": "event_8001", "eventId": 1}]
    }]
  }, {
    "serviceTypeName": "/someip/2002",
    "version": {"major": 1, "minor": 0},
    "bindings": [{
      "binding": "SHM",
      "serviceId": 8194,
      "events": [{"eventName": "event_8002", "eventId": 1}]
    }]
  }],
  "serviceInstances": [{
    "instanceSpecifier": "someip/1001/0001",
    "serviceTypeName": "/someip/1001",
    "version": {"major": 1, "minor": 0},
    "instances": [{
      "instanceId": 1,
      "asil-level": "QM",
      "binding": "SHM",
      "events": [{"eventName": "event_8001", "numberOfSampleSlots": 4, "maxSubscribers": 1, "enforceMaxSamples": true}]
    }]
  }, {
    "instanceSpecifier": "someip/2002/0001",
    "serviceTypeName": "/someip/2002",
    "version": {"major": 1, "minor": 0},
    "instances": [{
      "instanceId": 1,
      "asil-level": "QM",
      "binding": "SHM",
      "events": [{"eventName": "event_8002"}]
    }]
  }]
})json"};

}  // namespace score::someip::config_concept::app1

#endif  // SCORE_SOMEIP_TEST_CONFIG_CONCEPT_APP1_SOMEIP_LOLA_CONFIG_JSON_H
