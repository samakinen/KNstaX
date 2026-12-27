// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file dpt.hpp
 * @brief Datapoint types (03/07/02): how a value is written on the bus.
 *
 * A datapoint type is a codec and a number, joined by DptType:
 *
 *     using ValueTemp = DptType<Dpt9, 9, 1>;   // DPT 9.001
 *
 * The catalogue (dpt_catalog.inc, namespace dpt) has every type of the standard
 * under the standard's name: DPT_Value_Temp is dpt::ValueTemp. What they carry
 * is in dpt_values.hpp. A product adds a type of its own the same way, from the
 * parts in dpt_fields.hpp or with any codec. Main and sub numbers from 60 000
 * are the manufacturer's (03/07/02 §1.2). A codec is any type with
 *
 *     using Value = ...;                                   // in memory
 *     static constexpr DptFormat kFormat{bits, numeric};   // on the bus
 *     static util::Result<size_t> encode(const Value&, std::span<uint8_t>);
 *     static util::Result<void> decode(std::span<const uint8_t>, Value&);
 *
 * There is no run-time value type and no table of codecs: everything below the
 * typed API works on octets, and a product links the codecs it names.
 */

#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <span>
#include <type_traits>
#include "knx/application/dpt_fields.hpp"
#include "knx/application/dpt_format.hpp"
#include "knx/application/dpt_values.hpp"
#include "knx/config.hpp"
#include "knx/util/result.hpp"

namespace knx {
namespace application {

/// A datapoint type's number: {9, 1} is DPT 9.001, {9} is DPT 9 in general.
struct DptId {
    /// No sub-type. Not 0, which 14.000, 15.000 and 16.000 have.
    static constexpr uint16_t kAnySub = 0xFFFFu;

    uint16_t main{0};
    uint16_t sub{kAnySub};

    constexpr DptId() = default;
    constexpr DptId(uint16_t mainNumber, uint16_t subNumber = kAnySub)
        : main(mainNumber)
        , sub(subNumber)
    {
    }

    constexpr bool isGeneral() const { return sub == kAnySub; }
    /// The sub number for a service that has 0 for "none".
    constexpr uint16_t subOrZero() const { return isGeneral() ? uint16_t{0} : sub; }

    constexpr bool operator==(const DptId&) const = default;
};

/// A type as the runtime sees it: number and format. 6 bytes.
struct DptDescriptor {
    DptId id{};
    DptFormat format{};

    constexpr bool operator==(const DptDescriptor&) const = default;
};

/// Whether @p Codec is part of this build.
template <typename Codec>
inline constexpr bool dptCodecEnabled = (KNX_FEATURE_DPT_FLOAT || !std::is_base_of_v<DptFamilyFloat, Codec>);

template <typename Codec>
concept DptCodec = requires(const typename Codec::Value& value, typename Codec::Value& out,
                            std::span<uint8_t> octets, std::span<const uint8_t> received) {
    { Codec::kFormat } -> std::convertible_to<DptFormat>;
    { Codec::encode(value, octets) } -> std::same_as<util::Result<size_t>>;
    { Codec::decode(received, out) } -> std::same_as<util::Result<void>>;
};

/// A datapoint type: codec, main number, sub number. See the file comment.
template <typename Codec, uint16_t Main, uint16_t Sub = DptId::kAnySub>
struct DptType : Codec {
    static_assert(KNX_FEATURE_DPT_FLOAT || !std::is_base_of_v<DptFamilyFloat, Codec>,
                  "datapoint types with a floating point value (DPT 9, 14 and others) are configured out of this build: "
                  "enable KNX_DPT_FLOAT (CONFIG_KNX_DPT_FLOAT=y) or use an integer datapoint type");
    static_assert(DptCodec<Codec>, "a datapoint codec needs Value, kFormat, encode() and decode(); see dpt.hpp");
    static_assert(Codec::kFormat.bits() != 0u, "a datapoint codec's kFormat needs the width on the bus");

    using codec = Codec;
    using value_type = typename Codec::Value;

    static constexpr DptId id{Main, Sub};
    static constexpr DptFormat format = Codec::kFormat;
    static constexpr DptDescriptor descriptor{id, format};

    using Codec::encode;

    static util::Result<value_type> decode(std::span<const uint8_t> data)
    {
        value_type value{};
        const auto result = Codec::decode(data, value);
        if (result.isError()) {
            return result.error();
        }
        return value;
    }
};

template <typename T>
concept DatapointType = requires {
    typename T::value_type;
    { T::descriptor } -> std::convertible_to<DptDescriptor>;
};

// ─── Plain numbers ───────────────────────────────────────────────────────────

using Dpt1 = DptSingle<bool, 1, DptNumeric::Unsigned>;
using Dpt4 = DptSingle<char, 8>;
using Dpt5 = DptSingle<uint8_t, 8, DptNumeric::Unsigned>;
using Dpt6 = DptSingle<int8_t, 8, DptNumeric::Signed>;
using Dpt7 = DptSingle<uint16_t, 16, DptNumeric::Unsigned>;
using Dpt8 = DptSingle<int16_t, 16, DptNumeric::Signed>;
/// 0.01 · M · 2^E, in the finest step the value fits. NaN is "invalid data"
/// (7FFFh); infinity and values outside −671 088.64…670 433.28 are refused.
using Dpt9 = DptSingle<float, 16, DptNumeric::Float16>;
using Dpt12 = DptSingle<uint32_t, 32, DptNumeric::Unsigned>;
using Dpt13 = DptSingle<int32_t, 32, DptNumeric::Signed>;
/// Infinity and NaN are not sent, but passed on when received.
using Dpt14 = DptSingle<float, 32, DptNumeric::Float32>;
using Dpt29 = DptSingle<int64_t, 64, DptNumeric::Signed>;

// ─── Catalogue ───────────────────────────────────────────────────────────────

/// The standard's datapoint types by name. An alias costs nothing, and one of a
/// family that is configured out fails where it is used, naming the symbol.
namespace dpt {

#define KNX_DPT_CATALOG_ENTRY(symbol, mainNumber, subNumber, name, unit, ...) \
    using symbol = DptType<__VA_ARGS__, mainNumber, subNumber>;
#include "knx/application/dpt_catalog.inc"
#undef KNX_DPT_CATALOG_ENTRY

} // namespace dpt

#if KNX_FEATURE_DPT_CATALOGUE
/// One entry of the run-time catalogue.
struct DptInfo {
    DptDescriptor dpt{};
    const char* name{nullptr};  ///< The standard's, "DPT_Value_Temp"
    const char* unit{nullptr};  ///< "" if it has none
};

std::span<const DptInfo> dptCatalogue();
/// The entry of @p id, else the main type's own, else nullptr.
const DptInfo* lookupDptInfo(DptId id);
#endif  // KNX_FEATURE_DPT_CATALOGUE

} // namespace application
} // namespace knx
