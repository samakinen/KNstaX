// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file dpt_fields.hpp
 * @brief Building blocks of a datapoint type: scaled numbers, enumerations, and
 *        a value made of fields.
 *
 * 03/07/02 writes the layout of a type as a formula, most significant bit
 * first: DPT 249 is U16U16U8r5B3. A type is declared the same way, and the
 * declaration is its codec:
 *
 *     struct Blind { Scaling height{}; bool valid{false}; };
 *     using BlindCodec = DptFields<Blind, Field<&Blind::height, 8>,
 *                                  Reserved<7>, Field<&Blind::valid, 1>>;
 *     using MyBlind = DptType<BlindCodec, 60001, 1>;
 *
 * dptNotation() gives the formula back, which is how test_dpt_layout compares
 * every type with the standard's.
 *
 * Included by dpt.hpp.
 */

#pragma once

#include <array>
#include <bit>
#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <tuple>
#include <type_traits>
#include <utility>
#include "knx/application/dpt_format.hpp"
#include "knx/util/result.hpp"

namespace knx {
namespace application {

/// Base of the codecs that need floating point (Kconfig KNX_DPT_FLOAT).
struct DptFamilyFloat {};

// ─── Scaled numbers ──────────────────────────────────────────────────────────

/**
 * @brief A number that is not in its unit on the bus: @p Raw steps of
 *        Num / Den units each.
 *
 * It does not convert to or from a plain number, so 50 % cannot be sent as 50
 * steps by mistake: `Scaling::of(50)` is 50 %, `Scaling::fromRaw(50)` is 50
 * steps (19.6 %).
 */
template <std::integral Raw, uint32_t Num, uint32_t Den = 1>
class DptScaled {
    static_assert(Num != 0u && Den != 0u);

public:
    using raw_type = Raw;

    constexpr DptScaled() = default;

    static constexpr DptScaled fromRaw(Raw raw)
    {
        DptScaled value;
        value._raw = raw;
        return value;
    }

    /// The nearest step to @p units; the end of the range if that is beyond it.
    template <typename T>
        requires std::is_arithmetic_v<T>
    static constexpr DptScaled of(T units)
    {
        constexpr Raw lowest = std::numeric_limits<Raw>::min();
        constexpr Raw highest = std::numeric_limits<Raw>::max();
        if constexpr (std::is_floating_point_v<T>) {
            const T steps = units * static_cast<T>(Den) / static_cast<T>(Num);
            if (!(steps > static_cast<T>(lowest))) {  // NaN too
                return fromRaw(lowest);
            }
            if (steps >= static_cast<T>(highest)) {
                return fromRaw(highest);
            }
            return fromRaw(static_cast<Raw>(steps < T{0} ? steps - T{0.5} : steps + T{0.5}));
        } else {
            // Beyond this the result is out of range whatever it is exactly.
            constexpr int64_t limit = (int64_t{1} << 32) * Num / Den + 1;
            if (std::cmp_greater(units, limit)) {
                return fromRaw(highest);
            }
            if (std::cmp_less(units, -limit)) {
                return fromRaw(lowest);
            }
            const int64_t steps = divideRounded(static_cast<int64_t>(units) * Den, Num);
            return fromRaw(steps < lowest ? lowest : steps > highest ? highest : static_cast<Raw>(steps));
        }
    }

    constexpr Raw raw() const { return _raw; }

    /// In units: the nearest whole number, or a float with `to<float>()`.
    template <typename T = int32_t>
        requires std::is_arithmetic_v<T>
    constexpr T to() const
    {
        if constexpr (std::is_floating_point_v<T>) {
            return static_cast<T>(_raw) * static_cast<T>(Num) / static_cast<T>(Den);
        } else {
            return static_cast<T>(divideRounded(static_cast<int64_t>(_raw) * Num, Den));
        }
    }

    constexpr auto operator<=>(const DptScaled&) const = default;

private:
    static constexpr int64_t divideRounded(int64_t value, int64_t by)
    {
        return (value < 0 ? value - by / 2 : value + by / 2) / by;
    }

