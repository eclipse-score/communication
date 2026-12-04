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
#include "score/mw/com/impl/serialization/serializer_library.h"
#include "score/mw/com/impl/serialization/serializer_errc.h"

#include <gtest/gtest.h>

namespace score::mw::com::impl::serialization
{
namespace
{

TEST(SerializerLibraryTest, OpeningAMissingLibraryFails)
{
    // Given the path of a library that does not exist
    // When opening the library
    const auto library = SerializerLibrary::Open("/nonexistent/libmwcom_serializer_missing.so");

    // Then opening fails with a creation failed error
    ASSERT_FALSE(library.has_value());
    EXPECT_EQ(library.error(), MakeError(SerializerErrc::kCreationFailed));
}

}  // namespace
}  // namespace score::mw::com::impl::serialization
