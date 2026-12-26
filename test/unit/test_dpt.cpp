// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file test_dpt.cpp
 * @brief Unit tests for Data Point Types (DPT)
 * 
 * @spec KNX Specification 03/07/02 Datapoint Types v2.1
 * @spec KNX Interworking Standard v2.1 - System Specifications
 * @note Tests validate encoding/decoding per official KNX DPT specifications
 * @note Each DPT test should verify boundary conditions and spec-defined ranges
 */

#include "unity.h"
#include "knx/application/dpt.hpp"
#include "knx/constants.hpp"
#include <algorithm>
#include <array>
#include <span>
#include <string>
#include <vector>
#include <cmath>

using namespace knx::application;

template <size_t Capacity = 32, typename EncoderFn>
static std::vector<uint8_t> encodePayload(EncoderFn&& encoder)
{
    std::array<uint8_t, Capacity> buffer{};
    auto result = encoder(std::span<uint8_t>(buffer));
    TEST_ASSERT_TRUE(result.isOk());
    return std::vector<uint8_t>(buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(result.value()));
}

void setUp(void) {
    // Set up code here
}

void tearDown(void) {
    // Clean up code here
}

// DPT 1 - Boolean
void test_dpt1_encode_true(void) {
    auto data = encodePayload([](std::span<uint8_t> out) { return Dpt1::encode(true, out); });
    TEST_ASSERT_EQUAL(1, data.size());
    TEST_ASSERT_EQUAL(0x01, data[0] & 0x01);
}

void test_dpt1_encode_false(void) {
    auto data = encodePayload([](std::span<uint8_t> out) { return Dpt1::encode(false, out); });
    TEST_ASSERT_EQUAL(1, data.size());
    TEST_ASSERT_EQUAL(0x00, data[0] & 0x01);
}

void test_dpt1_decode_true(void) {
    std::vector<uint8_t> data = {0x01};
    bool value = false;
    TEST_ASSERT_TRUE(Dpt1::decode(data, value).isOk());
    TEST_ASSERT_TRUE(value);
}

void test_dpt1_decode_false(void) {
    std::vector<uint8_t> data = {0x00};
    bool value = true;
    TEST_ASSERT_TRUE(Dpt1::decode(data, value).isOk());
    TEST_ASSERT_FALSE(value);
}

// DPT 5 - Unsigned integer
void test_dpt5_encode_0(void) {
    auto data = encodePayload([](std::span<uint8_t> out) { return Dpt5::encode(0, out); });
    TEST_ASSERT_EQUAL(1, data.size());
    TEST_ASSERT_EQUAL(0x00, data[0]);
}

void test_dpt5_encode_255(void) {
    auto data = encodePayload([](std::span<uint8_t> out) { return Dpt5::encode(255, out); });
    TEST_ASSERT_EQUAL(1, data.size());
    TEST_ASSERT_EQUAL(0xFF, data[0]);
}

void test_dpt5_encode_128(void) {
    auto data = encodePayload([](std::span<uint8_t> out) { return Dpt5::encode(128, out); });
    TEST_ASSERT_EQUAL(1, data.size());
    TEST_ASSERT_EQUAL(0x80, data[0]);
}

void test_dpt5_decode_0(void) {
    std::vector<uint8_t> data = {0x00};
    uint8_t value = 99;
    TEST_ASSERT_TRUE(Dpt5::decode(data, value).isOk());
    TEST_ASSERT_EQUAL(0, value);
}

void test_dpt5_decode_255(void) {
    std::vector<uint8_t> data = {0xFF};
    uint8_t value = 0;
    TEST_ASSERT_TRUE(Dpt5::decode(data, value).isOk());
    TEST_ASSERT_EQUAL(255, value);
}

// 03/07/02 DPT 5.001: 255 is 100 %.
void test_dpt5_percent_is_scaled(void) {
    TEST_ASSERT_EQUAL_UINT8(0u, percentToScaling(0));
    TEST_ASSERT_EQUAL_UINT8(128u, percentToScaling(50));
    TEST_ASSERT_EQUAL_UINT8(255u, percentToScaling(100));
    TEST_ASSERT_EQUAL_UINT8(255u, percentToScaling(200));
    for (uint8_t percent = 0; percent <= 100u; ++percent) {
        TEST_ASSERT_EQUAL_UINT8(percent, scalingToPercent(percentToScaling(percent)));
    }
}

