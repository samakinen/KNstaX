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
 *     struct Blind {
 *         value::Scaling height{};
 *         bool valid{false};
 *         using Layout = DptFields<Blind, Field<&Blind::height, 8>, Reserved<7>, Flag<&Blind::valid>>;
 *     };
 *     using MyBlind = DptType<Blind::Layout, 60001, 1>;
 *
 * A struct whose fields depend on each other also has `bool normalise()`: it
 * clears what the other fields declare void, and returns false for a value that
 * is not allowed. It runs on what is sent (a copy) and on what is received.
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
#include <optional>
#include <span>
#include <string_view>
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

// ─── Bits ────────────────────────────────────────────────────────────────────

namespace dpt_detail {

/// Write the low @p width bits (up to 32) of @p value at @p position, counted
/// from the most significant bit of the first octet.
void putBits(uint8_t* data, unsigned position, unsigned width, uint32_t value);
uint32_t getBits(const uint8_t* data, unsigned position, unsigned width);

/// The last @p octets octets (up to 4) of @p word, into @p data.
util::Result<size_t> storeWord(uint32_t word, std::span<uint8_t> data, unsigned octets);
/// The word that @p octets octets are; false if @p data has another size.
bool loadWord(std::span<const uint8_t> data, unsigned octets, uint32_t& word);

// What fields are written to and read from, one after the other, up to 32 bits
// at a time. A layout of up to 32 bits is put together in a register, which
// takes a fraction of the code; a longer one goes to the octets directly.
struct WordWriter {
    uint32_t word{0};
    void put(unsigned width, uint32_t value)
    {
        word = width >= 32u ? value : (word << width) | (value & ((uint32_t{1} << width) - 1u));
    }
};
struct WordReader {
    uint32_t word;
    unsigned left;  ///< bits not read yet
    uint32_t get(unsigned width)
    {
        left -= width;
        return width >= 32u ? word : (word >> left) & ((uint32_t{1} << width) - 1u);
    }
};
struct OctetWriter {
    uint8_t* data;
    unsigned position{0};
    void put(unsigned width, uint32_t value)
    {
        putBits(data, position, width, value);
        position += width;
    }
};
struct OctetReader {
    const uint8_t* data;
    unsigned position{0};
    uint32_t get(unsigned width)
    {
        position += width;
        return getBits(data, position - width, width);
    }
};

/// @p text, and NULs up to @p octets.
void putText(uint8_t* data, unsigned octets, std::string_view text);
/// The length of the text in @p octets octets, up to the first NUL.
unsigned textLength(const uint8_t* data, unsigned octets);
/// The most of @p text that fits in @p octets without cutting a UTF-8 character.
size_t utf8Length(std::string_view text, size_t octets);

/// 03/07/02 §3.10, M E E E E M…M: 0.01 · mantissa · 2^exponent, the mantissa in
/// two's complement with its sign first. 7FFFh is "invalid data", here NaN.
inline constexpr uint32_t kFloat16Invalid = 0x7FFFu;

/// The 16 bits of a DPT 9 value; nothing if it has none. For constants: at run
/// time call float16Bits(), which is in the library once.
constexpr std::optional<uint32_t> float16Encoded(float value)
{
    if (value != value) {
        return kFloat16Invalid;
    }
    // Each exponent's mantissa is rounded once, from the value itself: rounding
    // the previous exponent's already-rounded mantissa again (halving it) can
    // land one step off the nearest code.
    double steps = static_cast<double>(value) * 100.0;
    for (uint32_t exponent = 0; exponent <= 15u; ++exponent, steps /= 2.0) {
        if (!(steps > -2048.5 && steps < 2047.5)) {
            continue;
        }
        const auto mantissa = static_cast<int32_t>(steps < 0.0 ? steps - 0.5 : steps + 0.5);
        const uint32_t bits =
            (mantissa < 0 ? 0x8000u : 0u) | (exponent << 11) | (static_cast<uint32_t>(mantissa) & 0x07FFu);
        // The only finite value that rounds onto 7FFFh lies above the range.
        return bits != kFloat16Invalid ? std::optional<uint32_t>(bits) : std::nullopt;
    }
    return std::nullopt;
}
constexpr float float16Decoded(uint32_t bits)
{
    if (bits == kFloat16Invalid) {
        return std::numeric_limits<float>::quiet_NaN();
    }
    const auto mantissa = static_cast<int32_t>(bits & 0x07FFu) - ((bits & 0x8000u) != 0u ? 2048 : 0);
    // Divided by 100, not multiplied by 0.01f: the division is correctly
    // rounded, so 0.3 reads back as the 0.3f of the source.
    return static_cast<float>(mantissa * (int32_t{1} << ((bits >> 11) & 0x0Fu))) / 100.0f;
}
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

/// A formula under construction; neighbouring reserved bits, flags and
/// characters add up.
struct Notation {
    std::array<char, 160> text{};
    size_t length{0};
    char letter{0};
    unsigned bits{0};

