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

#include "datatype_headers/Telemetry/changed_first_Event.h"
#include "datatype_headers/Telemetry/countChanged_Event.h"
#include "datatype_headers/Telemetry/exchange_first_MethodRequest.h"
#include "datatype_headers/Telemetry/exchange_first_MethodResponse.h"
#include "datatype_headers/Telemetry/inlineFixedSamples1_FieldArray.h"
#include "datatype_headers/Telemetry/inlineFixedSamples2_FieldArray.h"
#include "datatype_headers/Telemetry/inlineFixedSamples4_FieldArray.h"
#include "datatype_headers/Telemetry/inlineSamples1_FieldArray.h"
#include "datatype_headers/Telemetry/inlineSamples2_FieldArray.h"
#include "datatype_headers/Telemetry/inlineSamples4_FieldArray.h"
#include "datatype_headers/Telemetry/itemsChanged_Event.h"
#include "datatype_headers/Telemetry/notify_MethodRequest.h"
#include "datatype_headers/example/serialization/ArrayPayload1.h"
#include "datatype_headers/example/serialization/ArrayPayload2.h"
#include "datatype_headers/example/serialization/ArrayPayload4.h"
#include "datatype_headers/example/serialization/FixedArrayPayload1.h"
#include "datatype_headers/example/serialization/FixedArrayPayload2.h"
#include "datatype_headers/example/serialization/FixedArrayPayload4.h"
#include "datatype_headers/example/serialization/FixedOctets1.h"
#include "datatype_headers/example/serialization/FixedOctets2.h"
#include "datatype_headers/example/serialization/FixedOctets4.h"
#include "datatype_headers/example/serialization/Octets1.h"
#include "datatype_headers/example/serialization/Octets2.h"
#include "datatype_headers/example/serialization/Octets4.h"
#include "datatype_headers/example/serialization/Payload.h"
#include "datatype_headers/example/serialization/StringPayload.h"
#include "datatype_headers/example/serialization/Texts1.h"
#include "datatype_visitors/example/serialization/StringPayload.h"
#include "score/mw/com/impl/bindings/someip/serialization/generators/test/serializers/franca_payload.h"
#include "score/mw/com/impl/bindings/someip/serialization/generators/test/serializers/franca_serializer_test_suffixes.h"
#include "score/mw/com/impl/bindings/someip/serialization/generators/test/serializers/serializer_test_suffixes.h"
#include "score/mw/com/impl/bindings/someip/serialization/strategy/someip_strategy.h"
#include "score/mw/com/impl/serialization/serializer_errc.h"
#include "score/mw/com/impl/serialization/serializer_library.h"
#include "score/serialization/serializer.h"
#include "someip/serialization/layout_configs.h"
#include "someip/serialization/layouts/builtin_datatypes/string.h"
#include "someip/serialization/layouts/complex_datatypes/example/serialization/StringPayload.h"
#include "someip/serialization/layouts/complex_datatypes/example/serialization/Texts1.h"
#include "someip/serialization/layouts/complex_datatypes/example/serialization/Texts2.h"
#include "someip/serialization/layouts/complex_datatypes/example/serialization/Texts4.h"

#include <dlfcn.h>
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace api = score::mw::com::impl::serialization;
namespace strategy = score::mw::com::impl::someip::serialization;
namespace fixture = serializer_fixture;

static_assert(std::is_same_v<example::serialization::Text, score::cpp::pmr::string>);

namespace configs = score::ecu_model::someip::layout;
static_assert(configs::FindLayout("BigEndian_8_2_4_0_Utf8") == &configs::kLayout_BigEndian_8_2_4_0_Utf8);
static_assert(configs::FindLayout("unknown") == nullptr);
static_assert(configs::FindLayout("") == nullptr);
static_assert(configs::kLayout_LittleEndian_8_2_4_0_Utf8.byte_order == configs::ByteOrder::kLittleEndian);
static_assert(configs::kLayout_LittleEndian_8_2_4_0_Utf8.alignment_bits == 8U);
static_assert(configs::kLayout_LittleEndian_8_2_4_0_Utf8.vector_length_field_bytes == 2U);
static_assert(configs::kLayout_LittleEndian_8_2_4_0_Utf8.string_length_field_bytes == 4U);
static_assert(configs::kLayout_LittleEndian_8_2_4_0_Utf8.struct_length_field_bytes == 0U);
static_assert(configs::kLayout_LittleEndian_8_2_4_0_Utf8.string_encoding == configs::StringEncoding::kUtf8);

bool CheckGeneratedString(const strategy::SomeIpLayout& layout, const std::size_t width, const bool big_endian)
{
    const score::serialization::Serializer<strategy::SomeIpStrategy> serializer{strategy::SomeIpStrategy{layout}};
    const std::array<example::serialization::Text, 4U> samples{example::serialization::Text{},
                                                               example::serialization::Text{"ready"},
                                                               example::serialization::Text{"\xE4\xB8\xAD"},
                                                               example::serialization::Text(251U, 'x')};
    for (const auto& sample : samples)
    {
        std::array<std::uint8_t, 512U> buffer{};
        score::cpp::span<std::uint8_t> destination{buffer.data(), buffer.size()};
        const auto written = serializer.Serialize(sample, destination);
        const auto payload_size = sample.size() + 4U;
        const auto wire_size = width + payload_size;
        if (!written.has_value() || written.value() != wire_size)
        {
            return false;
        }
        for (std::size_t index = 0U; index < width; ++index)
        {
            const auto expected = (index == (big_endian ? width - 1U : 0U)) ? payload_size : 0U;
            if (buffer[index] != expected)
            {
                return false;
            }
        }
        if (buffer[width] != 0xEFU || buffer[width + 1U] != 0xBBU || buffer[width + 2U] != 0xBFU ||
            buffer[wire_size - 1U] != 0U)
        {
            return false;
        }
        for (std::size_t index = 0U; index < sample.size(); ++index)
        {
            if (buffer[width + 3U + index] != static_cast<std::uint8_t>(sample[index]))
            {
                return false;
            }
        }
        example::serialization::Text restored{};
        const auto consumed = serializer.DeSerializeCompleteData(
            score::cpp::span<const std::uint8_t>{buffer.data(), wire_size}, restored);
        if (!consumed.has_value() || consumed.value() != wire_size || restored != sample)
        {
            return false;
        }
        score::cpp::span<std::uint8_t> small{buffer.data(), wire_size - 1U};
        if (serializer.Serialize(sample, small).has_value())
        {
            return false;
        }
        std::fill_n(buffer.begin(), width, 0xFFU);
        example::serialization::Text invalid{};
        if (serializer.DeSerializeCompleteData(score::cpp::span<const std::uint8_t>{buffer.data(), width}, invalid)
                .has_value())
        {
            return false;
        }
    }
    std::array<std::uint8_t, 512U> buffer{};
    score::cpp::span<std::uint8_t> destination{buffer.data(), buffer.size()};
    const auto oversized = serializer.Serialize(example::serialization::Text(252U, 'x'), destination);
    return width == 1U ? !oversized.has_value() : oversized.has_value() && oversized.value() == width + 256U;
}

