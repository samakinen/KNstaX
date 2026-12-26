// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file dpt.hpp
 * @brief Datapoint types (03/07/02): how a value is written on the bus.
 *
 * A datapoint type is a codec and a number, joined by DptType:
 *
 *     using Temperature = DptType<Dpt9, 9, 1>;   // DPT 9.001
 *
 * The catalogue (dpt_catalog.inc, namespace dpt) is a list of such lines, and a
 * product adds its own the same way: a standard sub-type the catalogue does not
 * name, or a type of its own with its own codec. Main and sub numbers from
 * 60 000 are the manufacturer's (03/07/02 §1.2). A codec is any type with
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
#include <string>
#include <type_traits>
#include "knx/config.hpp"
#include "knx/util/result.hpp"

namespace knx {
namespace application {

/// A datapoint type's number, e.g. {9, 1} for DPT 9.001; sub 0 is "any".
struct DptId {
    uint16_t main{0};
    uint16_t sub{0};

    constexpr DptId() = default;
    constexpr DptId(uint16_t mainNumber, uint16_t subNumber = 0)
        : main(mainNumber)
        , sub(subNumber)
    {
    }

    constexpr bool operator==(const DptId&) const = default;
};

/// How the octets of a value read as a number, for the send-on-change threshold.
enum class DptNumeric : uint8_t {
    None = 0,  ///< Not a number: any difference is a change.
    Unsigned,  ///< Big-endian, 1…64 bits.
    Signed,    ///< Big-endian two's complement, whole octets, up to 64 bits.
    Float16,   ///< DPT 9.
    Float32,   ///< IEEE 754 single precision.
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
    constexpr DptNumeric numeric() const { return static_cast<DptNumeric>(_kind >> 4); }

    constexpr bool operator==(const DptFormat&) const = default;

private:
    uint8_t _octets{0};
    uint8_t _kind{0};  // numeric in the high nibble, bits of a partial octet in the low
};

/// A type as the runtime sees it: number and format. 6 bytes.
struct DptDescriptor {
    DptId id{};
    DptFormat format{};

    constexpr bool operator==(const DptDescriptor&) const = default;
};

/// Bases of the codecs a build can configure out (Kconfig KNX_DPT_*).
struct DptFamilyFloat {};
struct DptFamilyTime {};
struct DptFamilyString {};
struct DptFamilyColour {};
struct DptFamilyAccess {};

/// Whether @p Codec is part of this build.
template <typename Codec>
inline constexpr bool dptCodecEnabled = (KNX_FEATURE_DPT_FLOAT || !std::is_base_of_v<DptFamilyFloat, Codec>)
    && (KNX_FEATURE_DPT_TIME || !std::is_base_of_v<DptFamilyTime, Codec>)
    && (KNX_FEATURE_DPT_STRING || !std::is_base_of_v<DptFamilyString, Codec>)
    && (KNX_FEATURE_DPT_COLOUR || !std::is_base_of_v<DptFamilyColour, Codec>)
    && (KNX_FEATURE_DPT_ACCESS || !std::is_base_of_v<DptFamilyAccess, Codec>);

template <typename Codec>
concept DptCodec = requires(const typename Codec::Value& value, typename Codec::Value& out,
                            std::span<uint8_t> octets, std::span<const uint8_t> received) {
    { Codec::kFormat } -> std::convertible_to<DptFormat>;
    { Codec::encode(value, octets) } -> std::same_as<util::Result<size_t>>;
    { Codec::decode(received, out) } -> std::same_as<util::Result<void>>;
};

/// A datapoint type: codec, main number, sub number. See the file comment.
template <typename Codec, uint16_t Main, uint16_t Sub = 0>
struct DptType {
    static_assert(KNX_FEATURE_DPT_FLOAT || !std::is_base_of_v<DptFamilyFloat, Codec>,
                  "DPT 9, 14, 222 and 255 (floating point) are configured out of this build: "
                  "enable KNX_DPT_FLOAT (CONFIG_KNX_DPT_FLOAT=y) or use an integer datapoint type");
    static_assert(KNX_FEATURE_DPT_TIME || !std::is_base_of_v<DptFamilyTime, Codec>,
                  "DPT 10, 11 and 19 (time and date) are configured out of this build: "
                  "enable KNX_DPT_TIME (CONFIG_KNX_DPT_TIME=y)");
    static_assert(KNX_FEATURE_DPT_STRING || !std::is_base_of_v<DptFamilyString, Codec>,
                  "DPT 4 and 16 (character and string) are configured out of this build: "
                  "enable KNX_DPT_STRING (CONFIG_KNX_DPT_STRING=y)");
    static_assert(KNX_FEATURE_DPT_COLOUR || !std::is_base_of_v<DptFamilyColour, Codec>,
                  "DPT 232, 242 to 244 and 249 to 254 (colour) are configured out of this build: "
                  "enable KNX_DPT_COLOUR (CONFIG_KNX_DPT_COLOUR=y)");
    static_assert(KNX_FEATURE_DPT_ACCESS || !std::is_base_of_v<DptFamilyAccess, Codec>,
                  "DPT 15 (access identification) is configured out of this build: "
                  "enable KNX_DPT_ACCESS (CONFIG_KNX_DPT_ACCESS=y)");
    static_assert(DptCodec<Codec>, "a datapoint codec needs Value, kFormat, encode() and decode(); see dpt.hpp");
    static_assert(Codec::kFormat.bits() != 0u, "a datapoint codec's kFormat needs the width on the bus");