    Raw _raw{0};
};

template <typename T>
inline constexpr bool isDptScaled = false;
template <typename Raw, uint32_t Num, uint32_t Den>
inline constexpr bool isDptScaled<DptScaled<Raw, Num, Den>> = true;

/// DPT 5.001: 0…255 is 0…100 %.
using Scaling = DptScaled<uint8_t, 100, 255>;
/// DPT 5.003: 0…255 is 0…360°.
using Angle = DptScaled<uint8_t, 360, 255>;
/// DPT 8.010: 0.01 %.
using PercentHundredths = DptScaled<int16_t, 1, 100>;
/// DPT 7.003 and 7.004: a time in ms, in steps of 10 or 100 ms.
using Time10Ms = DptScaled<uint16_t, 10>;
using Time100Ms = DptScaled<uint16_t, 100>;
/// DPT 8.003 and 8.004: a time difference in ms, in steps of 10 or 100 ms.
using DeltaTime10Ms = DptScaled<int16_t, 10>;
using DeltaTime100Ms = DptScaled<int16_t, 100>;

// ─── Bits ────────────────────────────────────────────────────────────────────

namespace dpt_detail {

/// Write the low @p width bits (up to 32) of @p value at @p position, counted
/// from the most significant bit of the first octet.
void putBits(uint8_t* data, unsigned position, unsigned width, uint32_t value);
uint32_t getBits(const uint8_t* data, unsigned position, unsigned width);

/// The 16 bits of a DPT 9 value; false if it has none.
bool float16Bits(float value, uint32_t& bits);
float float16Value(uint32_t bits);

template <auto Member>
struct MemberOf;
template <typename V, typename T, T V::*Member>
struct MemberOf<Member> {
    using type = T;
};

/// The letter 03/07/02 §1.2 uses for a field of this kind.
template <typename T>
constexpr char notationLetter()
{
    if constexpr (std::is_same_v<T, bool>) {
        return 'B';
    } else if constexpr (std::is_same_v<T, char>) {
        return 'A';
    } else if constexpr (std::is_enum_v<T>) {
        return 'N';
    } else if constexpr (std::is_floating_point_v<T>) {
        return 'F';
    } else if constexpr (isDptScaled<T>) {
        return std::is_signed_v<typename T::raw_type> ? 'V' : 'U';
    } else {
        return std::is_signed_v<T> ? 'V' : 'U';
    }
}

/// A formula under construction; neighbouring reserved bits and flags add up.
struct Notation {
    std::array<char, 160> text{};
    size_t length{0};
    char letter{0};
    unsigned bits{0};

    constexpr void add(char kind, unsigned width)
    {
        if (kind == letter && (kind == 'r' || kind == 'B')) {
            bits += width;
            return;
        }
        flush();
        letter = kind;
        bits = width;
    }

    constexpr void flush()
    {
        if (bits == 0u) {
            return;
        }
        text[length++] = letter;
        unsigned scale = 1;
        while (bits / scale >= 10u) {
            scale *= 10u;
        }
        for (; scale != 0u; scale /= 10u) {
            text[length++] = static_cast<char>('0' + bits / scale % 10u);
        }
        bits = 0;
        letter = 0;
    }
};

} // namespace dpt_detail

// ─── Fields ──────────────────────────────────────────────────────────────────

/**
 * @brief @p Bits bits that are the member @p Member: a number, an enumeration,
 *        a DptScaled, a character, a flag (1 bit) or a float (16 bits as DPT 9,
 *        32 bits as DPT 14).
 *
 * A value outside Min…Max, or one that does not fit in the bits, is refused in
 * both directions.
 */
template <auto Member, unsigned Bits, int64_t Min = std::numeric_limits<int64_t>::min(),
          int64_t Max = std::numeric_limits<int64_t>::max()>
struct Field {
    using type = typename dpt_detail::MemberOf<Member>::type;
    static constexpr unsigned kBits = Bits;
    static constexpr bool kFloat = std::is_floating_point_v<type>;

    static_assert(Bits >= 1u && Bits <= 32u);
    static_assert(!std::is_same_v<type, bool> || Bits == 1u, "a flag is one bit");
    static_assert(!kFloat || Bits == 16u || Bits == 32u, "a float is 16 or 32 bits");
    static_assert(kFloat || Bits <= sizeof(type) * 8u, "the member is too narrow for the field");

    template <typename V>
    static bool put(const V& value, uint8_t* data, unsigned position)
    {
        uint32_t bits = 0;
        if constexpr (kFloat) {
            if constexpr (Bits == 16u) {
                if (!dpt_detail::float16Bits(value.*Member, bits)) {
                    return false;
                }
            } else {
                bits = std::bit_cast<uint32_t>(static_cast<float>(value.*Member));
                if ((bits & 0x7F800000u) == 0x7F800000u) {  // infinite or not a number
                    return false;
                }
            }
        } else {
            const auto number = toNumber(value.*Member);
            if (!inRange(number)) {
                return false;
            }
            bits = static_cast<uint32_t>(number);
        }
        dpt_detail::putBits(data, position, Bits, bits);
        return true;
    }