bool CheckGeneratedStringPayload(const strategy::SomeIpLayout& layout, const std::size_t width, const bool big_endian)
{
    const score::serialization::Serializer<strategy::SomeIpStrategy> serializer{strategy::SomeIpStrategy{layout}};
    const example::serialization::StringPayload sample{"A", {"", 0x1234U}, true};
    std::array<std::uint8_t, 32U> expected{};
    expected[big_endian ? width - 1U : 0U] = 5U;
    const std::array<std::uint8_t, 5U> first{0xEFU, 0xBBU, 0xBFU, 0x41U, 0U};
    std::copy(first.begin(), first.end(), expected.data() + width);
    const auto child_offset = width + first.size();
    expected[child_offset + (big_endian ? width - 1U : 0U)] = 4U;
    const std::array<std::uint8_t, 4U> second{0xEFU, 0xBBU, 0xBFU, 0U};
    std::copy(second.begin(), second.end(), expected.data() + child_offset + width);
    const auto number_offset = child_offset + width + second.size();
    expected[number_offset] = big_endian ? 0x12U : 0x34U;
    expected[number_offset + 1U] = big_endian ? 0x34U : 0x12U;
    expected[number_offset + 2U] = 1U;
    const auto wire_size = number_offset + 3U;
    std::array<std::uint8_t, 32U> buffer{};
    score::cpp::span<std::uint8_t> destination{buffer.data(), buffer.size()};
    const auto written = serializer.Serialize(sample, destination);
    if (!written.has_value() || written.value() != wire_size ||
        !std::equal(expected.begin(), expected.begin() + wire_size, buffer.begin()))
    {
        return false;
    }
    example::serialization::StringPayload restored{};
    const auto consumed =
        serializer.DeSerializeCompleteData(score::cpp::span<const std::uint8_t>{buffer.data(), wire_size}, restored);
    return consumed.has_value() && consumed.value() == wire_size && restored.text == sample.text &&
           restored.child.text == sample.child.text && restored.child.number == sample.child.number &&
           restored.flag == sample.flag;
}

bool CheckGeneratedStrings()
{
    struct Configuration
    {
        const strategy::SomeIpLayout& root;
        const strategy::SomeIpLayout& record;
        std::size_t width;
        bool big_endian;
    };
    namespace strings = someip_layouts::builtin_datatypes::type_string;
    namespace records = someip_layouts::complex_datatypes::example::serialization::StringPayload;
    const std::array<Configuration, 6U> configurations{{
        {strings::kBigEndian_8_4_1_0_Utf8, records::kBigEndian_8_4_1_0_Utf8, 1U, true},
        {strings::kBigEndian_8_4_2_0_Utf8, records::kBigEndian_8_4_2_0_Utf8, 2U, true},
        {strings::kBigEndian_8_4_4_0_Utf8, records::kBigEndian_8_4_4_0_Utf8, 4U, true},
        {strings::kLittleEndian_8_4_1_0_Utf8, records::kLittleEndian_8_4_1_0_Utf8, 1U, false},
        {strings::kLittleEndian_8_4_2_0_Utf8, records::kLittleEndian_8_4_2_0_Utf8, 2U, false},
        {strings::kLittleEndian_8_4_4_0_Utf8, records::kLittleEndian_8_4_4_0_Utf8, 4U, false},
    }};
    for (const auto& configuration : configurations)
    {
        if (!CheckGeneratedString(configuration.root, configuration.width, configuration.big_endian) ||
            !CheckGeneratedStringPayload(configuration.record, configuration.width, configuration.big_endian))
        {
            return false;
        }
    }
    return true;
}

bool CheckGeneratedStringArray(const strategy::SomeIpLayout& layout,
                               const std::size_t array_width,
                               const std::size_t string_width,
                               const bool big_endian)
{
    const score::serialization::Serializer<strategy::SomeIpStrategy> serializer{strategy::SomeIpStrategy{layout}};
    const example::serialization::Texts1 sample{"A", ""};
    std::array<std::uint8_t, 32U> expected{};
    const auto payload_size = 2U * string_width + 9U;
    expected[big_endian ? array_width - 1U : 0U] = static_cast<std::uint8_t>(payload_size);
    expected[array_width + (big_endian ? string_width - 1U : 0U)] = 5U;
    const std::array<std::uint8_t, 5U> first{0xEFU, 0xBBU, 0xBFU, 0x41U, 0U};
    std::copy(first.begin(), first.end(), expected.begin() + array_width + string_width);
    const auto second_offset = array_width + string_width + first.size();
    expected[second_offset + (big_endian ? string_width - 1U : 0U)] = 4U;
    const std::array<std::uint8_t, 4U> second{0xEFU, 0xBBU, 0xBFU, 0U};
    std::copy(second.begin(), second.end(), expected.begin() + second_offset + string_width);
    const auto wire_size = array_width + payload_size;
    std::array<std::uint8_t, 32U> buffer{};
    score::cpp::span<std::uint8_t> destination{buffer.data(), buffer.size()};
    const auto written = serializer.Serialize(sample, destination);
    if (!written.has_value() || written.value() != wire_size ||
        !std::equal(expected.begin(), expected.begin() + wire_size, buffer.begin()))
    {
        return false;
    }
    example::serialization::Texts1 restored{};
    const auto consumed =
        serializer.DeSerializeCompleteData(score::cpp::span<const std::uint8_t>{buffer.data(), wire_size}, restored);
    return consumed.has_value() && consumed.value() == wire_size && restored == sample;
}

