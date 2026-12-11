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
#ifndef SCORE_SOMEIP_SD_DAEMON_SERVICE_MANAGER_SERVICE_MANAGER_MOCK_H
#define SCORE_SOMEIP_SD_DAEMON_SERVICE_MANAGER_SERVICE_MANAGER_MOCK_H

#include "score/someip/sd_daemon/service_manager/i_service_manager.h"

#include <gmock/gmock.h>

namespace score::someip::sd_daemon
{

class ServiceManagerMock : public IServiceManager
{
  public:
    MOCK_METHOD(bool, OnInternalMessage, (const std::shared_ptr<lgsomeip::MessageSD>&), (noexcept, override));
    MOCK_METHOD(void, OnDisconnectedApplication, (std::uint16_t), (noexcept, override));
};

}  // namespace score::someip::sd_daemon

#endif  // SCORE_SOMEIP_SD_DAEMON_SERVICE_MANAGER_SERVICE_MANAGER_MOCK_H