    using codec = Codec;
    using value_type = typename Codec::Value;

    static constexpr DptId id{Main, Sub};
    static constexpr DptFormat format = Codec::kFormat;
    static constexpr DptDescriptor descriptor{id, format};

    static util::Result<size_t> encode(const value_type& value, std::span<uint8_t> data)
    {
        return Codec::encode(value, data);
    }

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

// ─── Values ──────────────────────────────────────────────────────────────────

struct Dpt2Value {
    bool control{false};
    bool value{false};
};

struct Dpt3Value {
    bool control{false};
    uint8_t stepCode{0};
};

/// DPT 10.001 DPT_TimeOfDay (03_07_02 §3.11).
struct Dpt10Value {
    uint8_t dayOfWeek{0};  ///< 0 = no day, 1 = Monday … 7 = Sunday
    uint8_t hour{0};       ///< 0…23
    uint8_t minute{0};     ///< 0…59
    uint8_t second{0};     ///< 0…59
};

/// DPT 11.001 DPT_Date (03_07_02 §3.12).
struct Dpt11Value {
    uint8_t day{1};    ///< 1…31
    uint8_t month{1};  ///< 1…12
    /// Two-digit year as carried on the wire, 0…99. Century rule (§3.12):
    /// ≥ 90 is the 20th century, < 90 the 21st, i.e. 1990…2089; see fullYear().
    uint8_t year{0};