bool CheckGeneratedStringArrays()
{
    struct Configuration
    {
        const strategy::SomeIpLayout& layout;
        std::size_t array_width;
        std::size_t string_width;
        bool big_endian;
    };
    namespace one = someip_layouts::complex_datatypes::example::serialization::Texts1;
    namespace two = someip_layouts::complex_datatypes::example::serialization::Texts2;
    namespace four = someip_layouts::complex_datatypes::example::serialization::Texts4;
    const std::array<Configuration, 18U> configurations{{
        {one::kBigEndian_8_1_1_0_Utf8, 1U, 1U, true},
        {one::kBigEndian_8_1_2_0_Utf8, 1U, 2U, true},
        {one::kBigEndian_8_1_4_0_Utf8, 1U, 4U, true},
        {one::kLittleEndian_8_1_1_0_Utf8, 1U, 1U, false},
        {one::kLittleEndian_8_1_2_0_Utf8, 1U, 2U, false},
        {one::kLittleEndian_8_1_4_0_Utf8, 1U, 4U, false},
        {two::kBigEndian_8_2_1_0_Utf8, 2U, 1U, true},
        {two::kBigEndian_8_2_2_0_Utf8, 2U, 2U, true},
        {two::kBigEndian_8_2_4_0_Utf8, 2U, 4U, true},
        {two::kLittleEndian_8_2_1_0_Utf8, 2U, 1U, false},
        {two::kLittleEndian_8_2_2_0_Utf8, 2U, 2U, false},
        {two::kLittleEndian_8_2_4_0_Utf8, 2U, 4U, false},
        {four::kBigEndian_8_4_1_0_Utf8, 4U, 1U, true},
        {four::kBigEndian_8_4_2_0_Utf8, 4U, 2U, true},
        {four::kBigEndian_8_4_4_0_Utf8, 4U, 4U, true},
        {four::kLittleEndian_8_4_1_0_Utf8, 4U, 1U, false},
        {four::kLittleEndian_8_4_2_0_Utf8, 4U, 2U, false},
        {four::kLittleEndian_8_4_4_0_Utf8, 4U, 4U, false},
    }};
    for (const auto& configuration : configurations)
    {
        if (!CheckGeneratedStringArray(
                configuration.layout, configuration.array_width, configuration.string_width, configuration.big_endian))
        {
            return false;
        }
    }
    return true;
}

template <std::size_t WireSize>
bool CheckGeneratedPayload(const api::TypedSerializer<example::serialization::Payload>& serializer,
                           const example::serialization::Payload& sample,
                           const std::array<std::uint8_t, WireSize>& expected)
{
    std::array<std::uint8_t, WireSize + 5U> buffer{};
    const auto maximum = serializer.GetMaxSerializedSize();
    const auto written = serializer.Serialize(sample, buffer);
    if (!maximum.has_value() || maximum.value() != WireSize || !written.has_value() || written.value() != WireSize ||
        !std::equal(expected.begin(), expected.end(), buffer.begin()))
    {
        return false;
    }
    example::serialization::Payload restored{};
    const auto consumed = serializer.Deserialize({buffer.data(), written.value()}, restored);
    return consumed.has_value() && restored.sequence == sample.sequence &&
           restored.child.number == sample.child.number && restored.child.signed_value == sample.child.signed_value &&
           restored.child.enabled == sample.child.enabled && restored.mode == sample.mode &&
           restored.count == sample.count && std::memcmp(&restored.ratio, &sample.ratio, sizeof(sample.ratio)) == 0 &&
           std::memcmp(&restored.measurement, &sample.measurement, sizeof(sample.measurement)) == 0 &&
           restored.flag == sample.flag && restored.inherited == sample.inherited;
}

template <typename Samples>
bool CheckScalarArray(const api::SerializerLibrary& library,
                      const std::string_view suffix,
                      const std::size_t width,
                      const bool big_endian)
{
    auto created = library.Create<Samples>(suffix);
    if (!created.has_value())
    {
        return false;
    }
    auto& serializer = created.value();
    Samples default_sample{};
    if (!default_sample.empty() || default_sample.capacity() != 3U)
    {
        return false;
    }
    const auto maximum = serializer.GetMaxSerializedSize();
    if (!maximum.has_value() || maximum.value() != width + 6U)
    {
        return false;
    }
    for (std::size_t count = 0U; count <= Samples::capacity(); ++count)
    {
        Samples sample(count, 0x1234U);
        std::array<std::uint8_t, 32U> buffer{};
        const auto written = serializer.Serialize(sample, buffer);
        const auto wire_size = width + count * 2U;
        if (!written.has_value() || written.value() != wire_size)
        {
            return false;
        }
        for (std::size_t index = 0U; index < width; ++index)
        {
            const auto expected = index == (big_endian ? width - 1U : 0U) ? count * 2U : 0U;
            if (buffer[index] != expected)
            {
                return false;
            }
        }
        for (std::size_t index = width; index < wire_size; index += 2U)
        {
            if (buffer[index] != (big_endian ? 0x12U : 0x34U) || buffer[index + 1U] != (big_endian ? 0x34U : 0x12U))
            {
                return false;
            }
        }
        Samples restored(3U, 0xFFFFU);
        const auto consumed = serializer.Deserialize({buffer.data(), wire_size}, restored);
        std::array<std::uint8_t, 32U> short_buffer{};
        if (!consumed.has_value() || restored != sample ||
            serializer.Serialize(sample, {short_buffer.data(), wire_size - 1U}).has_value())
        {
            return false;
        }
        Samples invalid(1U, 0xABCDU);
        const auto truncated = serializer.Deserialize({buffer.data(), wire_size - 1U}, invalid);
        if (truncated.has_value() || truncated.error() != api::SerializerErrc::kDeserializationFailed ||
            invalid != Samples(1U, 0xABCDU))
        {
            return false;
        }
    }
    std::array<std::uint8_t, 32U> oversized{};
    oversized[big_endian ? width - 1U : 0U] = 8U;
    Samples invalid(1U, 0xABCDU);
    const auto overflow = serializer.Deserialize({oversized.data(), width + 8U}, invalid);
    return !overflow.has_value() && overflow.error() == api::SerializerErrc::kDeserializationFailed &&
           invalid == Samples(1U, 0xABCDU);
}

