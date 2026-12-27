// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file test_dpt.cpp
 * @brief The values of datapoint types and their octets, both ways.
 *
 * The octets are written out from the drawings and examples of 03/07/02. That
 * every type of the catalogue has the right fields is test_dpt_layout's matter.
 */

#include "unity.h"
#include "knx/application/dpt.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

using namespace knx::application;
using knx::util::ErrorCode;

void setUp(void) {}
void tearDown(void) {}

namespace {

using Octets = std::vector<uint8_t>;

template <typename DptT>
Octets encoded(const typename DptT::value_type& value)
{
    std::array<uint8_t, 256> buffer;
    buffer.fill(0xAA);
    const auto size = DptT::encode(value, buffer);
    TEST_ASSERT_TRUE(size.isOk());
    return Octets(buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(size.value()));
}

template <typename DptT>
bool refuses(const typename DptT::value_type& value)
{
    std::array<uint8_t, 256> buffer{};
    return DptT::encode(value, buffer).isError();
}

template <typename DptT>
typename DptT::value_type decoded(const Octets& octets)
{
    const auto value = DptT::decode(octets);
    TEST_ASSERT_TRUE(value.isOk());
    return value.value();
}

template <typename DptT>
bool refusesOctets(const Octets& octets)
{
    return DptT::decode(octets).isError();
}

/// @p value is sent as @p octets, and they are read as a value that is sent as
/// the same again. A payload of another size and a short buffer are refused.
template <typename DptT>
typename DptT::value_type same(const typename DptT::value_type& value, const Octets& octets)
{
    const auto sent = encoded<DptT>(value);
    if (sent != octets) {
        std::printf("DPT %u.%u is sent as", DptT::id.main, DptT::id.sub);
        for (const uint8_t octet : sent) {
            std::printf(" %02X", octet);
        }
        std::puts("");
    }
    TEST_ASSERT_TRUE(sent == octets);
    const auto back = decoded<DptT>(octets);
    TEST_ASSERT_TRUE(encoded<DptT>(back) == octets);

    Octets other(octets);
    other.pop_back();
    TEST_ASSERT_TRUE(DptT::encode(value, other).error() == ErrorCode::BufferTooSmall);
    if constexpr (!DptT::format.isVariable()) {
        TEST_ASSERT_EQUAL_UINT32(DptT::format.octets(), static_cast<uint32_t>(octets.size()));
        TEST_ASSERT_TRUE(DptT::decode(other).error() == ErrorCode::SizeMismatch);
        other = octets;
        other.push_back(0);
        TEST_ASSERT_TRUE(DptT::decode(other).error() == ErrorCode::SizeMismatch);
    }
    return back;
}

/// same(), and the value read is the one sent.
template <typename DptT>
void both(const typename DptT::value_type& value, const Octets& octets)
{
    TEST_ASSERT_TRUE(same<DptT>(value, octets) == value);
}

} // namespace

void test_plain_numbers(void)
{
    both<dpt::Switch>(true, {0x01});
    both<dpt::Switch>(false, {0x00});
    both<dpt::Char88591>('A', {0x41});
    both<dpt::Char88591>(static_cast<char>(0xE4), {0xE4});
    TEST_ASSERT_TRUE(refuses<dpt::CharASCII>(static_cast<char>(0xE4)));
    TEST_ASSERT_TRUE(refusesOctets<dpt::CharASCII>({0x80}));
    both<dpt::Value1Ucount>(128, {0x80});
    both<dpt::Tariff>(254, {0xFE});
    TEST_ASSERT_TRUE(refuses<dpt::Tariff>(255));
    TEST_ASSERT_TRUE(refusesOctets<dpt::Tariff>({0xFF}));
    both<dpt::Value1Count>(-10, {0xF6});
    both<dpt::PercentV8>(-128, {0x80});
    both<dpt::Value2Ucount>(1000, {0x03, 0xE8});
    both<dpt::Value2Ucount>(0xFFFF, {0xFF, 0xFF});
    both<dpt::Value2Count>(-1000, {0xFC, 0x18});
    both<dpt::Value2Count>(-32768, {0x80, 0x00});
    both<dpt::Value4Ucount>(0x12345678, {0x12, 0x34, 0x56, 0x78});
    both<dpt::Value4Ucount>(0xFFFFFFFF, {0xFF, 0xFF, 0xFF, 0xFF});
    both<dpt::ActiveEnergy>(-1000000, {0xFF, 0xF0, 0xBD, 0xC0});
    both<dpt::ActiveEnergy>(INT32_MIN, {0x80, 0x00, 0x00, 0x00});
    both<dpt::ActiveEnergyV64>(-2, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFE});
    both<dpt::ActiveEnergyV64>(0x0102030405060708, {1, 2, 3, 4, 5, 6, 7, 8});
    both<dpt::Float32>(-1.0f, {0xBF, 0x80, 0x00, 0x00});
    both<dpt::ValuePower>(42.5f, {0x42, 0x2A, 0x00, 0x00});
    TEST_ASSERT_TRUE(refuses<dpt::Float32>(NAN));
    TEST_ASSERT_TRUE(refuses<dpt::Float32>(INFINITY));
    TEST_ASSERT_TRUE(std::isnan(decoded<dpt::Float32>({0x7F, 0xC0, 0x00, 0x00})));

    // The seven bits before a DPT 1 value are not part of it.
    TEST_ASSERT_TRUE(decoded<dpt::Switch>({0xFF}));
    TEST_ASSERT_FALSE(decoded<dpt::Switch>({0xFE}));
}

