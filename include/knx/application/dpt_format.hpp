// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file dpt_format.hpp
 * @brief The width of a datapoint type, and how its octets compare. See dpt.hpp.
 */

#pragma once

#include <cstdint>

namespace knx {
namespace application {

/// How the octets of a value read as a number, for the send-on-change threshold,
/// and whether they may be fewer than the width.
enum class DptNumeric : uint8_t {
    None = 0,  ///< Not a number: any difference is a change.
    Unsigned,  ///< Big-endian, 1…64 bits.
    Signed,    ///< Big-endian two's complement, whole octets, up to 64 bits.
    Float16,   ///< DPT 9.
    Float32,   ///< IEEE 754 single precision.
    VariableText,  ///< Not a number: text of any length up to the width, ended by a NUL.
    DateTimeText,  ///< The same after the eight octets of a DPT 19 value.
};

/**
 * @brief What the runtime has to know of a type: its width and how to compare it.
 *
 * The width sizes the value's storage and gives the Group Object Descriptor and
 * the ETS `ObjectSize`. Two octets, kept in the port table in flash.
 */
class DptFormat {
public:
    /// Unknown width: raw octets up to KNX_MAX_GROUP_OBJECT_PAYLOAD_BYTES.
    constexpr DptFormat() = default;

    /// @p bits is 1…7, or a multiple of 8 up to 2040.
    constexpr DptFormat(uint16_t bits, DptNumeric numeric = DptNumeric::None)
        : _octets(static_cast<uint8_t>((bits + 7u) / 8u))
        , _kind(static_cast<uint8_t>((static_cast<unsigned>(numeric) << 4) | (bits % 8u)))
    {
    }

    /// Width on the bus in bits; 0 when unknown.
    constexpr uint16_t bits() const
    {
        const uint16_t partial = _kind & 0x07u;
        return partial != 0u ? partial : static_cast<uint16_t>(_octets * 8u);
    }
    /// Width in whole octets, a value of less than an octet taking one.
    constexpr uint8_t octets() const { return _octets; }
    /// Fewest octets of a value: octets(), unless the type ends in a text of
    /// variable length.
    constexpr uint8_t minOctets() const
    {
        return numeric() == DptNumeric::VariableText ? 1u : numeric() == DptNumeric::DateTimeText ? 9u : _octets;
    }
    constexpr bool isVariable() const { return minOctets() != _octets; }
    constexpr DptNumeric numeric() const { return static_cast<DptNumeric>(_kind >> 4); }

    constexpr bool operator==(const DptFormat&) const = default;

private:
    uint8_t _octets{0};
    uint8_t _kind{0};  // numeric in the high nibble, bits of a partial octet in the low
};

} // namespace application
} // namespace knx