template <typename Payload>
bool CheckArrayPayload(const api::SerializerLibrary& library,
                       const std::string_view suffix,
                       const std::size_t width,
                       const bool big_endian)
{
    auto created = library.Create<Payload>(suffix);
    if (!created.has_value())
    {
        return false;
    }
    auto& serializer = created.value();
    Payload sample{};
    sample.samples = {0x1122U, 0x3344U};
    sample.children.push_back({0x1234U, -2, true});
    sample.modes.push_back(example::serialization::Mode::Ready);
    sample.rows.push_back({0x5678U});
    sample.flag = true;
    std::array<std::uint8_t, 64U> expected{};
    std::size_t offset{0U};
    const auto append = [&](const std::uint32_t value, const std::size_t bytes) {
        for (std::size_t index = 0U; index < bytes; ++index)
        {
            const auto shift = 8U * (big_endian ? bytes - 1U - index : index);
            expected[offset++] = static_cast<std::uint8_t>((value >> shift) & 0xFFU);
        }
    };
    append(4U, width);
    append(0x1122U, 2U);
    append(0x3344U, 2U);
    append(5U, width);
    append(0x1234U, 2U);
    append(0xFFFEU, 2U);
    append(1U, 1U);
    append(2U, width);
    append(0x1234U, 2U);
    append(static_cast<std::uint32_t>(width + 2U), width);
    append(2U, width);
    append(0x5678U, 2U);
    append(0U, width);
    append(1U, 1U);
    std::array<std::uint8_t, 64U> buffer{};
    const auto written = serializer.Serialize(sample, buffer);
    const auto maximum = serializer.GetMaxSerializedSize();
    if (!written.has_value() || written.value() != offset || !maximum.has_value() ||
        maximum.value() != 7U * width + 33U || !std::equal(expected.begin(), expected.begin() + offset, buffer.begin()))
    {
        return false;
    }
    Payload restored{};
    const auto consumed = serializer.Deserialize({buffer.data(), offset}, restored);
    return consumed.has_value() && restored.samples == sample.samples && restored.children.size() == 1U &&
           restored.children[0U].number == 0x1234U && restored.children[0U].signed_value == -2 &&
           restored.children[0U].enabled && restored.modes == sample.modes && restored.rows == sample.rows &&
           restored.zero.empty() && restored.flag;
}

struct ArraySuffixes
{
    std::string_view samples;
    std::string_view values;
    std::string_view inline_samples;
    std::string_view payload;
    std::string_view zero;
    std::string_view octets;
};

template <typename Samples, typename Payload, typename Zero, typename Octets, typename InlineSamples>
bool CheckArrayConfiguration(const api::SerializerLibrary& library,
                             const ArraySuffixes& suffixes,
                             const std::size_t width,
                             const bool big_endian)
{
    for (const auto suffix : {suffixes.samples, suffixes.values})
    {
        if (!CheckScalarArray<Samples>(library, suffix, width, big_endian))
        {
            return false;
        }
    }
    if (!CheckScalarArray<InlineSamples>(library, suffixes.inline_samples, 4U, big_endian))
    {
        return false;
    }
    if (!CheckArrayPayload<Payload>(library, suffixes.payload, width, big_endian))
    {
        return false;
    }
    auto zero = library.Create<Zero>(suffixes.zero);
    Zero empty{};
    std::array<std::uint8_t, 512U> buffer{};
    if (!zero.has_value())
    {
        return false;
    }
    const auto zero_size = zero.value().Serialize(empty, buffer);
    const auto zero_maximum = zero.value().GetMaxSerializedSize();
    Zero restored_empty{};
    const auto zero_read = zero.value().Deserialize({buffer.data(), width}, restored_empty);
    if (!zero_size.has_value() || zero_size.value() != width || !zero_maximum.has_value() ||
        zero_maximum.value() != width || !zero_read.has_value() || !restored_empty.empty())
    {
        return false;
    }
    buffer[big_endian ? width - 1U : 0U] = 1U;
    Zero invalid{};
    if (zero.value().Deserialize({buffer.data(), width + 1U}, invalid).has_value())
    {
        return false;
    }
    auto octets = library.Create<Octets>(suffixes.octets);
    if (!octets.has_value())
    {
        return false;
    }
    const Octets sample(256U, 0x42U);
    const auto written = octets.value().Serialize(sample, buffer);
    if (width == 1U)
    {
        return !written.has_value();
    }
    Octets restored{};
    const auto consumed = octets.value().Deserialize({buffer.data(), width + 256U}, restored);
    return written.has_value() && written.value() == width + 256U && consumed.has_value() && restored == sample;
}