void test_scaled_numbers(void)
{
    using namespace value;
    both<dpt::Scaling>(Scaling::of(50), {0x80});
    both<dpt::Scaling>(Scaling::of(100), {0xFF});
    both<dpt::Angle>(Angle::of(180), {0x80});
    both<dpt::TimePeriod10MSec>(TimePeriod10Ms::of(1500), {0x00, 0x96});
    both<dpt::TimePeriod100MSec>(TimePeriod100Ms::of(1500), {0x00, 0x0F});
    both<dpt::DeltaTime100MSec>(DeltaTime100Ms::of(-200), {0xFF, 0xFE});
    both<dpt::PercentV16>(PercentV16::of(-12.5f), {0xFB, 0x1E});
    both<dpt::PercentV16>(kPercentV16Invalid, {0x7F, 0xFF});
    both<dpt::FlowRateM3H>(FlowRate::of(-1), {0xFF, 0xFF, 0xD8, 0xF0});
}

void test_two_octet_floats(void)
{
    both<dpt::ValueTemp>(0.0f, {0x00, 0x00});
    both<dpt::ValueTemp>(0.01f, {0x00, 0x01});
    both<dpt::ValueTemp>(0.3f, {0x00, 0x1E});
    both<dpt::ValueTemp>(-0.01f, {0x87, 0xFF});
    both<dpt::ValueTemp>(20.47f, {0x07, 0xFF});
    both<dpt::ValueTemp>(20.48f, {0x0C, 0x00});
    both<dpt::ValueTemp>(-20.48f, {0x80, 0x00});
    both<dpt::ValueTemp>(21.0f, {0x0C, 0x1A});
    both<dpt::ValueTemp>(-30.0f, {0x8A, 0x24});
    // 40.976 = 4097.6 steps, with E = 2 M = round(1024.4). Rounding to 4098
    // first and halving that twice would give 1025.
    TEST_ASSERT_TRUE(encoded<dpt::ValueTemp>(40.976f) == (Octets{0x14, 0x00}));

    // "Range [-671 088,64 … 670 433,28]"; 7FFFh "shall always be used to denote
    // invalid data".
    both<dpt::Float16>(-671088.64f, {0xF8, 0x00});
    both<dpt::Float16>(670433.28f, {0x7F, 0xFE});
    TEST_ASSERT_TRUE(refuses<dpt::Float16>(670760.96f));
    TEST_ASSERT_TRUE(refuses<dpt::Float16>(-671500.0f));
    TEST_ASSERT_TRUE(refuses<dpt::Float16>(INFINITY));
    TEST_ASSERT_TRUE(refuses<dpt::Float16>(-INFINITY));
    TEST_ASSERT_TRUE(std::isnan(same<dpt::Float16>(NAN, {0x7F, 0xFF})));

    // Each of the codes is the float nearest to it, and is sent as a code of the
    // same value.
    for (uint32_t bits = 0; bits <= 0xFFFFu; ++bits) {
        const float value = dpt_detail::float16Value(bits);
        uint32_t again = 0;
        TEST_ASSERT_TRUE(dpt_detail::float16Bits(value, again));
        if (bits != 0x7FFFu) {
            TEST_ASSERT_TRUE(dpt_detail::float16Value(again) == value);
        }
    }
    static_assert(dpt_detail::float16Encoded(21.0f) == 0x0C1Au);
}