void test_dpt5_roundtrip(void) {
    uint8_t original = 42;
    uint8_t decoded = 0;

    auto data = encodePayload([&](std::span<uint8_t> out) { return Dpt5::encode(original, out); });
    TEST_ASSERT_TRUE(Dpt5::decode(data, decoded).isOk());
    TEST_ASSERT_EQUAL(original, decoded);
}

// DPT 9 - Float
void test_dpt9_encode_zero(void) {
    auto data = encodePayload([](std::span<uint8_t> out) { return Dpt9::encode(0.0f, out); });
    TEST_ASSERT_EQUAL(2, data.size());
    TEST_ASSERT_EQUAL(0x00, data[0]);
    TEST_ASSERT_EQUAL(0x00, data[1]);
}

void test_dpt9_decode_zero(void) {
    std::vector<uint8_t> data = {0x00, 0x00};
    float value = 1.0f;
    TEST_ASSERT_TRUE(Dpt9::decode(data, value).isOk());
    TEST_ASSERT_EQUAL_FLOAT(0.0f, value);
}

void test_dpt9_roundtrip_positive(void) {
    float original = 21.5f;
    float decoded = 0.0f;

    auto data = encodePayload([&](std::span<uint8_t> out) { return Dpt9::encode(original, out); });
    TEST_ASSERT_EQUAL(2, data.size());
    TEST_ASSERT_TRUE(Dpt9::decode(data, decoded).isOk());
    
    // Allow small floating point error
    TEST_ASSERT_FLOAT_WITHIN(0.1f, original, decoded);
}

void test_dpt9_roundtrip_negative(void) {
    float original = -15.3f;
    float decoded = 0.0f;

    auto data = encodePayload([&](std::span<uint8_t> out) { return Dpt9::encode(original, out); });
    TEST_ASSERT_TRUE(Dpt9::decode(data, decoded).isOk());
    
    // Allow small floating point error
    TEST_ASSERT_FLOAT_WITHIN(0.1f, original, decoded);
}

void test_dpt9_known_wire_vectors(void) {
    struct Dpt9Vector {
        float value;
        std::array<uint8_t, 2> raw;
    };

    const std::array<Dpt9Vector, 7> vectors{{
        {0.0f, {0x00, 0x00}},
        {0.01f, {0x00, 0x01}},
        {20.47f, {0x07, 0xFF}},
        {-0.01f, {0x87, 0xFF}},
        {-20.48f, {0x80, 0x00}},
        {knx::constants::dpt::DPT9_MIN_VALUE, {0xF8, 0x00}},
        {knx::constants::dpt::DPT9_MAX_VALUE, {0x7F, 0xFE}},
    }};

    for (const auto& vector : vectors) {
        const auto encoded = encodePayload([&](std::span<uint8_t> out) { return Dpt9::encode(vector.value, out); });
        TEST_ASSERT_EQUAL_UINT32(vector.raw.size(), static_cast<uint32_t>(encoded.size()));
        TEST_ASSERT_EQUAL_UINT8(vector.raw[0], encoded[0]);
        TEST_ASSERT_EQUAL_UINT8(vector.raw[1], encoded[1]);

        float decoded = 0.0f;
        TEST_ASSERT_TRUE(Dpt9::decode(vector.raw, decoded).isOk());
        TEST_ASSERT_FLOAT_WITHIN(0.01f, vector.value, decoded);
    }
}

// DPT 9 - Boundary conditions per KNX Spec 03/07/02
// Format: SEEE EMMM MMMM MMMM (S=sign, E=4-bit exponent, M=signed 11-bit mantissa)
// Value = (0.01 * M) * 2^E
// Range: -671088.64 to 670433.28 (7FFFh denotes invalid data)

void test_dpt9_minimum_value(void) {
    const float min_value = knx::constants::dpt::DPT9_MIN_VALUE;

    auto data = encodePayload([&](std::span<uint8_t> out) { return Dpt9::encode(min_value, out); });
    TEST_ASSERT_EQUAL(2, data.size());
    TEST_ASSERT_EQUAL_UINT8(0xF8, data[0]);
    TEST_ASSERT_EQUAL_UINT8(0x00, data[1]);
    
    float decoded;
    TEST_ASSERT_TRUE(Dpt9::decode(data, decoded).isOk());
    
    // Allow 0.01% tolerance for floating point
    TEST_ASSERT_FLOAT_WITHIN(fabsf(min_value) * 0.0001f, min_value, decoded);
}