bool CheckArraySerializers(const api::SerializerLibrary& library)
{
    namespace types = example::serialization;
    for (const bool big_endian : {true, false})
    {
        if (!CheckArrayConfiguration<types::Samples1,
                                     types::ArrayPayload1,
                                     types::Zero1,
                                     types::Octets1,
                                     Telemetry::inlineSamples1_FieldArray>(
                library,
                big_endian ? ArraySuffixes{fixture::kBig_Samples1,
                                           fixture::kBig_Values1,
                                           fixture::kBig_inlineSamples1,
                                           fixture::kBig_ArrayPayload1,
                                           fixture::kBig_Zero1,
                                           fixture::kBig_Octets1}
                           : ArraySuffixes{fixture::kLittle_Samples1,
                                           fixture::kLittle_Values1,
                                           fixture::kLittle_inlineSamples1,
                                           fixture::kLittle_ArrayPayload1,
                                           fixture::kLittle_Zero1,
                                           fixture::kLittle_Octets1},
                1U,
                big_endian) ||
            !CheckArrayConfiguration<types::Samples2,
                                     types::ArrayPayload2,
                                     types::Zero2,
                                     types::Octets2,
                                     Telemetry::inlineSamples2_FieldArray>(
                library,
                big_endian ? ArraySuffixes{fixture::kBig_Samples2,
                                           fixture::kBig_Values2,
                                           fixture::kBig_inlineSamples2,
                                           fixture::kBig_ArrayPayload2,
                                           fixture::kBig_Zero2,
                                           fixture::kBig_Octets2}
                           : ArraySuffixes{fixture::kLittle_Samples2,
                                           fixture::kLittle_Values2,
                                           fixture::kLittle_inlineSamples2,
                                           fixture::kLittle_ArrayPayload2,
                                           fixture::kLittle_Zero2,
                                           fixture::kLittle_Octets2},
                2U,
                big_endian) ||
            !CheckArrayConfiguration<types::Samples4,
                                     types::ArrayPayload4,
                                     types::Zero4,
                                     types::Octets4,
                                     Telemetry::inlineSamples4_FieldArray>(
                library,
                big_endian ? ArraySuffixes{fixture::kBig_Samples4,
                                           fixture::kBig_Values4,
                                           fixture::kBig_inlineSamples4,
                                           fixture::kBig_ArrayPayload4,
                                           fixture::kBig_Zero4,
                                           fixture::kBig_Octets4}
                           : ArraySuffixes{fixture::kLittle_Samples4,
                                           fixture::kLittle_Values4,
                                           fixture::kLittle_inlineSamples4,
                                           fixture::kLittle_ArrayPayload4,
                                           fixture::kLittle_Zero4,
                                           fixture::kLittle_Octets4},
                4U,
                big_endian) ||
            !CheckArrayConfiguration<types::FixedSamples1,
                                     types::FixedArrayPayload1,
                                     types::FixedZero1,
                                     types::FixedOctets1,
                                     Telemetry::inlineFixedSamples1_FieldArray>(
                library,
                big_endian ? ArraySuffixes{fixture::kBig_FixedSamples1,
                                           fixture::kBig_FixedValues1,
                                           fixture::kBig_inlineFixedSamples1,
                                           fixture::kBig_FixedArrayPayload1,
                                           fixture::kBig_FixedZero1,
                                           fixture::kBig_FixedOctets1}
                           : ArraySuffixes{fixture::kLittle_FixedSamples1,
                                           fixture::kLittle_FixedValues1,
                                           fixture::kLittle_inlineFixedSamples1,
                                           fixture::kLittle_FixedArrayPayload1,
                                           fixture::kLittle_FixedZero1,
                                           fixture::kLittle_FixedOctets1},
                1U,
                big_endian) ||
            !CheckArrayConfiguration<types::FixedSamples2,
                                     types::FixedArrayPayload2,
                                     types::FixedZero2,
                                     types::FixedOctets2,
                                     Telemetry::inlineFixedSamples2_FieldArray>(
                library,
                big_endian ? ArraySuffixes{fixture::kBig_FixedSamples2,
                                           fixture::kBig_FixedValues2,
                                           fixture::kBig_inlineFixedSamples2,
                                           fixture::kBig_FixedArrayPayload2,
                                           fixture::kBig_FixedZero2,
                                           fixture::kBig_FixedOctets2}
                           : ArraySuffixes{fixture::kLittle_FixedSamples2,
                                           fixture::kLittle_FixedValues2,
                                           fixture::kLittle_inlineFixedSamples2,
                                           fixture::kLittle_FixedArrayPayload2,
                                           fixture::kLittle_FixedZero2,
                                           fixture::kLittle_FixedOctets2},
                2U,
                big_endian) ||
            !CheckArrayConfiguration<types::FixedSamples4,
                                     types::FixedArrayPayload4,
                                     types::FixedZero4,
                                     types::FixedOctets4,
                                     Telemetry::inlineFixedSamples4_FieldArray>(
                library,
                big_endian ? ArraySuffixes{fixture::kBig_FixedSamples4,
                                           fixture::kBig_FixedValues4,
                                           fixture::kBig_inlineFixedSamples4,
                                           fixture::kBig_FixedArrayPayload4,
                                           fixture::kBig_FixedZero4,
                                           fixture::kBig_FixedOctets4}
                           : ArraySuffixes{fixture::kLittle_FixedSamples4,
                                           fixture::kLittle_FixedValues4,
                                           fixture::kLittle_inlineFixedSamples4,
                                           fixture::kLittle_FixedArrayPayload4,
                                           fixture::kLittle_FixedZero4,
                                           fixture::kLittle_FixedOctets4},
                4U,
                big_endian))
        {
            return false;
        }
    }
    return true;
}