void test_controlled_values(void)
{
    both<dpt::SwitchControl>({.control = false, .value = true}, {0x01});
    both<dpt::SwitchControl>({.control = true, .value = false}, {0x02});
    both<dpt::ControlDimming>({.control = true, .stepCode = 1}, {0x09});
    both<dpt::ControlBlinds>({.control = false, .stepCode = 7}, {0x07});
    TEST_ASSERT_TRUE(refuses<dpt::ControlDimming>({.control = true, .stepCode = 8}));
    TEST_ASSERT_FALSE(decoded<dpt::ControlDimming>({0xF5}).control);

    // 0 = set, and one mode at a time.
    both<dpt::StatusMode3>({.a = true, .e = true, .mode = value::StatusMode3::Mode::Mode2}, {0x74});
    TEST_ASSERT_TRUE(refusesOctets<dpt::StatusMode3>({0x03}));
    TEST_ASSERT_TRUE(refusesOctets<dpt::StatusMode3>({0x00}));
}

void test_time_and_date(void)
{
    using value::DayOfWeek;
    both<dpt::TimeOfDay>({DayOfWeek::Wednesday, 15, 30, 45}, {0x6F, 0x1E, 0x2D});
    both<dpt::TimeOfDay>({DayOfWeek::Sunday, 23, 59, 59}, {0xF7, 0x3B, 0x3B});
    both<dpt::TimeOfDay>({DayOfWeek::Any, 0, 0, 0}, {0x00, 0x00, 0x00});
    TEST_ASSERT_TRUE(refuses<dpt::TimeOfDay>({DayOfWeek::Monday, 24, 0, 0}));
    TEST_ASSERT_TRUE(refuses<dpt::TimeOfDay>({DayOfWeek::Monday, 12, 60, 0}));
    TEST_ASSERT_TRUE(refuses<dpt::TimeOfDay>({DayOfWeek::Monday, 12, 0, 60}));
    TEST_ASSERT_TRUE(refuses<dpt::TimeOfDay>({static_cast<DayOfWeek>(8), 12, 0, 0}));
    TEST_ASSERT_TRUE(refusesOctets<dpt::TimeOfDay>({0x18, 0x00, 0x00}));
    TEST_ASSERT_TRUE(refusesOctets<dpt::TimeOfDay>({0x00, 0x3C, 0x00}));
    TEST_ASSERT_TRUE(refusesOctets<dpt::TimeOfDay>({0x00, 0x00, 0x3C}));
    // Reserved bits are ignored.
    TEST_ASSERT_TRUE(decoded<dpt::TimeOfDay>({0x2C, 0xDE, 0xED})
                     == (value::TimeOfDay{DayOfWeek::Monday, 12, 30, 45}));

    // §1.4 Figure 2: 18 December 2006.
    both<dpt::Date>({18, 12, 6}, {0x12, 0x0C, 0x06});
    both<dpt::Date>({31, 12, 99}, {0x1F, 0x0C, 0x63});
    for (const value::Date& date : {value::Date{0, 6, 25}, {32, 6, 25}, {15, 0, 25}, {15, 13, 25}, {15, 6, 100}}) {
        TEST_ASSERT_TRUE(refuses<dpt::Date>(date));
    }
    // §3.12 Example 5, and the ends of the two centuries.
    TEST_ASSERT_EQUAL_UINT16(1999, (value::Date{1, 1, 99}.fullYear()));
    TEST_ASSERT_EQUAL_UINT16(1990, (value::Date{1, 1, 90}.fullYear()));
    TEST_ASSERT_EQUAL_UINT16(2089, (value::Date{1, 1, 89}.fullYear()));
    TEST_ASSERT_EQUAL_UINT16(2000, (value::Date{1, 1, 0}.fullYear()));
}

