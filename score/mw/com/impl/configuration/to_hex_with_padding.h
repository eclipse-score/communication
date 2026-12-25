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
#ifndef SCORE_MW_COM_IMPL_CONFIGURATION_TO_HEX_WITH_PADDING_H
#define SCORE_MW_COM_IMPL_CONFIGURATION_TO_HEX_WITH_PADDING_H

#include <cstdint>
#include <string>

namespace score::mw::com::impl
{
std::string to_hex_with_padding(std::uint32_t value, std::uint32_t minimum_string_size);
}

#endif  // SCORE_MW_COM_IMPL_CONFIGURATION_TO_HEX_WITH_PADDING_H