template <typename Payload, std::size_t WireSize>
bool CheckPayload(const api::SerializerLibrary& library,
                  const std::string_view suffix,
                  const Payload& sample,
                  const std::array<std::uint8_t, WireSize>& expected,
                  const std::size_t maximum_size)
{
    auto created = library.Create<Payload>(suffix);
    if (!created.has_value())
    {
        return false;
    }
    auto& serializer = created.value();
    std::array<std::uint8_t, WireSize + 5U> buffer{};
    const auto written = serializer.Serialize(sample, buffer);
    const auto maximum = serializer.GetMaxSerializedSize();
    if (!written.has_value() || written.value() != WireSize || !maximum.has_value() ||
        maximum.value() != maximum_size || !std::equal(expected.begin(), expected.end(), buffer.begin()))
    {
        return false;
    }
    Payload restored{};
    const auto consumed = serializer.Deserialize({buffer.data(), WireSize}, restored);
    std::array<std::uint8_t, WireSize + 5U> restored_buffer{};
    const auto rewritten = serializer.Serialize(restored, restored_buffer);
    if (!consumed.has_value() || !rewritten.has_value() || rewritten.value() != WireSize ||
        !std::equal(expected.begin(), expected.end(), restored_buffer.begin()))
    {
        return false;
    }
    Payload invalid{};
    return !serializer.Serialize(sample, {restored_buffer.data(), WireSize - 1U}).has_value() &&
           !serializer.Deserialize({buffer.data(), WireSize - 1U}, invalid).has_value();
}

bool CheckBroadcastSerializers(const api::SerializerLibrary& library)
{
    const Telemetry::countChanged_Event count{0x1234U};
    const Telemetry::changed_first_Event changed{0x12345678U, {0x5678U, -2, true}, {0x1122U, 0x3344U}, 0x9AU};
    const Telemetry::itemsChanged_Event items{{0x1122U, 0x3344U}};
    for (const bool big_endian : {true, false})
    {
        const std::array<std::uint8_t, 2U> count_bytes =
            big_endian ? std::array<std::uint8_t, 2U>{0x12U, 0x34U} : std::array<std::uint8_t, 2U>{0x34U, 0x12U};
        const std::array<std::uint8_t, 16U> changed_bytes = big_endian ? std::array<std::uint8_t, 16U>{0x12U,
                                                                                                       0x34U,
                                                                                                       0x56U,
                                                                                                       0x78U,
                                                                                                       0x56U,
                                                                                                       0x78U,
                                                                                                       0xFFU,
                                                                                                       0xFEU,
                                                                                                       0x01U,
                                                                                                       0x00U,
                                                                                                       0x04U,
                                                                                                       0x11U,
                                                                                                       0x22U,
                                                                                                       0x33U,
                                                                                                       0x44U,
                                                                                                       0x9AU}
                                                                       : std::array<std::uint8_t, 16U>{0x78U,
                                                                                                       0x56U,
                                                                                                       0x34U,
                                                                                                       0x12U,
                                                                                                       0x78U,
                                                                                                       0x56U,
                                                                                                       0xFEU,
                                                                                                       0xFFU,
                                                                                                       0x01U,
                                                                                                       0x04U,
                                                                                                       0x00U,
                                                                                                       0x22U,
                                                                                                       0x11U,
                                                                                                       0x44U,
                                                                                                       0x33U,
                                                                                                       0x9AU};
        const std::array<std::uint8_t, 5U> items_bytes =
            big_endian ? std::array<std::uint8_t, 5U>{0x04U, 0x11U, 0x22U, 0x33U, 0x44U}
                       : std::array<std::uint8_t, 5U>{0x04U, 0x22U, 0x11U, 0x44U, 0x33U};
        if (!CheckPayload(library,
                          big_endian ? fixture::kBig_countChanged : fixture::kLittle_countChanged,
                          count,
                          count_bytes,
                          2U) ||
            !CheckPayload(library,
                          big_endian ? fixture::kBig_changed_first : fixture::kLittle_changed_first,
                          changed,
                          changed_bytes,
                          18U) ||
            !CheckPayload(library,
                          big_endian ? fixture::kBig_itemsChanged : fixture::kLittle_itemsChanged,
                          items,
                          items_bytes,
                          7U))
        {
            return false;
        }
    }
    return true;
}

bool CheckMethodSerializers(const api::SerializerLibrary& library)
{
    const Telemetry::exchange_first_MethodRequest request{0x12345678U, {0x5678U, -2, true}, {0x1122U, 0x3344U}};
    const Telemetry::exchange_first_MethodResponse response{example::serialization::Mode::Ready, 0x5678U, true};
    const Telemetry::notify_MethodRequest notification{0x1234U};
    for (const bool big_endian : {true, false})
    {
        const std::array<std::uint8_t, 15U> request_bytes = big_endian ? std::array<std::uint8_t, 15U>{0x12U,
                                                                                                       0x34U,
                                                                                                       0x56U,
                                                                                                       0x78U,
                                                                                                       0x56U,
                                                                                                       0x78U,
                                                                                                       0xFFU,
                                                                                                       0xFEU,
                                                                                                       0x01U,
                                                                                                       0x00U,
                                                                                                       0x04U,
                                                                                                       0x11U,
                                                                                                       0x22U,
                                                                                                       0x33U,
                                                                                                       0x44U}
                                                                       : std::array<std::uint8_t, 15U>{0x78U,
                                                                                                       0x56U,
                                                                                                       0x34U,
                                                                                                       0x12U,
                                                                                                       0x78U,
                                                                                                       0x56U,
                                                                                                       0xFEU,
                                                                                                       0xFFU,
                                                                                                       0x01U,
                                                                                                       0x04U,
                                                                                                       0x00U,
                                                                                                       0x22U,
                                                                                                       0x11U,
                                                                                                       0x44U,
                                                                                                       0x33U};
        const std::array<std::uint8_t, 5U> response_bytes =
            big_endian ? std::array<std::uint8_t, 5U>{0x12U, 0x34U, 0x56U, 0x78U, 0x01U}
                       : std::array<std::uint8_t, 5U>{0x34U, 0x12U, 0x78U, 0x56U, 0x01U};
        const std::array<std::uint8_t, 2U> notification_bytes =
            big_endian ? std::array<std::uint8_t, 2U>{0x12U, 0x34U} : std::array<std::uint8_t, 2U>{0x34U, 0x12U};
        if (!CheckPayload(library,
                          big_endian ? fixture::kBig_exchange_first_request : fixture::kLittle_exchange_first_request,
                          request,
                          request_bytes,
                          17U) ||
            !CheckPayload(library,
                          big_endian ? fixture::kBig_exchange_first_response : fixture::kLittle_exchange_first_response,
                          response,
                          response_bytes,
                          5U) ||
            !CheckPayload(library,
                          big_endian ? fixture::kBig_notify_request : fixture::kLittle_notify_request,
                          notification,
                          notification_bytes,
                          2U))
        {
            return false;
        }
    }
    return true;
}