void test_date_and_time(void)
{
    using value::DateTime;
    using value::DayOfWeek;
    DateTime at{.year = 2025, .month = 12, .day = 31, .dayOfWeek = DayOfWeek::Wednesday,
                .hour = 15, .minute = 30, .second = 45};
    at.workingDay = at.summerTime = at.externalSync = at.reliableSource = true;
    both<dpt::DateTime>(at, {125, 12, 31, 0x6F, 0x1E, 0x2D, 0x41, 0xC0});
    both<dpt::DateTime>({.year = 1900}, {0, 1, 1, 0, 0, 0, 0, 0});
    both<dpt::DateTime>({.year = 2155}, {255, 1, 1, 0, 0, 0, 0, 0});
    TEST_ASSERT_TRUE(refuses<dpt::DateTime>({.year = 1899}));
    TEST_ASSERT_TRUE(refuses<dpt::DateTime>({.year = 2156}));

    struct Bit {
        bool DateTime::*flag;
        uint8_t octet;
        uint8_t mask;
    };
    for (const Bit& bit : {Bit{&DateTime::fault, 6, 0x80}, {&DateTime::workingDay, 6, 0x40},
                           {&DateTime::noWorkingDay, 6, 0x20}, {&DateTime::noYear, 6, 0x10},
                           {&DateTime::noDate, 6, 0x08}, {&DateTime::noDayOfWeek, 6, 0x04},
                           {&DateTime::noTime, 6, 0x02}, {&DateTime::summerTime, 6, 0x01},
                           {&DateTime::externalSync, 7, 0x80}, {&DateTime::reliableSource, 7, 0x40}}) {
        DateTime value{.year = 2000};
        value.*(bit.flag) = true;
        const auto octets = encoded<dpt::DateTime>(value);
        TEST_ASSERT_EQUAL_HEX8(bit.octet == 6 ? bit.mask : 0, octets[6]);
        TEST_ASSERT_EQUAL_HEX8(bit.octet == 7 ? bit.mask : 0, octets[7]);
        TEST_ASSERT_TRUE(decoded<dpt::DateTime>(octets).*(bit.flag));
    }

    // Note 11: the hour 24 is only the end of the day.
    both<dpt::DateTime>({.year = 2026, .hour = 24}, {126, 1, 1, 0x18, 0, 0, 0, 0});
    TEST_ASSERT_TRUE(refuses<dpt::DateTime>({.year = 2026, .hour = 24, .minute = 1}));
    TEST_ASSERT_TRUE(refusesOctets<dpt::DateTime>({126, 1, 1, 0x18, 0x01, 0, 0, 0}));
    TEST_ASSERT_TRUE(refusesOctets<dpt::DateTime>({126, 1, 1, 0x18, 0, 0x01, 0, 0}));
    TEST_ASSERT_TRUE(refusesOctets<dpt::DateTime>({126, 1, 1, 0x19, 0, 0, 0, 0}));

    // Note 15: "Receivers shall check these bits to be 0."
    for (unsigned bit = 0; bit < 6u; ++bit) {
        TEST_ASSERT_TRUE(refusesOctets<dpt::DateTime>({126, 1, 1, 0, 0, 0, 0, static_cast<uint8_t>(1u << bit)}));
    }

    // What is declared void is sent as zero, and not checked on reception.
    DateTime none{.year = 1900, .month = 0, .day = 40, .dayOfWeek = DayOfWeek::Friday, .hour = 99};
    none.noYear = none.noDate = none.noTime = none.noDayOfWeek = none.noWorkingDay = none.workingDay = true;
    TEST_ASSERT_TRUE(encoded<dpt::DateTime>(none) == (Octets{0, 0, 0, 0, 0, 0, 0x3E, 0}));
    TEST_ASSERT_EQUAL_UINT8(0, decoded<dpt::DateTime>({126, 0, 0, 0x1F, 0x3F, 0x3F, 0x0A, 0}).hour);
    TEST_ASSERT_TRUE(refusesOctets<dpt::DateTime>({126, 0, 1, 0, 0, 0, 0, 0}));
}

void test_access_data(void)
{
    // §3.16 Examples 6 and 7.
    both<dpt::AccessData>({.accessCode = 123456, .permission = true, .index = 13}, {0x12, 0x34, 0x56, 0x4D});
    both<dpt::AccessData>({.accessCode = 6789, .index = 14}, {0x00, 0x67, 0x89, 0x0E});
    both<dpt::AccessData>({.error = true, .readRightToLeft = true, .encrypted = true}, {0, 0, 0, 0xB0});
    TEST_ASSERT_TRUE(refuses<dpt::AccessData>({.accessCode = 1000000}));
    TEST_ASSERT_TRUE(refuses<dpt::AccessData>({.index = 16}));
    TEST_ASSERT_TRUE(refusesOctets<dpt::AccessData>({0x0A, 0x00, 0x00, 0x00}));
    TEST_ASSERT_TRUE(refusesOctets<dpt::AccessData>({0x00, 0x00, 0xF0, 0x00}));
}

