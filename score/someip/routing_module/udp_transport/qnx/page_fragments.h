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
#ifndef SCORE_SOMEIP_ROUTING_MODULE_UDP_TRANSPORT_QNX_PAGE_FRAGMENTS_H
#define SCORE_SOMEIP_ROUTING_MODULE_UDP_TRANSPORT_QNX_PAGE_FRAGMENTS_H

#include <stdint.h>

static inline unsigned int someip_qnx_page_fragment_size(uintptr_t address,
                                                         unsigned int remaining,
                                                         unsigned int page_size)
{
    if ((remaining == 0U) || (page_size == 0U))
    {
        return 0U;
    }
    const unsigned int page_offset = (unsigned int)(address % page_size);
    const unsigned int bytes_to_page_end = page_size - page_offset;
    return (remaining < bytes_to_page_end) ? remaining : bytes_to_page_end;
}

#endif /* SCORE_SOMEIP_ROUTING_MODULE_UDP_TRANSPORT_QNX_PAGE_FRAGMENTS_H */