    template <typename V>
    static bool get(const uint8_t* data, unsigned position, V& value)
    {
        const uint32_t bits = dpt_detail::getBits(data, position, Bits);
        if constexpr (kFloat) {
            if constexpr (Bits == 16u) {
                value.*Member = dpt_detail::float16Value(bits);
            } else {
                value.*Member = std::bit_cast<float>(bits);
            }
        } else {
            int64_t number = bits;
            if constexpr (std::is_signed_v<number_type> && !std::is_same_v<type, char>) {
                if ((bits >> (Bits - 1u)) != 0u) {
                    number -= int64_t{1} << Bits;
                }
            }
            if (!inRange(number)) {
                return false;
            }
            if constexpr (isDptScaled<type>) {
                value.*Member = type::fromRaw(static_cast<number_type>(number));
            } else {
                value.*Member = static_cast<type>(number);
            }
        }
        return true;
    }

    static constexpr void notation(dpt_detail::Notation& out) { out.add(dpt_detail::notationLetter<type>(), Bits); }

private:
    template <typename T>
    struct Number { using type = T; };
    template <typename T> requires std::is_enum_v<T>
    struct Number<T> { using type = std::underlying_type_t<T>; };
    template <typename T> requires isDptScaled<T>
    struct Number<T> { using type = typename T::raw_type; };
    using number_type = typename Number<type>::type;

    static constexpr int64_t toNumber(const type& value)
    {
        if constexpr (isDptScaled<type>) {
            return value.raw();
        } else if constexpr (std::is_same_v<type, char>) {
            return static_cast<uint8_t>(value);
        } else {
            return static_cast<int64_t>(value);
        }
    }

    static constexpr bool inRange(int64_t number)
    {
        constexpr bool isSigned = std::is_signed_v<number_type> && !std::is_same_v<type, char>;
        constexpr int64_t lowest = isSigned ? -(int64_t{1} << (Bits - 1u)) : 0;
        constexpr int64_t highest = (int64_t{1} << (isSigned ? Bits - 1u : Bits)) - 1;
        return number >= (Min > lowest ? Min : lowest) && number <= (Max < highest ? Max : highest);
    }
};

/// A flag that is 0 on the bus when the member is true ("0 = valid").
template <auto Member>
struct InvertedFlag {
    static constexpr unsigned kBits = 1;
    template <typename V>
    static bool put(const V& value, uint8_t* data, unsigned position)
    {
        dpt_detail::putBits(data, position, 1u, value.*Member ? 0u : 1u);
        return true;
    }
    template <typename V>
    static bool get(const uint8_t* data, unsigned position, V& value)
    {
        value.*Member = dpt_detail::getBits(data, position, 1u) == 0u;
        return true;
    }
    static constexpr void notation(dpt_detail::Notation& out) { out.add('B', 1u); }
};

/// @p Bits bits sent as 0. Ignored on reception, or with @p Checked refused
/// unless 0, for the types whose clause says so.
template <unsigned Bits, bool Checked = false>
struct Reserved {
    static constexpr unsigned kBits = Bits;
    template <typename V>
    static bool put(const V&, uint8_t*, unsigned)
    {
        return true;  // encode() starts from zeroes
    }
    template <typename V>
    static bool get(const uint8_t* data, unsigned position, V&)
    {
        return !Checked || dpt_detail::getBits(data, position, Bits) == 0u;
    }
    static constexpr void notation(dpt_detail::Notation& out) { out.add('r', Bits); }
};

/// The member @p Member, laid out as the DptFields @p Codec.
template <auto Member, typename Codec>
struct Nested {
    static constexpr bool kFloat = Codec::kFloat;
    static constexpr unsigned kBits = Codec::kBits;
    template <typename V>
    static bool put(const V& value, uint8_t* data, unsigned position)
    {
        return Codec::put(value.*Member, data, position);
    }
    template <typename V>
    static bool get(const uint8_t* data, unsigned position, V& value)
    {
        return Codec::get(data, position, value.*Member);
    }
    static constexpr void notation(dpt_detail::Notation& out) { Codec::notation(out); }
};

/// Each element of the array member @p Member, laid out as the DptFields @p Codec.
template <auto Member, typename Codec>
struct NestedArray {
    static constexpr bool kFloat = Codec::kFloat;
    using array_type = typename dpt_detail::MemberOf<Member>::type;
    static constexpr size_t kCount = std::tuple_size_v<array_type>;
    static constexpr unsigned kBits = static_cast<unsigned>(kCount) * Codec::kBits;
    template <typename V>
    static bool put(const V& value, uint8_t* data, unsigned position)
    {
        for (const auto& element : value.*Member) {
            if (!Codec::put(element, data, position)) {
                return false;
            }
            position += Codec::kBits;
        }
        return true;
    }
    template <typename V>
    static bool get(const uint8_t* data, unsigned position, V& value)
    {
        for (auto& element : value.*Member) {
            if (!Codec::get(data, position, element)) {
                return false;
            }
            position += Codec::kBits;
        }
        return true;
    }
    static constexpr void notation(dpt_detail::Notation& out)
    {
        for (size_t i = 0; i < kCount; ++i) {
            Codec::notation(out);
        }
    }
};

// ─── Codecs ──────────────────────────────────────────────────────────────────

namespace dpt_detail {
struct NoFamily {};
template <typename Field>
concept FloatField = Field::kFloat;
template <typename... Fields>
using FamilyOf = std::conditional_t<(FloatField<Fields> || ...), DptFamilyFloat, NoFamily>;
} // namespace dpt_detail

/// A codec for the struct @p V: its fields in the order of the bus, most
/// significant bit first.
template <typename V, typename... Fields>
struct DptFields : dpt_detail::FamilyOf<Fields...> {
    static constexpr bool kFloat = (dpt_detail::FloatField<Fields> || ...);
    using Value = V;
    static constexpr unsigned kBits = (0u + ... + Fields::kBits);
    static constexpr DptFormat kFormat{static_cast<uint16_t>(kBits)};
    static_assert(kBits % 8u == 0u || kBits < 8u, "the fields do not add up to whole octets");