    constexpr void add(char kind, unsigned width)
    {
        if (kind == letter && (kind == 'r' || kind == 'B' || kind == 'A')) {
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

    static_assert((Bits >= 1u && Bits <= 32u) || Bits == 64u);
    static_assert(!std::is_same_v<type, bool> || Bits == 1u, "a flag is one bit");
    static_assert(!kFloat || Bits == 16u || Bits == 32u, "a float is 16 or 32 bits");
    static_assert(kFloat || Bits <= sizeof(type) * 8u, "the member is too narrow for the field");

    template <typename V, typename Out>
    static bool put(const V& value, Out& out)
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
            if constexpr (Bits == 64u) {
                out.put(32u, static_cast<uint32_t>(static_cast<uint64_t>(number) >> 32));
                out.put(32u, static_cast<uint32_t>(number));
                return true;
            }
            bits = static_cast<uint32_t>(number);
        }
        out.put(Bits < 32u ? Bits : 32u, bits);
        return true;
    }

    template <typename V, typename In>
    static bool get(In& in, V& value)
    {
        const uint32_t bits = in.get(Bits < 32u ? Bits : 32u);
        if constexpr (Bits == 64u) {
            value.*Member = static_cast<type>((uint64_t{bits} << 32) | in.get(32u));
        } else if constexpr (kFloat) {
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
        if constexpr (Bits == 64u) {
            static_assert(std::is_signed_v<number_type>, "no type has an unsigned number of 64 bits");
            return number >= Min && number <= Max;
        } else {
            constexpr bool isSigned = std::is_signed_v<number_type> && !std::is_same_v<type, char>;
            constexpr int64_t lowest = isSigned ? -(int64_t{1} << (Bits - 1u)) : 0;
            constexpr int64_t highest = (int64_t{1} << (isSigned ? Bits - 1u : Bits)) - 1;
            return number >= (Min > lowest ? Min : lowest) && number <= (Max < highest ? Max : highest);
        }
    }
};

/// One flag.
template <auto Member>
using Flag = Field<Member, 1u>;

/// @p Inner under another letter of the standard's notation.
template <char Letter, typename Inner>
struct FieldAs : Inner {
    static constexpr void notation(dpt_detail::Notation& out) { out.add(Letter, Inner::kBits); }
};
/// @p Bits flags kept as a number, bit 0 the least significant.
template <auto Member, unsigned Bits>
using Mask = FieldAs<'B', Field<Member, Bits>>;
/// An enumeration kept as a number, as another document or field gives its values.
template <auto Member, unsigned Bits, int64_t Max = std::numeric_limits<int64_t>::max()>
using Code = FieldAs<'N', Field<Member, Bits, 0, Max>>;

/// A number of which the bus carries the distance from @p Base.
template <auto Member, unsigned Bits, uint32_t Base>
struct OffsetField {
    using type = typename dpt_detail::MemberOf<Member>::type;
    static constexpr unsigned kBits = Bits;
    template <typename V, typename Out>
    static bool put(const V& value, Out& out)
    {
        const uint32_t number = value.*Member;
        if (number < Base || ((number - Base) >> Bits) != 0u) {
            return false;
        }
        out.put(Bits, number - Base);
        return true;
    }
    template <typename V, typename In>
    static bool get(In& in, V& value)
    {
        value.*Member = static_cast<type>(Base + in.get(Bits));
        return true;
    }
    static constexpr void notation(dpt_detail::Notation& out) { out.add('U', Bits); }
};

/// A number as @p Digits decimal digits of four bits.
template <auto Member, unsigned Digits>
struct DigitsField {
    static constexpr unsigned kBits = Digits * 4u;
    static_assert(kBits <= 32u);
    template <typename V, typename Out>
    static bool put(const V& value, Out& out)
    {
        uint32_t number = value.*Member;
        uint32_t digits = 0;
        for (unsigned shift = 0; shift < kBits; shift += 4u) {
            digits |= (number % 10u) << shift;
            number /= 10u;
        }
        out.put(kBits, digits);
        return number == 0u;
    }
    template <typename V, typename In>
    static bool get(In& in, V& value)
    {
        const uint32_t digits = in.get(kBits);
        uint32_t number = 0;
        for (unsigned shift = kBits; shift != 0u; shift -= 4u) {
            const uint32_t digit = (digits >> (shift - 4u)) & 0xFu;
            if (digit > 9u) {
                return false;
            }
            number = number * 10u + digit;
        }
        value.*Member = number;
        return true;
    }
    static constexpr void notation(dpt_detail::Notation& out)
    {
        for (unsigned i = 0; i < Digits; ++i) {
            out.add('U', 4u);
        }
    }
};

/// A value::Text in @p Octets octets, NULs after its end. @p Ascii: characters
/// above 7Fh are not sent; received ones are passed on.
template <auto Member, unsigned Octets, bool Ascii = false>
struct TextField {
    using type = typename dpt_detail::MemberOf<Member>::type;
    static constexpr unsigned kBits = Octets * 8u;
    static_assert(type::kCapacity <= Octets);
    template <typename V, typename Out>
    static bool put(const V& value, Out& out)
    {
        const std::string_view text = value.*Member;
        if constexpr (Ascii) {
            for (const char c : text) {
                if ((static_cast<uint8_t>(c) & 0x80u) != 0u) {
                    return false;
                }
            }
        }
        for (size_t i = 0; i < Octets; ++i) {
            out.put(8u, i < text.size() ? static_cast<uint8_t>(text[i]) : 0u);
        }
        return true;
    }
    template <typename V, typename In>
    static bool get(In& in, V& value)
    {
        std::array<uint8_t, Octets> text;
        for (uint8_t& octet : text) {
            octet = static_cast<uint8_t>(in.get(8u));
        }
        value.*Member = type(std::string_view(reinterpret_cast<const char*>(text.data()),
                                              dpt_detail::textLength(text.data(), Octets)));
        return true;
    }
    static constexpr void notation(dpt_detail::Notation& out) { out.add('A', kBits); }
};

/// A flag that is 0 on the bus when the member is true ("0 = valid").
template <auto Member>
struct InvertedFlag {
    static constexpr unsigned kBits = 1;
    template <typename V, typename Out>
    static bool put(const V& value, Out& out)
    {
        out.put(1u, value.*Member ? 0u : 1u);
        return true;
    }
    template <typename V, typename In>
    static bool get(In& in, V& value)
    {
        value.*Member = in.get(1u) == 0u;
        return true;
    }
    static constexpr void notation(dpt_detail::Notation& out) { out.add('B', 1u); }
};

/// @p Bits bits sent as 0. Ignored on reception, or with @p Checked refused
/// unless 0, for the types whose clause says so.
template <unsigned Bits, bool Checked = false>
struct Reserved {
    static constexpr unsigned kBits = Bits;
    static_assert(Bits <= 32u);
    template <typename V, typename Out>
    static bool put(const V&, Out& out)
    {
        out.put(Bits, 0u);
        return true;
    }
    template <typename V, typename In>
    static bool get(In& in, V&)
    {
        const uint32_t bits = in.get(Bits);
        return !Checked || bits == 0u;
    }
    static constexpr void notation(dpt_detail::Notation& out) { out.add('r', Bits); }
};

/// The member @p Member, laid out as the DptFields @p Codec.
template <auto Member, typename Codec>
struct Nested {
    static constexpr bool kFloat = Codec::kFloat;
    static constexpr unsigned kBits = Codec::kBits;
    template <typename V, typename Out>
    static bool put(const V& value, Out& out)
    {
        return Codec::put(value.*Member, out);
    }
    template <typename V, typename In>
    static bool get(In& in, V& value)
    {
        return Codec::get(in, value.*Member);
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
    template <typename V, typename Out>
    static bool put(const V& value, Out& out)
    {
        for (const auto& element : value.*Member) {
            if (!Codec::put(element, out)) {
                return false;
            }
        }
        return true;
    }
    template <typename V, typename In>
    static bool get(In& in, V& value)
    {
        for (auto& element : value.*Member) {
            if (!Codec::get(in, element)) {
                return false;
            }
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
        if constexpr (kBits <= 32u) {
            dpt_detail::WordWriter out;
            if (!put(value, out)) {
                return util::ErrorCode::InvalidParameter;
            }
            return dpt_detail::storeWord(out.word, data, kFormat.octets());
        } else {
            if (data.size() < kFormat.octets()) {
                return util::ErrorCode::BufferTooSmall;
            }
            dpt_detail::OctetWriter out{data.data()};
            if (!put(value, out)) {
                return util::ErrorCode::InvalidParameter;
            }
            return size_t{kFormat.octets()};
        }
    }

    /// @p value is only changed if the whole of @p data is valid.
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value)
    {
        Value decoded{};
        bool ok = false;
        if constexpr (kBits <= 32u) {
            dpt_detail::WordReader in{0, kBits};
            if (!dpt_detail::loadWord(data, kFormat.octets(), in.word)) {
                return util::ErrorCode::SizeMismatch;
            }
            ok = get(in, decoded);
        } else {
            if (data.size() != kFormat.octets()) {
                return util::ErrorCode::SizeMismatch;
            }
            dpt_detail::OctetReader in{data.data()};
            ok = get(in, decoded);
        }
        if (!ok) {
            return util::ErrorCode::InvalidParameter;
        }
        value = decoded;
        return util::Result<void>::ok();
    }

    template <typename Out>
    static bool put(const Value& value, Out& out)
    {
        if constexpr (kNormalised) {
            Value normalised = value;
            return normalised.normalise() && putFields(normalised, out);
        } else {
            return putFields(value, out);
        }
    }

    template <typename In>
    static bool get(In& in, Value& value)
    {
        const bool ok = (Fields::get(in, value) && ...);
        if constexpr (kNormalised) {
            return ok && value.normalise();
        } else {
            return ok;
        }
    }

    static constexpr void notation(dpt_detail::Notation& out) { (Fields::notation(out), ...); }

private:
    static constexpr bool kNormalised = requires(Value& value) {
        { value.normalise() } -> std::same_as<bool>;
    };

    template <typename Out>
    static bool putFields(const Value& value, Out& out)
    {
        return (Fields::put(value, out) && ...);
    }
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
    static constexpr bool kFloat = std::is_floating_point_v<T>;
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
    template <typename Out>
    static bool put(const Value& value, Out& out)
    {
        return Fields::put(Holder{value}, out);
    }
    template <typename In>
    static bool get(In& in, Value& value)
    {
        Holder holder;
        const bool ok = Fields::get(in, holder);
        value = holder.value;
        return ok;
    }
    static constexpr void notation(dpt_detail::Notation& out) { Fields::notation(out); }
};

/// The enumeration of @p Last, its highest value. Higher ones are reserved by
/// the type and refused.
template <auto Last, unsigned Bits = 8>
    requires std::is_enum_v<decltype(Last)>
struct DptEnum : DptSingle<decltype(Last), Bits, DptNumeric::None, 0, static_cast<int64_t>(Last)> {};

/// @p Bits flags kept as a number, bit 0 the least significant.
template <typename T, unsigned Bits = sizeof(T) * 8u>
struct DptMask : DptSingle<T, Bits> {
    static constexpr void notation(dpt_detail::Notation& out) { out.add('B', Bits); }
};

/// A DptScaled number.
template <typename T>
    requires isDptScaled<T>
struct DptScaledCodec
    : DptSingle<T, sizeof(T) * 8u,
                std::is_signed_v<typename T::raw_type> ? DptNumeric::Signed : DptNumeric::Unsigned> {};

} // namespace application
} // namespace knx