void test_text(void)
{
    // §3.17 Example 8.
    both<dpt::StringASCII>("KNX is OK",
                           {0x4B, 0x4E, 0x58, 0x20, 0x69, 0x73, 0x20, 0x4F, 0x4B, 0x00, 0x00, 0x00, 0x00, 0x00});
    both<dpt::StringASCII>("", Octets(14));
    // Fourteen characters have no NUL after them; more are cut.
    const Octets full{'1', '2', '3', '4', '5', '6', '7', '8', '9', '0', 'A', 'B', 'C', 'D'};
    both<dpt::String88591>("1234567890ABCD", full);
    TEST_ASSERT_TRUE(encoded<dpt::String88591>("1234567890ABCDE") == full);

    const value::Text<14> umlaut("\xC4");
    TEST_ASSERT_TRUE(refuses<dpt::StringASCII>(umlaut));
    TEST_ASSERT_EQUAL_HEX8(0xC4, encoded<dpt::String88591>(umlaut)[0]);
    // A receiver has more use for the text than for an error.
    Octets received(14);
    received[0] = 0xC4;
    TEST_ASSERT_TRUE(decoded<dpt::StringASCII>(received) == umlaut);

    both<dpt::LanguageCodeAlpha2ASCII>("en", {'e', 'n'});
    both<dpt::LocaleASCII>({.language = "en", .region = "GB"}, {'e', 'n', 'G', 'B'});
}

void test_text_of_variable_length(void)
{
    both<dpt::UTF8>("K\xC3\xA4", {'K', 0xC3, 0xA4, 0});
    both<dpt::VarString88591>("", {0});
    // A text without its NUL ends with the telegram.
    TEST_ASSERT_TRUE(decoded<dpt::VarString88591>({'a', 'b'}).view() == "ab");
    TEST_ASSERT_TRUE(refusesOctets<dpt::UTF8>({}));

    // Longer text is cut to what fits, UTF-8 between two characters.
    using Short = DptType<DptVariableText<5, true>, 28, 1>;
    TEST_ASSERT_TRUE(decoded<Short>({'a', 'b', 'c', 0xC3, 0xA4, 0}).view() == "abc");
    TEST_ASSERT_TRUE(decoded<Short>({'a', 'b', 0xC3, 0xA4, 'c', 0}).view() == "ab\xC3\xA4");
    TEST_ASSERT_TRUE(value::Text<4>::utf8("\xF0\x9F\x8F\xA0!").view() == "\xF0\x9F\x8F\xA0");
    TEST_ASSERT_TRUE(value::Text<3>::utf8("\xF0\x9F\x8F\xA0").empty());
    // Malformed text: trimmed once, it is not trimmed again.
    TEST_ASSERT_TRUE(value::Text<8>::utf8("a\xC3\xC3").view() == "a");
    TEST_ASSERT_TRUE(value::Text<8>::utf8("\xC3\xFE\xFF").view() == "\xC3\xFE\xFF");
    TEST_ASSERT_TRUE(value::Text<8>::utf8("\x80\x80\x80\x80\x80").size() == 5u);

    both<dpt::DateTimeUTF8>({.at = {.year = 2026}, .text = "ok"}, {126, 1, 1, 0, 0, 0, 0, 0, 'o', 'k', 0});
    TEST_ASSERT_TRUE(refusesOctets<dpt::DateTimeUTF8>(Octets(8)));
    TEST_ASSERT_TRUE(refusesOctets<dpt::DateTimeUTF8>({126, 0, 1, 0, 0, 0, 0, 0, 0}));
}

void test_scenes(void)
{
    both<dpt::SceneNumber>({21}, {0x15});
    TEST_ASSERT_TRUE(refuses<dpt::SceneNumber>({64}));
    TEST_ASSERT_EQUAL_UINT8(63, decoded<dpt::SceneNumber>({0xFF}).scene);  // r2, ignored
    both<dpt::SceneControl>({.scene = 5}, {0x05});
    both<dpt::SceneControl>({.scene = 10, .learn = true}, {0x8A});
    TEST_ASSERT_TRUE(refuses<dpt::SceneControl>({.scene = 64}));
    both<dpt::SceneInfo>({.scene = 5, .active = false}, {0x45});
    both<dpt::SceneConfig>({.scene = 63, .active = true, .storageEnabled = false}, {0xBF});
    TEST_ASSERT_TRUE(refuses<dpt::SceneConfig>({.scene = 64}));
}

void test_enumerations(void)
{
    both<dpt::HVACMode>(value::HVACMode::BuildingProtection, {0x04});
    TEST_ASSERT_TRUE(refusesOctets<dpt::HVACMode>({0x05}));
    both<dpt::UpDownAction>(value::UpDownAction::DownUp, {0x03});
    TEST_ASSERT_TRUE(refuses<dpt::UpDownAction>(static_cast<value::UpDownAction>(4)));
    both<dpt::PBActionHVACExtended>(value::PBActionHVACExtended::ComfortStandby, {0x07});
    // Above the standard's values are the manufacturer's own.
    both<dpt::LightApplicationMode>(static_cast<value::LightApplicationMode>(200), {200});
    both<dpt::MeteringDeviceType>(value::MeteringDeviceType::Void, {255});
}