int CheckSerializers(const api::SerializerLibrary& library)
{
    for (const auto suffix : {"", "unknown", "example.serialization.Payload"})
    {
        const auto rejected = library.Create<example::serialization::Payload>(suffix);
        if (rejected.has_value() || rejected.error() != api::SerializerErrc::kCreationFailed)
        {
            return 1;
        }
    }
    auto primitive = library.Create<std::uint32_t>(fixture::kLittle_sequence);
    if (!primitive.has_value())
    {
        return 2;
    }
    const auto& serializer = primitive.value();
    const std::uint32_t sample{0x12345678U};
    std::array<std::uint8_t, 8U> buffer{};
    const auto written = serializer.Serialize(sample, buffer);
    const auto maximum = serializer.GetMaxSerializedSize();
    if (!written.has_value() || written.value() != 4U || !maximum.has_value() || maximum.value() != 4U ||
        buffer[0] != 0x78U || buffer[1] != 0x56U || buffer[2] != 0x34U || buffer[3] != 0x12U)
    {
        return 1;
    }

    std::uint32_t restored{};
    const auto consumed = serializer.Deserialize({buffer.data(), written.value()}, restored);
    if (!consumed.has_value() || restored != sample)
    {
        return 2;
    }

    const score::cpp::span<const std::uint8_t> truncated{buffer.data(), 3U};
    restored = 0xABCDU;
    const auto truncated_result = serializer.Deserialize(truncated, restored);
    if (truncated_result.has_value() || truncated_result.error() != api::SerializerErrc::kDeserializationFailed ||
        restored != 0xABCDU)
    {
        return 3;
    }

    const score::cpp::span<const std::uint8_t> extra{buffer.data(), 5U};
    const auto extra_result = serializer.Deserialize(extra, restored);
    if (!extra_result.has_value() || restored != sample)
    {
        return 4;
    }

    score::cpp::span<std::uint8_t> small{buffer.data(), 3U};
    const auto small_result = serializer.Serialize(sample, small);
    if (small_result.has_value() || small_result.error() != api::SerializerErrc::kBufferTooSmall)
    {
        return 5;
    }

    example::serialization::Payload payload{};
    payload.sequence = 0x12345678U;
    payload.child.number = 0x5678U;
    payload.child.signed_value = -2;
    payload.child.enabled = true;
    payload.mode = example::serialization::Mode::Ready;
    payload.count = 0x9ABCU;
    payload.ratio = 1.0F;
    payload.measurement = 2.0;
    payload.flag = true;
    payload.inherited = 0xDEF0U;
    const std::array<std::uint8_t, 28U> big{0x12U, 0x34U, 0x56U, 0x78U, 0x56U, 0x78U, 0xFFU, 0xFEU, 0x01U, 0x12U,
                                            0x34U, 0x9AU, 0xBCU, 0x3FU, 0x80U, 0x00U, 0x00U, 0x40U, 0x00U, 0x00U,
                                            0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x01U, 0xDEU, 0xF0U};
    const std::array<std::uint8_t, 28U> little{0x78U, 0x56U, 0x34U, 0x12U, 0x78U, 0x56U, 0xFEU, 0xFFU, 0x01U, 0x34U,
                                               0x12U, 0xBCU, 0x9AU, 0x00U, 0x00U, 0x80U, 0x3FU, 0x00U, 0x00U, 0x00U,
                                               0x00U, 0x00U, 0x00U, 0x00U, 0x40U, 0x01U, 0xF0U, 0xDEU};
    auto second = library.Create<example::serialization::Payload>(fixture::kBig_sample);
    auto little_serializer = library.Create<example::serialization::Payload>(fixture::kLittle_sample);
    if (!second.has_value() || !little_serializer.has_value())
    {
        return 6;
    }
    {
        auto first = library.Create<example::serialization::Payload>(fixture::kBig_sample);
        if (!first.has_value() || !CheckGeneratedPayload(first.value(), payload, big))
        {
            return 6;
        }
    }
    if (!CheckGeneratedPayload(second.value(), payload, big) ||
        !CheckGeneratedPayload(little_serializer.value(), payload, little))
    {
        return 7;
    }

    auto alias = library.Create<example::serialization::Count>(fixture::kBig_count);
    auto enumeration = library.Create<example::serialization::Mode>(fixture::kBig_mode);
    if (!alias.has_value() || !enumeration.has_value())
    {
        return 8;
    }
    example::serialization::Count count{0x9ABCU};
    std::array<std::uint8_t, 2U> scalar_buffer{};
    const auto alias_size = alias.value().Serialize(count, scalar_buffer);
    count = 0U;
    const auto alias_read = alias.value().Deserialize(scalar_buffer, count);
    if (!alias_size.has_value() || alias_size.value() != 2U || !alias_read.has_value() || count != 0x9ABCU ||
        scalar_buffer[0U] != 0x9AU || scalar_buffer[1U] != 0xBCU)
    {
        return 9;
    }
    auto mode = example::serialization::Mode::Ready;
    const auto enum_size = enumeration.value().Serialize(mode, scalar_buffer);
    mode = static_cast<example::serialization::Mode>(0U);
    const auto enum_read = enumeration.value().Deserialize(scalar_buffer, mode);
    return enum_size.has_value() && enum_size.value() == 2U && enum_read.has_value() &&
                   mode == example::serialization::Mode::Ready && scalar_buffer[0U] == 0x12U &&
                   scalar_buffer[1U] == 0x34U
               ? 0
               : 10;
}

