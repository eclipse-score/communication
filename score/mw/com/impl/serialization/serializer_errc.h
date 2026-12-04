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
#ifndef SCORE_MW_COM_IMPL_SERIALIZATION_SERIALIZER_ERRC_H
#define SCORE_MW_COM_IMPL_SERIALIZATION_SERIALIZER_ERRC_H

#include "score/result/result.h"

#include <string_view>

namespace score::mw::com::impl::serialization
{

/// \brief Error codes returned by SOME/IP serializer operations.
enum class SerializerErrc : score::result::ErrorCode
{
    kBufferTooSmall = 1,
    kBufferTooLarge,
    kDeserializationFailed,
    kCreationFailed,
    kInvalidArgument,
    kInternalError,
    /// Reported by mw::com when a loaded library does not match this build; never returned by a library.
    kIncompatibleLibrary,
};

score::result::Error MakeError(const SerializerErrc code, const std::string_view message = "");

}  // namespace score::mw::com::impl::serialization

#endif  // SCORE_MW_COM_IMPL_SERIALIZATION_SERIALIZER_ERRC_H