    constexpr uint16_t fullYear() const
    {
        return static_cast<uint16_t>(year >= 90u ? 1900u + year : 2000u + year);
    }
};

/// DPT 15.000 DPT_Access_Data (03_07_02 §3.16), U4U4U4U4U4U4B4N4.
struct Dpt15Value {
    /// Access identification code as a decimal number, 0…999 999: its six
    /// digits are D6 (most significant) … D1 on the wire.
    uint32_t accessCode{0};
    bool error{false};          ///< E: reading of the access code failed
    bool permission{false};     ///< P: access accepted
    bool readDirection{false};  ///< D: 0 = left to right, 1 = right to left
    bool encrypted{false};      ///< C: access information is ciphered
    uint8_t index{0};           ///< Index of the access code, 0…15
};

/// DPT 17.001 DPT_SceneNumber (03_07_02 §3.18), r2U6.
struct Dpt17Value {
    uint8_t sceneNumber{0};  ///< 0…63
};

struct Dpt18Value {
    uint8_t sceneNumber{0};
    bool learn{false};
};

/// DPT 19.001 DPT_DateTime (03_07_02 §3.20).
///
/// A field whose "not valid" flag is set (NY, ND, NDoW, NT, NWD) is
/// transmitted as zero and not range-checked on reception.
struct Dpt19Value {
    uint16_t year{1900};       ///< 1900…2155 (octet: year − 1900)
    uint8_t month{1};          ///< 1…12
    uint8_t day{1};            ///< 1…31
    uint8_t dayOfWeek{0};      ///< 0 = any day, 1 = Monday … 7 = Sunday
    uint8_t hour{0};           ///< 0…24; 24 only as 24:00:00 (Note 11)
    uint8_t minute{0};         ///< 0…59
    uint8_t second{0};         ///< 0…59
    bool fault{false};         ///< F
    bool workingDay{false};    ///< WD
    bool noWD{false};          ///< NWD: WD not valid
    bool noYear{false};        ///< NY
    bool noDate{false};        ///< ND: month and day not valid
    bool noDayOfWeek{false};   ///< NDoW
    bool noTime{false};        ///< NT: hour, minutes, seconds not valid
    bool suti{false};          ///< SUTI: summer time (hour already corrected)
    bool externalSync{false};  ///< CLQ: clock with external sync signal
    bool reliableSource{false};///< SRC: reliable synchronisation source
};

enum class Dpt20Mode : uint8_t {
    Auto = 0,
    Comfort = 1,
    Standby = 2,
    Economy = 3,
    BuildingProtection = 4,
};

struct Dpt232Value {
    uint8_t red{0};
    uint8_t green{0};
    uint8_t blue{0};
};

/// DPT 242.600 DPT_Colour_xyY (03_07_02 §6.9), U16U16U8r6B2.
struct Dpt242Value {
    uint16_t x{0};               ///< x × 65 535
    uint16_t y{0};               ///< y × 65 535
    uint8_t brightness{0};       ///< as DPT 5.001 (0…255 = 0…100 %)
    bool colourValid{false};     ///< C: x and y valid
    bool brightnessValid{false}; ///< B: brightness valid
};

/// DPT 243.600 DPT_Colour_Transition_xyY (03_07_02 §6.10), U16U16U16U8r6B2.
struct Dpt243Value {
    uint16_t timePeriod{0};      ///< fading time, 100 ms units (as DPT 7.004)
    uint16_t x{0};
    uint16_t y{0};
    uint8_t brightness{0};
    bool colourValid{false};
    bool brightnessValid{false};
};

/// DPT 244.600 DPT_Converter_Status (03_07_02 §6.11), N4B4N2N2N2N2.
struct Dpt244Value {
    uint8_t mode{0};                     ///< CM, 0…9 (10…15 reserved)
    bool hardwiredInhibitActive{false};  ///< HS bit 0
    bool hardwiredSwitchOn{false};       ///< HS bit 1
    uint8_t functionTestPending{0};      ///< FP, 0…2 (3 reserved)
    uint8_t durationTestPending{0};      ///< DP, 0…2
    uint8_t partialDurationTestPending{0}; ///< PP, 0…2
    uint8_t failure{0};                  ///< CF, 0…2
};

/// DPT 26.001 DPT_SceneInfo (03_07_02 §3.25), r1b1U6.
struct Dpt26Value {
    uint8_t sceneNumber{0};  ///< 0…63
    bool inactive{false};    ///< b6: 0 = the scene is active, 1 = inactive
};

/// DPT 206 (03_07_02 §4.12), U16N8: a mode and when it takes over.
struct Dpt206Value {
    uint16_t delayMinutes{0};  ///< 0 = undefined
    uint8_t mode{0};           ///< of the enumeration the sub-type names, 0 = undefined
};

/// DPT 217.001 DPT_Version, U5U5U6.
struct Dpt217Value {
    uint8_t magic{0};     ///< 0…31
    uint8_t version{0};   ///< 0…31
    uint8_t revision{0};  ///< 0…63
};

/// DPT 219.001 DPT_AlarmInfo (03_07_02 §3.29), U8N8N8N8B8B8.
struct Dpt219Value {
    uint8_t logNumber{0};
    uint8_t alarmPriority{0};     ///< 0 = highest … 2, 3 = void (DPT_Priority)
    uint8_t applicationArea{0};   ///< DPT_ApplicationArea
    uint8_t errorClass{0};        ///< of the application area
    bool ackSupported{false};
    bool timeStampSupported{false};
    bool alarmTextSupported{false};
    bool errorCodeSupported{false};
    bool inAlarm{false};
    bool unacknowledged{false};
    bool locked{false};
};

/// DPT 221.001 DPT_SerNum (03_07_02 §3.30), N16U32.
struct Dpt221Value {
    uint16_t manufacturer{0};
    uint32_t number{0};
};

/// DPT 222 (03_07_02 §4.23), F16F16F16: three setpoints or setpoint shifts.
/// A NaN is "invalid data" (7FFFh), as in DPT 9.
struct Dpt222Value {
    float comfort{0.0f};
    float standby{0.0f};
    float economy{0.0f};
};

/// DPT 225, U16U8: a time and an 8-bit value (a percentage, or a tariff).
struct Dpt225Value {
    uint16_t time{0};  ///< in the unit of the sub-type: 100 ms (225.001, .002), minutes (.003)
    uint8_t value{0};
};

/// DPT 235.001 DPT_Tariff_ActiveEnergy (03_07_02 §3.48), V32U8r6B2. The two
/// validity bits are 1 for "not valid" on the bus; here they are what they say.
struct Dpt235Value {
    int32_t energyWh{0};
    uint8_t tariff{0};       ///< 0…254
    bool energyValid{true};
    bool tariffValid{true};
};

/// DPT 238 (03_07_02 §3.50, §6), B2U6: two flags and a 6-bit number. In
/// 238.001 the number is the scene, b6 "not active" and b7 "storage disabled";
/// in 238.600 it is the DALI address, b6 "lamp failure", b7 "ballast failure".
struct Dpt238Value {
    uint8_t number{0};  ///< 0…63
    bool bit6{false};
    bool bit7{false};
};

/// DPT 249.600 (03_07_02 §6.16), U16U16U8r5B3.
struct Dpt249Value {
    uint16_t timePeriod{0};         ///< transition time, 100 ms units
    uint16_t colourTemperature{0};  ///< K
    uint8_t brightness{0};          ///< as DPT 5.001
    bool timePeriodValid{false};
    bool colourTemperatureValid{false};
    bool brightnessValid{false};
};

/// DPT 250.600 (03_07_02 §6.17). A step is a DPT 3 value: control = increase,
/// stepCode 1…7, 0 = stop.
struct Dpt250Value {
    Dpt3Value colourTemperature{};
    Dpt3Value brightness{};
    bool colourTemperatureValid{false};
    bool brightnessValid{false};
};

/// DPT 251.600 DPT_Colour_RGBW (03_07_02 §6.18), U8U8U8U8r8r4B4.
struct Dpt251Value {
    uint8_t red{0};
    uint8_t green{0};
    uint8_t blue{0};
    uint8_t white{0};
    bool redValid{false};
    bool greenValid{false};
    bool blueValid{false};
    bool whiteValid{false};
};

/// DPT 252.600 DPT_Relative_Control_RGBW (03_07_02 §6.19); steps as in DPT 250.
struct Dpt252Value {
    Dpt3Value red{};
    Dpt3Value green{};
    Dpt3Value blue{};
    Dpt3Value white{};
    bool redValid{false};
    bool greenValid{false};
    bool blueValid{false};
    bool whiteValid{false};
};

/// DPT 253.600 DPT_Relative_Control_xyY (03_07_02 §6.20); steps as in DPT 250.
struct Dpt253Value {
    Dpt3Value saturation{};
    Dpt3Value colour{};
    Dpt3Value brightness{};
    bool saturationValid{false};
    bool colourValid{false};
    bool brightnessValid{false};
};

/// DPT 254.600 DPT_Relative_Control_RGB (03_07_02 §6.21); steps as in DPT 250.
struct Dpt254Value {
    Dpt3Value red{};
    Dpt3Value green{};
    Dpt3Value blue{};
};

/// DPT 255.001 DPT_GeographicalLocation (03_07_02 §3.52), F32F32, in degrees.
struct Dpt255Value {
    float longitude{0.0f};
    float latitude{0.0f};
};

// ─── Codecs ──────────────────────────────────────────────────────────────────

/**
 * @brief DPT 1 - Boolean
 */
struct Dpt1 {
    using Value = bool;
    static constexpr DptFormat kFormat{1, DptNumeric::Unsigned};
    static util::Result<size_t> encode(bool value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, bool& value);
};

/**
 * @brief DPT 5 - Unsigned integer (0-255)
 *
 * The value is the octet on the bus for every sub-type. For DPT 5.001
 * (dpt::Percent) 255 is 100 %: percentToScaling() and scalingToPercent()
 * convert.
 */
struct Dpt5 {
    using Value = uint8_t;
    static constexpr DptFormat kFormat{8, DptNumeric::Unsigned};
    static util::Result<size_t> encode(uint8_t value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, uint8_t& value);
};

/// A percentage (0..100, more counts as 100) as the octet of DPT 5.001.
constexpr uint8_t percentToScaling(uint8_t percent) noexcept {
    return static_cast<uint8_t>(((percent > 100u ? 100u : percent) * 255u + 50u) / 100u);
}

/// The octet of DPT 5.001 as a percentage, rounded to whole ones.
constexpr uint8_t scalingToPercent(uint8_t octet) noexcept {
    return static_cast<uint8_t>((octet * 100u + 127u) / 255u);
}

/**
 * @brief DPT 9 - Float (2 bytes), 03_07_02 §3.10
 *
 * FloatValue = 0.01 * M * 2^E, M 12-bit two's complement, E 0…15, encoded with
 * the smallest exponent that fits. 7FFFh denotes invalid data: it decodes to a
 * quiet NaN and a NaN encodes to it. ±Inf and values outside
 * [-671 088.64 … 670 433.28] are rejected.
 */
struct Dpt9 : DptFamilyFloat {
    using Value = float;
    static constexpr DptFormat kFormat{16, DptNumeric::Float16};
    static util::Result<size_t> encode(float value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, float& value);
};

/**
 * @brief DPT 2 - 1-bit controlled (priority/force)
 * 
 * 2 bits: control (bit 1) + value (bit 0)
 * Used for controlled switching with priority override
 */
struct Dpt2 {
    static constexpr DptFormat kFormat{2};
    using Value = Dpt2Value;