bool CheckAbiAndNullSamples(const char* path)
{
    std::unique_ptr<void, int (*)(void*)> handle{dlopen(path, RTLD_NOW | RTLD_LOCAL), &dlclose};
    if (!handle)
    {
        return false;
    }
    const auto symbol = std::string{"CreateSerializer_"} + fixture::kBig_sequence;
    const auto create = reinterpret_cast<api::CreateSerializerFn>(dlsym(handle.get(), symbol.c_str()));
    const auto destroy = reinterpret_cast<api::DestroySerializerFn>(dlsym(handle.get(), "DestroySerializer"));
    if (create == nullptr || destroy == nullptr)
    {
        return false;
    }
    std::unique_ptr<api::ISerializer, api::DestroySerializerFn> serializer{create(), destroy};
    if (!serializer)
    {
        return false;
    }
    std::array<std::uint8_t, 4U> buffer{};
    const auto encode = serializer->Serialize(nullptr, buffer);
    const auto decode = serializer->Deserialize(buffer, nullptr);
    destroy(nullptr);
    auto incompatible = api::MakeSerializerAbiInfo();
    ++incompatible.abi_version;
    const auto rejected = api::SerializerLibrary::Open(path, incompatible);
    return !encode.has_value() &&
           *encode.error() == static_cast<score::result::ErrorCode>(api::SerializerErrc::kInvalidArgument) &&
           !decode.has_value() &&
           *decode.error() == static_cast<score::result::ErrorCode>(api::SerializerErrc::kInvalidArgument) &&
           !rejected.has_value() && rejected.error() == api::SerializerErrc::kIncompatibleLibrary;
}

bool CheckLibraryLifetime(const char* path)
{
    auto created = [path]() -> score::Result<api::TypedSerializer<std::uint32_t>> {
        auto opened = api::SerializerLibrary::Open(path);
        if (!opened.has_value())
        {
            return score::MakeUnexpected<api::TypedSerializer<std::uint32_t>>(opened.error());
        }
        return opened.value().Create<std::uint32_t>(fixture::kLittle_sequence);
    }();
    if (!created.has_value())
    {
        return false;
    }
    std::array<std::uint8_t, 4U> buffer{};
    const auto encoded = created.value().Serialize(0x12345678U, buffer);
    std::uint32_t restored{};
    const auto decoded = created.value().Deserialize(buffer, restored);
    return encoded.has_value() && encoded.value() == 4U && decoded.has_value() && restored == 0x12345678U;
}

bool CheckFrancaSerializers(const char* path)
{
    auto opened = api::SerializerLibrary::Open(path);
    if (!opened.has_value())
    {
        return false;
    }
    auto created = opened.value().Create<test::generators::Types::Payload>(fixture::ktest_generators_API_sample);
    if (!created.has_value())
    {
        return false;
    }
    const auto& serializer = created.value();
    const test::generators::Types::Payload sample{0x12345678U};
    const std::array<std::uint8_t, 4U> expected{0x12U, 0x34U, 0x56U, 0x78U};
    std::array<std::uint8_t, 4U> buffer{};
    const auto maximum = serializer.GetMaxSerializedSize();
    const auto encoded = serializer.Serialize(sample, buffer);
    if (!maximum.has_value() || maximum.value() != expected.size() || !encoded.has_value() ||
        encoded.value() != expected.size() || buffer != expected)
    {
        return false;
    }
    test::generators::Types::Payload restored{};
    const auto decoded = serializer.Deserialize(buffer, restored);
    if (!decoded.has_value() || restored.value != sample.value)
    {
        return false;
    }
    std::array<std::uint8_t, 3U> short_buffer{};
    const auto short_encode = serializer.Serialize(sample, short_buffer);
    restored.value = 0xAABBCCDDU;
    const auto truncated = serializer.Deserialize({buffer.data(), buffer.size() - 1U}, restored);
    return !short_encode.has_value() && short_encode.error() == api::SerializerErrc::kBufferTooSmall &&
           !truncated.has_value() && truncated.error() == api::SerializerErrc::kDeserializationFailed &&
           restored.value == 0xAABBCCDDU;
}

int main(int argument_count, char** arguments)
{
    if (!CheckGeneratedStrings() || !CheckGeneratedStringArrays())
    {
        std::fprintf(stderr, "generated string checks failed\n");
        return 15;
    }
    if (argument_count != 5)
    {
        return 11;
    }
    if (!CheckFrancaSerializers(arguments[3]) || !CheckFrancaSerializers(arguments[4]))
    {
        std::fprintf(stderr, "Franca complete-input or deployment-only serializer checks failed\n");
        return 20;
    }
    if (!CheckAbiAndNullSamples(arguments[1]) || !CheckLibraryLifetime(arguments[1]))
    {
        std::fprintf(stderr, "ABI, null sample or library lifetime checks failed\n");
        return 19;
    }
    for (int index = 1; index < 3; ++index)
    {
        auto opened = api::SerializerLibrary::Open(arguments[index]);
        if (!opened.has_value())
        {
            std::fprintf(stderr, "serializer library open failed\n");
            return 12;
        }
        const auto& library = opened.value();
        if (index == 1)
        {
            const auto result = CheckSerializers(library);
            if (result != 0)
            {
                std::fprintf(stderr, "factory check failed: %d\n", result);
                return result;
            }
            if (!CheckArraySerializers(library))
            {
                std::fprintf(stderr, "array factory checks failed\n");
                return 16;
            }
            if (!CheckBroadcastSerializers(library))
            {
                std::fprintf(stderr, "broadcast factory checks failed\n");
                return 17;
            }
            if (!CheckMethodSerializers(library))
            {
                std::fprintf(stderr, "method factory checks failed\n");
                return 18;
            }
        }
        else
        {
            const auto rejected = library.Create<example::serialization::Payload>(fixture::kBig_sample);
            if (rejected.has_value() || rejected.error() != api::SerializerErrc::kCreationFailed)
            {
                return 14;
            }
        }
    }
    return 0;
}