void test_dpt9_maximum_value(void) {
    const float max_value = knx::constants::dpt::DPT9_MAX_VALUE;

    auto data = encodePayload([&](std::span<uint8_t> out) { return Dpt9::encode(max_value, out); });
    TEST_ASSERT_EQUAL(2, data.size());
    TEST_ASSERT_EQUAL_UINT8(0x7F, data[0]);
    TEST_ASSERT_EQUAL_UINT8(0xFE, data[1]);
    
    float decoded;
    TEST_ASSERT_TRUE(Dpt9::decode(data, decoded).isOk());
    
    // Allow 0.01% tolerance for floating point
    TEST_ASSERT_FLOAT_WITHIN(max_value * 0.0001f, max_value, decoded);
}

void test_dpt9_resolution_at_different_ranges(void) {
    // Test resolution at different exponent values
    // Resolution = 0.01 * 2^E
    // At E=0: resolution is 0.01
    float value1 = 1.00f;
    auto data = encodePayload([&](std::span<uint8_t> out) { return Dpt9::encode(value1, out); });
    float decoded1;
    TEST_ASSERT_TRUE(Dpt9::decode(data, decoded1).isOk());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, value1, decoded1);
    
    // At E=5: resolution is 0.32
    float value2 = 100.0f;
    data = encodePayload([&](std::span<uint8_t> out) { return Dpt9::encode(value2, out); });
    float decoded2;
    TEST_ASSERT_TRUE(Dpt9::decode(data, decoded2).isOk());
    TEST_ASSERT_FLOAT_WITHIN(0.5f, value2, decoded2);
    
    // At E=10: resolution is 10.24
    float value3 = 10000.0f;
    data = encodePayload([&](std::span<uint8_t> out) { return Dpt9::encode(value3, out); });
    float decoded3;
    TEST_ASSERT_TRUE(Dpt9::decode(data, decoded3).isOk());
    TEST_ASSERT_FLOAT_WITHIN(20.0f, value3, decoded3);
}

void test_dpt9_small_positive_values(void) {
    // Test small positive values near zero
    float values[] = {0.01f, 0.1f, 1.0f, 10.0f};
    for (size_t i = 0; i < sizeof(values)/sizeof(values[0]); i++) {
        auto data = encodePayload([&](std::span<uint8_t> out) { return Dpt9::encode(values[i], out); });
        float decoded;
        TEST_ASSERT_TRUE(Dpt9::decode(data, decoded).isOk());
        TEST_ASSERT_FLOAT_WITHIN(values[i] * 0.02f, values[i], decoded);
    }
}

void test_dpt9_small_negative_values(void) {
    // Test small negative values near zero
    float values[] = {-0.01f, -0.1f, -1.0f, -10.0f};
    for (size_t i = 0; i < sizeof(values)/sizeof(values[0]); i++) {
        auto data = encodePayload([&](std::span<uint8_t> out) { return Dpt9::encode(values[i], out); });
        float decoded;
        TEST_ASSERT_TRUE(Dpt9::decode(data, decoded).isOk());
        TEST_ASSERT_FLOAT_WITHIN(fabsf(values[i]) * 0.02f, values[i], decoded);
    }
}

void test_dpt9_temperature_range(void) {
    // Common temperature sensor range: -50°C to +50°C
    float temps[] = {-50.0f, -20.0f, 0.0f, 20.0f, 50.0f};
    for (size_t i = 0; i < sizeof(temps)/sizeof(temps[0]); i++) {
        auto data = encodePayload([&](std::span<uint8_t> out) { return Dpt9::encode(temps[i], out); });
        float decoded;
        TEST_ASSERT_TRUE(Dpt9::decode(data, decoded).isOk());
        // Temperature should be within 0.1°C
        TEST_ASSERT_FLOAT_WITHIN(0.1f, temps[i], decoded);
    }
}

void test_dpt9_invalid_data_size(void) {
    // Test decoding with invalid data sizes
    float value;
    
    TEST_ASSERT_TRUE(Dpt9::decode(std::span<const uint8_t>{}, value).isError());  // Empty
    TEST_ASSERT_TRUE(Dpt9::decode(std::array<uint8_t, 1>{0x00}, value).isError());  // Too short
    // Note: Too long should either fail or use first 2 bytes
}