void test_flags(void)
{
    both<dpt::StatusGen>({.outOfService = true, .alarmUnacknowledged = true}, {0x11});
    both<dpt::StatusRHCC>({.fault = true, .overheatAlarm = true}, {0x40, 0x01});
    both<dpt::CombinedInfoOnOff>({.valid = 0x8001, .on = 0x0003}, {0x80, 0x01, 0x00, 0x03});
    both<dpt::ChannelActivation24>(0x800001, {0x80, 0x00, 0x01});
    TEST_ASSERT_TRUE(refuses<dpt::ChannelActivation24>(0x1000000));
    both<dpt::Media>({.tp1 = true, .ip = true}, {0x00, 0x22});
}

void test_values_with_status_or_command(void)
{
    using value::StatusCommand;
    const auto fault = StatusCommand::of(value::StatusGen{.fault = true});
    both<dpt::RelValueZ>({200, fault}, {200, 0x02});
    TEST_ASSERT_TRUE(fault.status().fault);
    both<dpt::BinaryValueZ>({true, StatusCommand::of(StatusCommand::Command::Override)}, {0x01, 0x01});
    both<dpt::HVACModeZ>({value::HVACMode::Economy, {}}, {0x03, 0x00});
    TEST_ASSERT_TRUE(refusesOctets<dpt::HVACModeZ>({0x05, 0x00}));
    both<dpt::TempHVACAbsZ>({value::HVACTemperature::of(21), {}}, {0x04, 0x1A, 0x00});
    both<dpt::HVACModeNext>({.delayMinutes = 0x0102, .mode = value::HVACMode::Economy}, {0x01, 0x02, 0x03});
}

void test_system_and_metering_structs(void)
{
    both<dpt::Version>({.magic = 1, .version = 2, .revision = 3}, {0x08, 0x83});
    TEST_ASSERT_TRUE(refuses<dpt::Version>({.magic = 32}));
    both<dpt::SerNum>({.manufacturer = 0x00FA, .number = 0x01020304}, {0x00, 0xFA, 0x01, 0x02, 0x03, 0x04});
    both<dpt::ScalingSpeed>({value::TimePeriod100Ms::of(25600), value::Scaling::of(100)}, {0x01, 0x00, 0xFF});
    both<dpt::AlarmInfo>({.logNumber = 1, .priority = value::Priority::Low,
                          .applicationArea = value::ApplicationArea::HVACGeneral, .errorClass = 4,
                          .timeStampSupported = true, .errorCodeSupported = true, .inAlarm = true, .locked = true},
                         {0x01, 0x02, 0x0A, 0x04, 0x0A, 0x05});
    // T is bit 0 and E bit 1, both 1 for "not valid".
    both<dpt::TariffActiveEnergy>({.energyWh = -1, .tariff = 7, .energyValid = false},
                                  {0xFF, 0xFF, 0xFF, 0xFF, 0x07, 0x02});
    both<dpt::DALIControlGearDiagnostic>({.lampFailure = true, .groupAddress = true, .address = 15}, {0x01, 0x4F});
    TEST_ASSERT_TRUE(refuses<dpt::DALIControlGearDiagnostic>({.groupAddress = true, .address = 16}));

    const auto place = same<dpt::GeographicalLocation>({.longitude = 25.0f, .latitude = -0.5f},
                                                       {0x41, 0xC8, 0x00, 0x00, 0xBF, 0x00, 0x00, 0x00});
    TEST_ASSERT_EQUAL_FLOAT(-0.5f, place.latitude);

    value::EnergyRegisters<4> registers{.meter = "M1"};
    registers.registers[3] = {.energyWh = 1, .tariff = 4};
    Octets octets(36);
    octets[0] = 'M';
    octets[1] = '1';
    octets[33] = 1;
    octets[34] = 4;
    both<dpt::EnergyRegisters4>(registers, octets);

    const auto stamped = same<dpt::DateTimeAlarm>({.at = {.year = 2000}, .value = true}, {100, 1, 1, 0, 0, 0, 0, 0, 1});
    TEST_ASSERT_TRUE(stamped.value);
}