    static util::Result<size_t> encode(bool control, bool value, std::span<uint8_t> data);
    static util::Result<size_t> encode(const Value& val, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value);
};

/**
 * @brief DPT 3 - 3-bit controlled (dimming/blinds)
 * 
 * 4 bits: control (bit 3) + step code (bits 0-2)
 * Used for increase/decrease control (dimming, blinds)
 */
struct Dpt3 {
    static constexpr DptFormat kFormat{4};
    using Value = Dpt3Value;

    static util::Result<size_t> encode(bool control, uint8_t stepCode, std::span<uint8_t> data);
    static util::Result<size_t> encode(const Value& val, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value);
};

/**
 * @brief DPT 4 - Character (ASCII)
 * 
 * 8 bits: ASCII character (ISO-8859-1)
 */
struct Dpt4 : DptFamilyString {
    using Value = char;
    static constexpr DptFormat kFormat{8, DptNumeric::Unsigned};
    static util::Result<size_t> encode(char value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, char& value);
};

/**
 * @brief DPT 6 - 8-bit signed (-128 to 127)
 * 
 * Used for relative values, percentages with sign
 */
struct Dpt6 {
    using Value = int8_t;
    static constexpr DptFormat kFormat{8, DptNumeric::Signed};
    static util::Result<size_t> encode(int8_t value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, int8_t& value);
};

/**
 * @brief DPT 7 - 16-bit unsigned (0 to 65535)
 * 
 * Used for counters, time periods in ms
 */
struct Dpt7 {
    using Value = uint16_t;
    static constexpr DptFormat kFormat{16, DptNumeric::Unsigned};
    static util::Result<size_t> encode(uint16_t value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, uint16_t& value);
};

/**
 * @brief DPT 8 - 16-bit signed (-32768 to 32767)
 * 
 * Used for delta values, pulses
 */
struct Dpt8 {
    using Value = int16_t;
    static constexpr DptFormat kFormat{16, DptNumeric::Signed};
    static util::Result<size_t> encode(int16_t value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, int16_t& value);
};

/**
 * @brief DPT 10.001 DPT_TimeOfDay (03_07_02 §3.11)
 *
 * 3 octets N3U5r2U6r2U6: [N N N H H H H H] [0 0 M M M M M M] [0 0 S S S S S S]
 * Day: 0 = no day, 1 = Monday … 7 = Sunday; hour 0…23, minutes 0…59,
 * seconds 0…59. Reserved bits are sent as 0 and ignored on reception.
 */
struct Dpt10 : DptFamilyTime {
    static constexpr DptFormat kFormat{24};
    using Value = Dpt10Value;

