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
#ifndef SCORE_SOMEIP_SD_DAEMON_SERVICE_MANAGER_LG_SOMEIP_SYSTEM_HEADERS_H
#define SCORE_SOMEIP_SD_DAEMON_SERVICE_MANAGER_LG_SOMEIP_SYSTEM_HEADERS_H

// Some lg-someip headers include these system headers inside the lgsomeip namespace. Include this header before
// any lg-someip header, so that the system headers are already included at global scope.
#if defined(__QNX__)
#include <sys/select.h>
#else
#include <sys/epoll.h>
#include <sys/eventfd.h>
#endif

#endif  // SCORE_SOMEIP_SD_DAEMON_SERVICE_MANAGER_LG_SOMEIP_SYSTEM_HEADERS_H