void test_setpoints_and_forecasts(void)
{
    const auto setpoints = same<dpt::TempRoomSetpSetF163>({.comfort = 21.0f, .standby = 19.0f, .economy = -1.0f},
                                                          {0x0C, 0x1A, 0x07, 0x6C, 0x87, 0x9C});
    TEST_ASSERT_EQUAL_FLOAT(19.0f, setpoints.standby);
    // 7FFFh is "invalid data" in each field on its own.
    const auto partial = decoded<dpt::TempRoomSetpSetF163>({0x0C, 0x1A, 0x7F, 0xFF, 0x87, 0x9C});
    TEST_ASSERT_TRUE(std::isnan(partial.standby));
    TEST_ASSERT_EQUAL_FLOAT(21.0f, partial.comfort);

    // The maximum comes before the minimum, although ETS names them the other
    // way round, and must not be below it.
    value::Forecast warm{.delayMinutes = 60, .maximum = 21.0f, .minimum = 0.0f, .maximumValid = true, .minimumValid = true};
    TEST_ASSERT_EQUAL_FLOAT(21.0f, same<dpt::ForecastTemperature>(warm, {0x03, 0, 60, 0, 0x0C, 0x1A, 0, 0}).maximum);
    TEST_ASSERT_TRUE(refusesOctets<dpt::ForecastTemperature>({0x03, 0, 60, 0, 0, 0, 0x0C, 0x1A}));
    TEST_ASSERT_FALSE(refusesOctets<dpt::ForecastTemperature>({0x02, 0, 60, 0, 0, 0, 0x0C, 0x1A}));
}

void test_colours(void)
{
    using namespace value;
    const auto raw = Scaling::fromRaw;
    both<dpt::ColourRGB>({10, 20, 30}, {10, 20, 30});
    both<dpt::ColourRGBW>({raw(1), raw(2), raw(3), raw(4), true, false, false, true}, {1, 2, 3, 4, 0x00, 0x09});

    const auto x = Chromaticity::fromRaw(0xAABB);
    const auto y = Chromaticity::fromRaw(0xCCDD);
    both<dpt::ColourXyY>({x, y, raw(0xEE), true, false}, {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0x02});
    both<dpt::ColourXyY>({x, y, raw(0xEE), false, true}, {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0x01});
    TEST_ASSERT_FALSE(decoded<dpt::ColourXyY>({0, 0, 0, 0, 0, 0xFE}).brightnessValid);
    both<dpt::ColourTransitionXyY>({TimePeriod100Ms::of(5000), x, y, raw(0xEE), true, false},
                                   {0x00, 0x32, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0x02});
    both<dpt::BrightnessColourTemperatureTransition>(
        {.timePeriod = TimePeriod100Ms::fromRaw(0x0102), .colourTemperature = 3000, .brightness = raw(0x80),
         .timePeriodValid = true, .brightnessValid = true},
        {0x01, 0x02, 0x0B, 0xB8, 0x80, 0x05});

    const ControlledStep up{true, 1};
    const ControlledStep down{false, 7};
    both<dpt::BrightnessColourTemperatureControl>(
        {.colourTemperature = up, .brightness = down, .colourTemperatureValid = true}, {0x09, 0x07, 0x02});
    both<dpt::RelativeControlRGBW>({.red = up, .green = down, .redValid = true, .whiteValid = true},
                                   {0x09, 0x07, 0x00, 0x00, 0x09});
    both<dpt::RelativeControlXyY>({.saturation = up, .brightness = down, .saturationValid = true},
                                  {0x09, 0x00, 0x07, 0x04});
    both<dpt::RelativeControlRGB>({.red = up, .blue = down}, {0x09, 0x00, 0x07});
}

void test_converter_status(void)
{
    using Status = value::ConverterStatus;
    both<dpt::ConverterStatus>({.mode = Status::Mode::Emergency, .hardwiredInhibitActive = true,
                                .functionTest = Status::Test::Pending, .durationTest = Status::Test::NotPending,
                                .failure = Status::Failure::NotDetected},
                               {0x51, 0x91});
    TEST_ASSERT_TRUE(refuses<dpt::ConverterStatus>({.mode = static_cast<Status::Mode>(10)}));
    TEST_ASSERT_TRUE(refuses<dpt::ConverterStatus>({.failure = static_cast<Status::Failure>(3)}));
    TEST_ASSERT_TRUE(refusesOctets<dpt::ConverterStatus>({0xA0, 0x00}));
    TEST_ASSERT_TRUE(refusesOctets<dpt::ConverterStatus>({0x00, 0xC0}));
    TEST_ASSERT_TRUE(refusesOctets<dpt::ConverterStatus>({0x00, 0x03}));
}