    static util::Result<size_t> encode(const Value& time, std::span<uint8_t> data);
    static util::Result<size_t> encode(uint8_t dayOfWeek, uint8_t hour, uint8_t minute, uint8_t second, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& time);
};

/**
 * @brief DPT 11 - Date
 * 
 * 3 bytes: Day (5 bits), Month (4 bits), Year (7 bits)
 * Format: [0 0 0 D D D D D] [0 0 0 0 M M M M] [0 Y Y Y Y Y Y Y]
 * Day: 1-31, Month: 1-12, Year: 0-99 (century rule of 03_07_02 §3.12:
 * 90…99 = 1990…1999, 0…89 = 2000…2089; see Dpt11Value::fullYear()).
 */
struct Dpt11 : DptFamilyTime {
    static constexpr DptFormat kFormat{24};
    using Value = Dpt11Value;

    static util::Result<size_t> encode(const Value& date, std::span<uint8_t> data);
    static util::Result<size_t> encode(uint8_t day, uint8_t month, uint8_t year, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& date);
};

/**
 * @brief DPT 19.001 DPT_DateTime (03_07_02 §3.20)
 *
 * 8 octets U8[r4U4][r3U5][U3U5][r2U6][r2U6]B16, MSB first:
 *   [year − 1900] [0000 month] [000 day] [DoW(3) hour(5)] [00 minutes]
 *   [00 seconds] [F WD NWD NY ND NDoW NT SUTI] [CLQ SRC 000000]
 * Hour 24 is allowed only as 24:00:00 (Note 11); a frame with hour 24 and
 * non-zero minutes or seconds is rejected. The six reserved bits of the last
 * octet must be 0 (Note 15: "Receivers shall check these bits to be 0").
 */
struct Dpt19 : DptFamilyTime {
    static constexpr DptFormat kFormat{64};
    using Value = Dpt19Value;