void test_dpt9_mantissa_boundaries(void) {
    // Test mantissa boundaries
    // Format: SEEE EMMM MMMM MMMM (S=sign, E=exponent, M=signed 11-bit mantissa)
    std::vector<uint8_t> data;
    
    // Max positive mantissa (+2047) with exponent 0
    // 0000 0111 1111 1111 = 0x07FF
    data = {0x07, 0xFF};
    float decoded;
    TEST_ASSERT_TRUE(Dpt9::decode(data, decoded).isOk());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 20.47f, decoded);
    
    // Min negative mantissa (-2048) with exponent 0
    // 1000 0000 0000 0000 = 0x8000
    data = {0x80, 0x00};
    TEST_ASSERT_TRUE(Dpt9::decode(data, decoded).isOk());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, -20.48f, decoded);

    // Highest negative mantissa before wrap (-1) with exponent 0
    // 1000 0111 1111 1111 = 0x87FF
    data = {0x87, 0xFF};
    TEST_ASSERT_TRUE(Dpt9::decode(data, decoded).isOk());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, -0.01f, decoded);
}

void test_dpt_lookup_prefers_exact_subtype_and_falls_back_to_main_type(void) {
    const auto* exact = lookupDptInfo(dpt::Switch::id);
    TEST_ASSERT_NOT_NULL(exact);
    TEST_ASSERT_TRUE(exact->dpt == dpt::Switch::descriptor);

    const auto* fallback = lookupDptInfo(DptId{1, 99});
    TEST_ASSERT_NOT_NULL(fallback);
    TEST_ASSERT_TRUE(fallback->dpt == dpt::Bool::descriptor);

    TEST_ASSERT_NULL(lookupDptInfo(DptId{60001, 1}));
}

void test_dpt_catalogue_numbers_are_unique(void) {
    const auto entries = dptCatalogue();
    TEST_ASSERT_TRUE(entries.size() > 300u);
    for (size_t i = 0; i < entries.size(); ++i) {
        for (size_t j = i + 1; j < entries.size(); ++j) {
            TEST_ASSERT_FALSE(entries[i].dpt.id == entries[j].dpt.id);
        }
    }
}

void test_dpt_format_holds_every_width(void) {
    TEST_ASSERT_EQUAL_UINT16(0u, DptFormat{}.bits());
    for (uint16_t bits = 1; bits < 8; ++bits) {
        TEST_ASSERT_EQUAL_UINT16(bits, DptFormat(bits).bits());
        TEST_ASSERT_EQUAL_UINT8(1u, DptFormat(bits).octets());
    }
    TEST_ASSERT_EQUAL_UINT16(112u, DptFormat(112).bits());
    TEST_ASSERT_EQUAL_UINT8(14u, DptFormat(112).octets());
    TEST_ASSERT_TRUE(DptFormat(64, DptNumeric::Signed).numeric() == DptNumeric::Signed);
    TEST_ASSERT_EQUAL_UINT16(64u, DptFormat(64, DptNumeric::Signed).bits());
}

// Encoding gives exactly the octets, decoding them the value again, a shorter
// buffer or payload is refused.
template <typename DptT, size_t N>
static typename DptT::value_type roundTrip(const typename DptT::value_type& value, const uint8_t (&wire)[N])
{
    static_assert(N == DptT::format.octets());
    const auto data = encodePayload([&](std::span<uint8_t> out) { return DptT::encode(value, out); });
    TEST_ASSERT_EQUAL_UINT32(N, static_cast<uint32_t>(data.size()));
    TEST_ASSERT_TRUE(std::equal(data.begin(), data.end(), wire));
    std::array<uint8_t, N> small{};
    TEST_ASSERT_TRUE(DptT::encode(value, std::span<uint8_t>(small).first(N - 1)).isError());
    TEST_ASSERT_TRUE(DptT::decode(std::span<const uint8_t>(wire).first(N - 1)).isError());
    const auto decoded = DptT::decode(wire);
    TEST_ASSERT_TRUE(decoded.isOk());
    const auto again = encodePayload([&](std::span<uint8_t> out) { return DptT::encode(decoded.value(), out); });
    TEST_ASSERT_TRUE(std::equal(again.begin(), again.end(), wire));
    return decoded.value();
}

