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
#include "score/mw/com/impl/serialization/typed_serializer.h"

#include "score/mw/com/impl/serialization/serializer_errc.h"

namespace score::mw::com::impl::serialization
{

namespace detail
{

score::result::Error TranslateLibraryError(const score::result::Error& library_error) noexcept
{
    const auto code = static_cast<SerializerErrc>(*library_error);
    switch (code)
    {
        case SerializerErrc::kBufferTooSmall:
        case SerializerErrc::kBufferTooLarge:
        case SerializerErrc::kDeserializationFailed:
        case SerializerErrc::kInvalidArgument:
        case SerializerErrc::kInternalError:
            return MakeError(code);
        case SerializerErrc::kCreationFailed:
        case SerializerErrc::kIncompatibleLibrary:
        default:
            break;
    }
    return MakeError(SerializerErrc::kInternalError);
}

}  // namespace detail

}  // namespace score::mw::com::impl::serialization