    static util::Result<size_t> encode(const Value& datetime, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& datetime);
};

/**
 * @brief DPT 12 - 32-bit Unsigned Value
 * 
 * 4 bytes: Unsigned integer 0 to 4,294,967,295
 * Used for counters, time periods in seconds
 */
struct Dpt12 {
    using Value = uint32_t;
    static constexpr DptFormat kFormat{32, DptNumeric::Unsigned};
    static util::Result<size_t> encode(uint32_t value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, uint32_t& value);
};

/**
 * @brief DPT 13 - 32-bit Signed Value
 * 
 * 4 bytes: Signed integer -2,147,483,648 to 2,147,483,647
 * Used for delta values, flow rates
 */
struct Dpt13 {
    using Value = int32_t;
    static constexpr DptFormat kFormat{32, DptNumeric::Signed};
    static util::Result<size_t> encode(int32_t value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, int32_t& value);
};

/**
 * @brief DPT 14 - 32-bit Float Value
 * 
 * 4 bytes: IEEE 754 single precision floating point
 * Used for physical values (temperature, pressure, etc.)
 */
struct Dpt14 : DptFamilyFloat {
    using Value = float;
    static constexpr DptFormat kFormat{32, DptNumeric::Float32};
    static util::Result<size_t> encode(float value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, float& value);
};

/**
 * @brief DPT 16 - String (ASCII)
 * 
 * 14 octets A112 (03_07_02 §3.17): up to 14 characters, unused trailing
 * octets set to NUL. A 14-character string has no terminator on the wire.
 */
struct Dpt16 : DptFamilyString {
    using Value = std::string;
    static constexpr DptFormat kFormat{112};
    static util::Result<size_t> encode(const std::string& value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, std::string& value);
};

/**
 * @brief DPT 17.001 DPT_SceneNumber (03_07_02 §3.18)
 *
 * 1 octet r2U6: [0 0 S S S S S S], scene number 0…63. The two reserved bits
 * are sent as 0 and ignored on reception.
 */
struct Dpt17 {
    static constexpr DptFormat kFormat{8};
    using Value = Dpt17Value;

    static util::Result<size_t> encode(uint8_t sceneNumber, std::span<uint8_t> data);
    static util::Result<size_t> encode(const Value& scene, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& scene);
};

/**
 * @brief DPT 15.000 DPT_Access_Data (03_07_02 §3.16)
 *
 * 4 octets U4U4U4U4U4U4B4N4: [D6 D5] [D4 D3] [D2 D1] [E P D C Index]
 * Each digit 0…9; E = detection error, P = permission, D = read direction,
 * C = encryption, Index 0…15.
 */
struct Dpt15 : DptFamilyAccess {
    static constexpr DptFormat kFormat{32};
    using Value = Dpt15Value;

    static util::Result<size_t> encode(const Value& access, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& access);
};

/**
 * @brief DPT 18 - Scene Control
 * 
 * 1 byte: Scene number (0-63) with activate/learn control
 * Bit 7: 0=activate scene, 1=learn scene
 * Bits 5-0: Scene number (0-63)
 */
struct Dpt18 {
    static constexpr DptFormat kFormat{8};
    using Value = Dpt18Value;

    static util::Result<size_t> encode(const Value& scene, std::span<uint8_t> data);
    static util::Result<size_t> encode(uint8_t sceneNumber, bool learn, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& scene);
    static util::Result<void> decode(std::span<const uint8_t> data, uint8_t& sceneNumber, bool& learn);
};

/**
 * @brief DPT 20 - HVAC Mode
 * 
 * 1 byte: HVAC operating mode
 */
struct Dpt20 {
    static constexpr DptFormat kFormat{8};
    using Mode = Dpt20Mode;
    using Value = Mode;

    static util::Result<size_t> encode(Mode mode, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Mode& mode);
};

/**
 * @brief DPT 232 - RGB Color
 * 
 * 3 bytes: Red, Green, Blue (0-255 each)
 */
struct Dpt232 : DptFamilyColour {
    static constexpr DptFormat kFormat{24};
    using Value = Dpt232Value;

    static util::Result<size_t> encode(const Value& color, std::span<uint8_t> data);
    static util::Result<size_t> encode(uint8_t red, uint8_t green, uint8_t blue, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& color);
    static util::Result<void> decode(std::span<const uint8_t> data, uint8_t& red, uint8_t& green, uint8_t& blue);
};

/**
 * @brief DPT 242.600 DPT_Colour_xyY (03_07_02 §6.9)
 *
 * 6 octets U16U16U8r6B2: x, y, brightness, then [0 0 0 0 0 0 C B] with
 * C = colour (x/y) valid and B = brightness valid.
 */
struct Dpt242 : DptFamilyColour {
    static constexpr DptFormat kFormat{48};
    using Value = Dpt242Value;