// Every codec of the catalogue takes exactly the octets its format says. All
// zeros is a value of each but the dates, which have no day 0 and, for DPT 19,
// reserved bits at the end.
template <typename Codec>
static void checkCodec()
{
    std::array<uint8_t, 32> zeros{};
    typename Codec::Value value{};
    const size_t octets = Codec::kFormat.octets();
    std::array<uint8_t, 32> ones{};
    ones.fill(1);
    if (octets > 1) { ones[octets - 1] = 0; }
    if (Codec::kFormat.bits() == Dpt11::kFormat.bits()) { ones[2] = 1; }
    TEST_ASSERT_TRUE(Codec::decode(std::span<const uint8_t>(zeros).first(octets), value).isOk()
                     || Codec::decode(std::span<const uint8_t>(ones).first(octets), value).isOk());
    TEST_ASSERT_TRUE(Codec::decode(std::span<const uint8_t>(ones).first(octets - 1), value).isError());
    std::array<uint8_t, 32> out{};
    TEST_ASSERT_TRUE(Codec::encode(value, std::span<uint8_t>(out).first(octets - 1)).isError());
    const auto written = Codec::encode(value, out);
    TEST_ASSERT_TRUE(written.isOk());
    TEST_ASSERT_EQUAL_UINT32(static_cast<uint32_t>(octets), static_cast<uint32_t>(written.value()));
}

void test_every_catalogue_codec_has_the_width_of_its_format(void) {
#define KNX_DPT_CATALOG_ENTRY(symbol, mainNumber, subNumber, codecType, shortName, description) \
    if constexpr (dptCodecEnabled<codecType>) { checkCodec<codecType>(); }
#include "knx/application/dpt_catalog.inc"
#undef KNX_DPT_CATALOG_ENTRY
}

void test_typed_dpt1_and_dpt14(void) {
    TEST_ASSERT_TRUE(roundTrip<dpt::Switch>(true, {0x01}));
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 42.5f, roundTrip<dpt::Float4Byte>(42.5f, {0x42, 0x2A, 0x00, 0x00}));
}

void test_typed_dpt10(void) {
    Dpt10Value value{};
    value.dayOfWeek = 2;
    value.hour = 14;
    value.minute = 37;
    value.second = 42;
    roundTrip<dpt::TimeOfDay>(value, {0x4E, 0x25, 0x2A});
}

void test_typed_dpt16(void) {
    const std::string text =
        roundTrip<dpt::Label>("KNX test", {'K', 'N', 'X', ' ', 't', 'e', 's', 't', 0, 0, 0, 0, 0, 0});
    TEST_ASSERT_EQUAL_STRING("KNX test", text.c_str());
}

// The octets below are written out from the format drawings of 03/07/02.
void test_enumerations_and_bit_sets(void) {
    TEST_ASSERT_EQUAL_UINT8(3u, roundTrip<dpt::UpDownAction>(3, {0x03}));
    uint8_t octet = 0;
    TEST_ASSERT_TRUE(dpt::UpDownAction::encode(4, std::span<uint8_t>(&octet, 1)).isError());
    TEST_ASSERT_EQUAL_UINT8(5u, roundTrip<dpt::OccMode>(5, {0x05}));
    TEST_ASSERT_EQUAL_HEX8(0x81, roundTrip<dpt::StatusGen>(0x81, {0x81}));
    TEST_ASSERT_EQUAL_HEX16(0x8001, roundTrip<dpt::StatusRHCC>(0x8001, {0x80, 0x01}));
    TEST_ASSERT_EQUAL_HEX32(0x80010003, roundTrip<dpt::CombinedInfoOnOff>(0x80010003, {0x80, 0x01, 0x00, 0x03}));
    TEST_ASSERT_EQUAL_HEX32(0x800001, roundTrip<dpt::ChannelActivation24>(0x800001, {0x80, 0x00, 0x01}));
    std::array<uint8_t, 3> three{};
    TEST_ASSERT_TRUE(dpt::ChannelActivation24::encode(0x1000000u, three).isError());
}

void test_dpt29_energy_64_bit(void) {
    TEST_ASSERT_TRUE(roundTrip<dpt::ActiveEnergyV64>(-2, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFE}) == -2);
    TEST_ASSERT_TRUE(roundTrip<dpt::ActiveEnergyV64>(0x0102030405060708, {1, 2, 3, 4, 5, 6, 7, 8}) == 0x0102030405060708);
}