    static util::Result<size_t> encode(const Value& value, std::span<uint8_t> data)
    {
        if (data.size() < kFormat.octets()) {
            return util::ErrorCode::BufferTooSmall;
        }
        for (size_t i = 0; i < kFormat.octets(); ++i) {
            data[i] = 0u;
        }
        if (!put(value, data.data(), kFormat.octets() * 8u - kBits)) {
            return util::ErrorCode::InvalidParameter;
        }
        return size_t{kFormat.octets()};
    }

    /// @p value is only changed if the whole of @p data is valid.
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value)
    {
        if (data.size() != kFormat.octets()) {
            return util::ErrorCode::SizeMismatch;
        }
        Value decoded{};
        if (!get(data.data(), kFormat.octets() * 8u - kBits, decoded)) {
            return util::ErrorCode::InvalidParameter;
        }
        value = decoded;
        return util::Result<void>::ok();
    }

    static bool put(const Value& value, uint8_t* data, unsigned position)
    {
        return ([&] {
            const bool ok = Fields::put(value, data, position);
            position += Fields::kBits;
            return ok;
        }() && ...);
    }

    static bool get(const uint8_t* data, unsigned position, Value& value)
    {
        return ([&] {
            const bool ok = Fields::get(data, position, value);
            position += Fields::kBits;
            return ok;
        }() && ...);
    }

    static constexpr void notation(dpt_detail::Notation& out) { (Fields::notation(out), ...); }
};

/// The layout of a DptFields codec as 03/07/02 writes it, e.g. "U16U16U8r5B3".
template <typename Codec>
constexpr std::array<char, 160> dptNotation()
{
    dpt_detail::Notation out;
    Codec::notation(out);
    out.flush();
    return out.text;
}

/// A codec for a value that is one field.
template <typename T, unsigned Bits, DptNumeric Numeric = DptNumeric::None,
          int64_t Min = std::numeric_limits<int64_t>::min(), int64_t Max = std::numeric_limits<int64_t>::max()>
struct DptSingle : std::conditional_t<std::is_floating_point_v<T>, DptFamilyFloat, dpt_detail::NoFamily> {
private:
    struct Holder { T value{}; };
    using Fields = DptFields<Holder, Field<&Holder::value, Bits, Min, Max>>;

public:
    using Value = T;
    static constexpr unsigned kBits = Bits;
    static constexpr DptFormat kFormat{static_cast<uint16_t>(Bits), Numeric};

    static util::Result<size_t> encode(const Value& value, std::span<uint8_t> data)
    {
        return Fields::encode(Holder{value}, data);
    }
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value)
    {
        Holder holder;
        const auto result = Fields::decode(data, holder);
        if (result.isOk()) {
            value = holder.value;
        }
        return result;
    }
    static constexpr void notation(dpt_detail::Notation& out) { Fields::notation(out); }
};

/// An enumeration. Values above @p Max are reserved by the type and refused.
template <typename E, unsigned Bits = 8, int64_t Max = std::numeric_limits<int64_t>::max()>
    requires std::is_enum_v<E>
struct DptEnum : DptSingle<E, Bits, DptNumeric::None, 0, Max> {};

/// A DptScaled number.
template <typename T>
    requires isDptScaled<T>
struct DptScaledCodec
    : DptSingle<T, sizeof(T) * 8u,
                std::is_signed_v<typename T::raw_type> ? DptNumeric::Signed : DptNumeric::Unsigned> {};

} // namespace application
} // namespace knx