namespace {

/// Whatever octets a codec accepts are a value it can send, unless it is a
/// float that is not a number, or a text that is not ASCII.
template <typename Codec>
void checkCodec()
{
    using Type = DptType<Codec, 60000, 1>;
    constexpr size_t size = Codec::kFormat.octets();
    static_assert(size != 0u);
    std::array<uint8_t, 256> out{};
    for (const uint8_t fill : std::to_array<uint8_t>({0x00, 0x01, 0x20, 0x41})) {
        Octets octets(size, fill);
        const auto value = Type::decode(octets);
        if (value.isError()) {
            continue;
        }
        const auto sent = Type::encode(value.value(), out);
        TEST_ASSERT_TRUE(sent.isOk());
        TEST_ASSERT_TRUE(sent.value() >= Codec::kFormat.minOctets() && sent.value() <= size);
        TEST_ASSERT_TRUE(Type::encode(value.value(), std::span<uint8_t>(out).first(sent.value() - 1u)).isError());
    }
    TEST_ASSERT_TRUE(Type::decode({}).isError());
}

} // namespace

void test_every_codec_keeps_to_its_format(void)
{
#define KNX_DPT_CATALOG_ENTRY(symbol, mainNumber, subNumber, name, unit, ...) checkCodec<__VA_ARGS__>();
#include "knx/application/dpt_catalog.inc"
#undef KNX_DPT_CATALOG_ENTRY
}

void test_catalogue(void)
{
    const auto entries = dptCatalogue();
    for (size_t i = 0; i < entries.size(); ++i) {
        for (size_t j = i + 1; j < entries.size(); ++j) {
            TEST_ASSERT_FALSE(entries[i].dpt.id == entries[j].dpt.id);
        }
    }

    const auto* exact = lookupDptInfo(dpt::ValueTemp::id);
    TEST_ASSERT_NOT_NULL(exact);
    TEST_ASSERT_TRUE(exact->dpt == dpt::ValueTemp::descriptor);
    TEST_ASSERT_EQUAL_STRING("DPT_Value_Temp", exact->name);
    TEST_ASSERT_EQUAL_STRING("°C", exact->unit);

    // An unknown sub-type has the main type's format, but not another one's number.
    const auto* general = lookupDptInfo(DptId{14, 999});
    TEST_ASSERT_NOT_NULL(general);
    TEST_ASSERT_TRUE(general->dpt == dpt::Float32::descriptor);
    TEST_ASSERT_TRUE(lookupDptInfo(DptId{14, 0})->dpt == dpt::ValueAcceleration::descriptor);
    TEST_ASSERT_FALSE(dpt::Float32::id == dpt::ValueAcceleration::id);
    TEST_ASSERT_NULL(lookupDptInfo(DptId{60001, 1}));
}

void test_format_holds_every_width(void)
{
    TEST_ASSERT_EQUAL_UINT16(0u, DptFormat{}.bits());
    for (uint16_t bits = 1; bits < 8; ++bits) {
        TEST_ASSERT_EQUAL_UINT16(bits, DptFormat(bits).bits());
        TEST_ASSERT_EQUAL_UINT8(1u, DptFormat(bits).octets());
    }
    TEST_ASSERT_EQUAL_UINT16(112u, DptFormat(112).bits());
    TEST_ASSERT_EQUAL_UINT8(14u, DptFormat(112).octets());
    TEST_ASSERT_EQUAL_UINT16(64u, DptFormat(64, DptNumeric::Signed).bits());
    TEST_ASSERT_TRUE(DptFormat(64, DptNumeric::Signed).numeric() == DptNumeric::Signed);
    TEST_ASSERT_FALSE(DptFormat(64).isVariable());
    TEST_ASSERT_TRUE(DptFormat(64, DptNumeric::VariableText).isVariable());
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_plain_numbers);
    RUN_TEST(test_scaled_numbers);
    RUN_TEST(test_two_octet_floats);
    RUN_TEST(test_controlled_values);
    RUN_TEST(test_time_and_date);
    RUN_TEST(test_date_and_time);
    RUN_TEST(test_access_data);
    RUN_TEST(test_text);
    RUN_TEST(test_text_of_variable_length);
    RUN_TEST(test_scenes);
    RUN_TEST(test_enumerations);
    RUN_TEST(test_flags);
    RUN_TEST(test_values_with_status_or_command);
    RUN_TEST(test_system_and_metering_structs);
    RUN_TEST(test_setpoints_and_forecasts);
    RUN_TEST(test_colours);
    RUN_TEST(test_converter_status);
    RUN_TEST(test_every_codec_keeps_to_its_format);
    RUN_TEST(test_catalogue);
    RUN_TEST(test_format_holds_every_width);
    return UNITY_END();
}