    static util::Result<size_t> encode(const Value& color, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& color);
};

/**
 * @brief DPT 243.600 DPT_Colour_Transition_xyY (03_07_02 §6.10)
 *
 * 8 octets U16U16U16U8r6B2: time period (100 ms), x, y, brightness, then
 * [0 0 0 0 0 0 C B]. The field order follows the clause's field table
 * (Time Period, x-axis, y-axis, Brightness) and xknx; the octet diagram in
 * the same clause is typeset ambiguously.
 */
struct Dpt243 : DptFamilyColour {
    static constexpr DptFormat kFormat{64};
    using Value = Dpt243Value;

    static util::Result<size_t> encode(const Value& transition, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& transition);
};

/**
 * @brief DPT 244.600 DPT_Converter_Status (03_07_02 §6.11)
 *
 * 2 octets N4B4N2N2N2N2: [CM(4) 0 0 HS1 HS0] [FP(2) DP(2) PP(2) CF(2)].
 * Reserved values (CM 10…15, FP/DP/PP/CF 3, HS bits 2/3) are rejected.
 */
struct Dpt244 : DptFamilyColour {
    static constexpr DptFormat kFormat{16};
    using Value = Dpt244Value;

    static util::Result<size_t> encode(const Value& status, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& status);
};

/// An 8-bit enumeration (N8) without an enum of its own: DPT 20 other than 20.102.
struct DptEnum8 {
    using Value = uint8_t;
    static constexpr DptFormat kFormat{8};
    static util::Result<size_t> encode(const Value& value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value);
};

/// DPT 21, B8: a set of 8 flags, bit 0 is the least significant.
struct Dpt21 {
    using Value = uint8_t;
    static constexpr DptFormat kFormat{8};
    static util::Result<size_t> encode(const Value& value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value);
};

/// DPT 22, B16: a set of 16 flags.
struct Dpt22 {
    using Value = uint16_t;
    static constexpr DptFormat kFormat{16};
    static util::Result<size_t> encode(const Value& value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value);
};

/// DPT 23, N2: an enumeration of 0…3.
struct Dpt23 {
    using Value = uint8_t;
    static constexpr DptFormat kFormat{2};
    static util::Result<size_t> encode(const Value& value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value);
};

/// DPT 25.1000 DPT_DoubleNibble, U4U4, as the octet: busy repetitions in the high nibble, nack in the low.
struct Dpt25 {
    using Value = uint8_t;
    static constexpr DptFormat kFormat{8};
    static util::Result<size_t> encode(const Value& value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value);
};

/// DPT 26.001 DPT_SceneInfo.
struct Dpt26 {
    using Value = Dpt26Value;
    static constexpr DptFormat kFormat{8};
    static util::Result<size_t> encode(const Value& value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value);
};

/// DPT 27.001 DPT_CombinedInfoOnOff, B32: 16 states (bits 0…15) and their 16 validity bits (16…31).
struct Dpt27 {
    using Value = uint32_t;
    static constexpr DptFormat kFormat{32};
    static util::Result<size_t> encode(const Value& value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value);
};

/// DPT 29, V64: electrical energy.
struct Dpt29 {
    using Value = int64_t;
    static constexpr DptFormat kFormat{64, DptNumeric::Signed};
    static util::Result<size_t> encode(const Value& value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value);
};

/// DPT 30.1010 DPT_Channel_Activation_24, B24; bit n is channel n + 1.
struct Dpt30 {
    using Value = uint32_t;
    static constexpr DptFormat kFormat{24};
    static util::Result<size_t> encode(const Value& value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value);
};

/// DPT 206: next mode and delay.
struct Dpt206 {
    using Value = Dpt206Value;
    static constexpr DptFormat kFormat{24};
    static util::Result<size_t> encode(const Value& value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value);
};

/// DPT 217.001 DPT_Version.
struct Dpt217 {
    using Value = Dpt217Value;
    static constexpr DptFormat kFormat{16};
    static util::Result<size_t> encode(const Value& value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value);
};

/// DPT 219.001 DPT_AlarmInfo.
struct Dpt219 {
    using Value = Dpt219Value;
    static constexpr DptFormat kFormat{48};
    static util::Result<size_t> encode(const Value& value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value);
};

/// DPT 221.001 DPT_SerNum.
struct Dpt221 {
    using Value = Dpt221Value;
    static constexpr DptFormat kFormat{48};
    static util::Result<size_t> encode(const Value& value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value);
};

/// DPT 222: three DPT 9 values.
struct Dpt222 : DptFamilyFloat {
    using Value = Dpt222Value;
    static constexpr DptFormat kFormat{48};
    static util::Result<size_t> encode(const Value& value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value);
};

/// DPT 225: time and value.
struct Dpt225 {
    using Value = Dpt225Value;
    static constexpr DptFormat kFormat{24};
    static util::Result<size_t> encode(const Value& value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value);
};

/// DPT 235.001 DPT_Tariff_ActiveEnergy.
struct Dpt235 {
    using Value = Dpt235Value;
    static constexpr DptFormat kFormat{48};
    static util::Result<size_t> encode(const Value& value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value);
};

/// DPT 238: DPT_SceneConfig, DPT_DALI_Diagnostics.
struct Dpt238 {
    using Value = Dpt238Value;
    static constexpr DptFormat kFormat{8};
    static util::Result<size_t> encode(const Value& value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value);
};

/// DPT 249.600 DPT_Brightness_Colour_Temperature_Transition.
struct Dpt249 : DptFamilyColour {
    using Value = Dpt249Value;
    static constexpr DptFormat kFormat{48};
    static util::Result<size_t> encode(const Value& value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value);
};

/// DPT 250.600 DPT_Brightness_Colour_Temperature_Control.
struct Dpt250 : DptFamilyColour {
    using Value = Dpt250Value;
    static constexpr DptFormat kFormat{24};
    static util::Result<size_t> encode(const Value& value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value);
};

/// DPT 251.600 DPT_Colour_RGBW.
struct Dpt251 : DptFamilyColour {
    using Value = Dpt251Value;
    static constexpr DptFormat kFormat{48};
    static util::Result<size_t> encode(const Value& value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value);
};

/// DPT 252.600 DPT_Relative_Control_RGBW.
struct Dpt252 : DptFamilyColour {
    using Value = Dpt252Value;
    static constexpr DptFormat kFormat{40};
    static util::Result<size_t> encode(const Value& value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value);
};

/// DPT 253.600 DPT_Relative_Control_xyY.
struct Dpt253 : DptFamilyColour {
    using Value = Dpt253Value;
    static constexpr DptFormat kFormat{32};
    static util::Result<size_t> encode(const Value& value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value);
};

/// DPT 254.600 DPT_Relative_Control_RGB.
struct Dpt254 : DptFamilyColour {
    using Value = Dpt254Value;
    static constexpr DptFormat kFormat{24};
    static util::Result<size_t> encode(const Value& value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value);
};

/// DPT 255.001 DPT_GeographicalLocation.
struct Dpt255 : DptFamilyFloat {
    using Value = Dpt255Value;
    static constexpr DptFormat kFormat{64};
    static util::Result<size_t> encode(const Value& value, std::span<uint8_t> data);
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value);
};

// ─── Catalogue ───────────────────────────────────────────────────────────────

/// The standard's datapoint types by name. An alias costs nothing, and one of a
/// family that is configured out fails where it is used, naming the symbol.
namespace dpt {

#define KNX_DPT_CATALOG_ENTRY(symbol, mainNumber, subNumber, codecType, shortName, description) \
using symbol = DptType<codecType, mainNumber, subNumber>;
#include "knx/application/dpt_catalog.inc"
#undef KNX_DPT_CATALOG_ENTRY

} // namespace dpt

/// Widest value of the catalogue in this build, in octets.
consteval uint8_t maxCatalogPayloadOctets()
{
    uint8_t widest = 0;
#define KNX_DPT_CATALOG_ENTRY(symbol, mainNumber, subNumber, codecType, shortName, description) \
    if (dptCodecEnabled<codecType> && codecType::kFormat.octets() > widest) {                   \
        widest = codecType::kFormat.octets();                                                   \
    }
#include "knx/application/dpt_catalog.inc"
#undef KNX_DPT_CATALOG_ENTRY
    return widest;
}

#if KNX_FEATURE_DPT_CATALOGUE
/**
 * @brief Catalogue strings (`DptInfo::name` / `DptInfo::text`).
 *
 * The exporter and host tooling need the human-readable catalogue; firmware
 * does not. Define KNX_DPT_CATALOG_STRINGS=0 to drop them (null pointers).
 */
#ifndef KNX_DPT_CATALOG_STRINGS
#  define KNX_DPT_CATALOG_STRINGS 1
#endif

#if KNX_DPT_CATALOG_STRINGS
#  define KNX_DPT_NAME(literal) literal
#  define KNX_DPT_TEXT(literal) literal
#else
#  define KNX_DPT_NAME(literal) nullptr
#  define KNX_DPT_TEXT(literal) nullptr
#endif

/// One entry of the run-time catalogue.
struct DptInfo {
    DptDescriptor dpt{};
    const char* name{nullptr};
    const char* text{nullptr};
};

std::span<const DptInfo> dptCatalogue();
/// The entry of @p id, else the main type's own (sub 0), else nullptr.
const DptInfo* lookupDptInfo(DptId id);
#endif  // KNX_FEATURE_DPT_CATALOGUE

} // namespace application
} // namespace knx