void test_scene_info_and_configuration(void) {
    const auto info = roundTrip<dpt::SceneInfo>({.sceneNumber = 5, .inactive = true}, {0x45});
    TEST_ASSERT_EQUAL_UINT8(5u, info.sceneNumber);
    TEST_ASSERT_TRUE(info.inactive);
    const auto config = roundTrip<dpt::SceneConfig>({.number = 63, .bit6 = false, .bit7 = true}, {0xBF});
    TEST_ASSERT_EQUAL_UINT8(63u, config.number);
    TEST_ASSERT_TRUE(config.bit7);
    uint8_t octet = 0;
    TEST_ASSERT_TRUE(dpt::SceneConfig::encode({.number = 64}, std::span<uint8_t>(&octet, 1)).isError());
    TEST_ASSERT_TRUE(dpt::SceneInfo::encode({.sceneNumber = 64}, std::span<uint8_t>(&octet, 1)).isError());
}

void test_compound_system_types(void) {
    const auto next = roundTrip<dpt::HVACModeNext>({.delayMinutes = 0x0102, .mode = 3}, {0x01, 0x02, 0x03});
    TEST_ASSERT_EQUAL_UINT16(0x0102, next.delayMinutes);
    const auto version = roundTrip<dpt::Version>({.magic = 1, .version = 2, .revision = 3}, {0x08, 0x83});
    TEST_ASSERT_EQUAL_UINT8(2u, version.version);
    std::array<uint8_t, 2> two{};
    TEST_ASSERT_TRUE(dpt::Version::encode({.magic = 32}, two).isError());
    const auto serial = roundTrip<dpt::SerNum>({.manufacturer = 0x00FA, .number = 0x01020304},
                                               {0x00, 0xFA, 0x01, 0x02, 0x03, 0x04});
    TEST_ASSERT_EQUAL_HEX32(0x01020304, serial.number);
    const auto speed = roundTrip<dpt::ScalingSpeed>({.time = 0x0100, .value = 0xFF}, {0x01, 0x00, 0xFF});
    TEST_ASSERT_EQUAL_UINT8(0xFF, speed.value);

    Dpt219Value alarm{};
    alarm.logNumber = 1;
    alarm.alarmPriority = 2;
    alarm.applicationArea = 10;
    alarm.errorClass = 4;
    alarm.timeStampSupported = true;
    alarm.errorCodeSupported = true;
    alarm.inAlarm = true;
    alarm.locked = true;
    TEST_ASSERT_TRUE(roundTrip<dpt::AlarmInfo>(alarm, {0x01, 0x02, 0x0A, 0x04, 0x0A, 0x05}).locked);

    // T is bit 0 and E bit 1, both 1 for "not valid".
    const auto tariff = roundTrip<dpt::TariffActiveEnergy>(
        {.energyWh = -1, .tariff = 7, .energyValid = false, .tariffValid = true}, {0xFF, 0xFF, 0xFF, 0xFF, 0x07, 0x02});
    TEST_ASSERT_FALSE(tariff.energyValid);
    TEST_ASSERT_TRUE(tariff.tariffValid);
}

void test_compound_float_types(void) {
    const auto setpoints = roundTrip<dpt::TempRoomSetpSetF16>({.comfort = 21.0f, .standby = 19.0f, .economy = -1.0f},
                                                              {0x0C, 0x1A, 0x07, 0x6C, 0x87, 0x9C});
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 19.0f, setpoints.standby);
    // 7FFFh is "invalid data" in each field on its own.
    const uint8_t noStandby[] = {0x0C, 0x1A, 0x7F, 0xFF, 0x87, 0x9C};
    const auto partial = dpt::TempRoomSetpSetF16::decode(noStandby);
    TEST_ASSERT_TRUE(partial.isOk());
    TEST_ASSERT_TRUE(std::isnan(partial.value().standby));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 21.0f, partial.value().comfort);

    const auto place = roundTrip<dpt::GeographicalLocation>({.longitude = 25.0f, .latitude = -0.5f},
                                                            {0x41, 0xC8, 0x00, 0x00, 0xBF, 0x00, 0x00, 0x00});
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, -0.5f, place.latitude);
}

