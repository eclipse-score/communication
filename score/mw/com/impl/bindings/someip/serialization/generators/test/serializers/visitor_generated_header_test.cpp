/*******************************************************************************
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
 *******************************************************************************/

#include "datatype_headers/example/Types/ArrayChoice.h"
#include "datatype_headers/example/Types/PublicState.h"
#include "datatype_visitors/example/Types/CurrentState.h"
#include "datatype_visitors/example/Types/State.h"

#include "static_reflection_with_serialization/visitor/visit.h"

#include <string_view>
#include <tuple>
#include <type_traits>

namespace visitor_test
{

struct CollectMembers
{
};

template <typename Struct, typename... Members>
auto visit_as_struct(CollectMembers, Struct&, Members&... members)
{
    return std::tie(members...);
}

}  // namespace visitor_test

using CurrentDescription = score::common::visitor::struct_visitable<example::Types::CurrentState>;
using VersionDescription = score::common::visitor::struct_visitable<example::Shared::Version>;
using AliasDescription = score::common::visitor::struct_visitable<example::Types::PublicState>;

static_assert(CurrentDescription::fields == 6);
static_assert(std::string_view{CurrentDescription::field_name(0)} == "sequence");
static_assert(std::string_view{CurrentDescription::field_name(3)} == "count");
static_assert(std::string_view{CurrentDescription::field_name(5)} == "version");
static_assert(VersionDescription::fields == 2);
static_assert(std::string_view{VersionDescription::field_name(0)} == "major");
static_assert(std::string_view{VersionDescription::field_name(1)} == "minor");
static_assert(AliasDescription::fields == 5);

int main()
{
    example::Types::CurrentState current{};
    auto members = score::common::visitor::visit(visitor_test::CollectMembers{}, current);
    static_assert(std::tuple_size_v<decltype(members)> == 6);
    if (&std::get<0>(members) != &current.sequence || &std::get<5>(members) != &current.version)
    {
        return 1;
    }
    std::get<3>(members) = 42;
    auto nested = score::common::visitor::visit(visitor_test::CollectMembers{}, std::get<5>(members));
    std::get<0>(nested) = 7;
    std::get<1>(nested) = 9;

    const example::Types::CurrentState& constant = current;
    auto constant_members = score::common::visitor::visit(visitor_test::CollectMembers{}, constant);
    static_assert(std::is_const_v<std::remove_reference_t<decltype(std::get<0>(constant_members))>>);

    example::Types::PublicState alias{};
    auto alias_members = score::common::visitor::visit(visitor_test::CollectMembers{}, alias);
    std::get<0>(alias_members) = true;

    example::Types::ArrayChoice array_choice{};
    array_choice.emplace<3>();
    auto& array = std::get<3>(array_choice);
    array.resize(1);
    auto array_members = score::common::visitor::visit(visitor_test::CollectMembers{}, array[0]);
    std::get<2>(array_members) = 11;

    return current.count == 42 && current.version.major == 7 && current.version.minor == 9 &&
                   std::get<3>(constant_members) == 42 && alias.enabled && array[0].count == 11
               ? 0
               : 1;
}
