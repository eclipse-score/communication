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
#ifndef SCORE_MW_COM_IMPL_SERIALIZATION_SERIALIZER_DELETER_H
#define SCORE_MW_COM_IMPL_SERIALIZATION_SERIALIZER_DELETER_H

#include "score/mw/com/impl/serialization/i_serializer.h"
#include "score/mw/com/impl/serialization/serializer_abi.h"

#include <memory>
#include <utility>

namespace score::mw::com::impl::serialization::detail
{

/// \brief Destroys a serializer in the library that created it, then releases the library.
/// \details The deleter is stored inside the unique_ptr, so the reference to the library is dropped only after
///          the library has run the destructor of the serializer. The library cannot be unloaded while a
///          serializer created from it is alive.
class SerializerDeleter final
{
  public:
    SerializerDeleter(std::shared_ptr<void> library, const DestroySerializerFn destroy) noexcept
        : library_{std::move(library)}, destroy_{destroy}
    {
    }

    void operator()(ISerializer* const serializer) const noexcept
    {
        destroy_(serializer);
    }

  private:
    std::shared_ptr<void> library_;
    DestroySerializerFn destroy_;
};

using SerializerPtr = std::unique_ptr<ISerializer, SerializerDeleter>;

}  // namespace score::mw::com::impl::serialization::detail

#endif  // SCORE_MW_COM_IMPL_SERIALIZATION_SERIALIZER_DELETER_H