void test_colour_types(void) {
    TEST_ASSERT_EQUAL_UINT8(20u, roundTrip<dpt::RgbColor>({10, 20, 30}, {10, 20, 30}).green);

    Dpt251Value rgbw{.red = 1, .green = 2, .blue = 3, .white = 4, .redValid = true, .whiteValid = true};
    TEST_ASSERT_TRUE(roundTrip<dpt::ColourRGBW>(rgbw, {1, 2, 3, 4, 0x00, 0x09}).redValid);

    Dpt249Value transition{.timePeriod = 0x0102, .colourTemperature = 0x0BB8, .brightness = 0x80,
                           .timePeriodValid = true, .brightnessValid = true};
    TEST_ASSERT_FALSE(roundTrip<dpt::BrightnessColourTemperatureTransition>(
        transition, {0x01, 0x02, 0x0B, 0xB8, 0x80, 0x05}).colourTemperatureValid);

    const Dpt3Value up{true, 1};
    const Dpt3Value down{false, 7};
    TEST_ASSERT_TRUE(roundTrip<dpt::BrightnessColourTemperatureControl>(
        {.colourTemperature = up, .brightness = down, .colourTemperatureValid = true}, {0x09, 0x07, 0x02})
                         .colourTemperatureValid);
    TEST_ASSERT_TRUE(roundTrip<dpt::RelativeControlRGBW>(
        {.red = up, .green = down, .redValid = true, .whiteValid = true}, {0x09, 0x07, 0x00, 0x00, 0x09}).redValid);
    TEST_ASSERT_TRUE(roundTrip<dpt::RelativeControlXyY>(
        {.saturation = up, .brightness = down, .saturationValid = true}, {0x09, 0x00, 0x07, 0x04}).saturationValid);
    TEST_ASSERT_EQUAL_UINT8(7u, roundTrip<dpt::RelativeControlRGB>({.red = up, .blue = down}, {0x09, 0x00, 0x07})
                                    .blue.stepCode);
}

// Test runner
int run_all_dpt_tests(void) {
    UNITY_BEGIN();
    
    // DPT 1 tests
    RUN_TEST(test_dpt1_encode_true);
    RUN_TEST(test_dpt1_encode_false);
    RUN_TEST(test_dpt1_decode_true);
    RUN_TEST(test_dpt1_decode_false);
    
    // DPT 5 tests
    RUN_TEST(test_dpt5_encode_0);
    RUN_TEST(test_dpt5_percent_is_scaled);
    RUN_TEST(test_dpt5_encode_255);
    RUN_TEST(test_dpt5_encode_128);
    RUN_TEST(test_dpt5_decode_0);
    RUN_TEST(test_dpt5_decode_255);
    RUN_TEST(test_dpt5_roundtrip);
    
    // DPT 9 tests
    RUN_TEST(test_dpt9_encode_zero);
    RUN_TEST(test_dpt9_decode_zero);
    RUN_TEST(test_dpt9_roundtrip_positive);
    RUN_TEST(test_dpt9_known_wire_vectors);
    RUN_TEST(test_dpt9_roundtrip_negative);
    
    // DPT 9 boundary tests (KNX Spec 03/07/02)
    RUN_TEST(test_dpt9_minimum_value);
    RUN_TEST(test_dpt9_maximum_value);
    RUN_TEST(test_dpt9_resolution_at_different_ranges);
    RUN_TEST(test_dpt9_small_positive_values);
    RUN_TEST(test_dpt9_small_negative_values);
    RUN_TEST(test_dpt9_temperature_range);
    RUN_TEST(test_dpt9_invalid_data_size);
    RUN_TEST(test_dpt9_mantissa_boundaries);
    RUN_TEST(test_dpt_lookup_prefers_exact_subtype_and_falls_back_to_main_type);
    RUN_TEST(test_dpt_catalogue_numbers_are_unique);
    RUN_TEST(test_dpt_format_holds_every_width);
    RUN_TEST(test_every_catalogue_codec_has_the_width_of_its_format);
    RUN_TEST(test_typed_dpt1_and_dpt14);
    RUN_TEST(test_typed_dpt10);
    RUN_TEST(test_typed_dpt16);
    RUN_TEST(test_enumerations_and_bit_sets);
    RUN_TEST(test_dpt29_energy_64_bit);
    RUN_TEST(test_scene_info_and_configuration);
    RUN_TEST(test_compound_system_types);
    RUN_TEST(test_compound_float_types);
    RUN_TEST(test_colour_types);
    
    return UNITY_END();
}

int main() {
    return run_all_dpt_tests();
}
