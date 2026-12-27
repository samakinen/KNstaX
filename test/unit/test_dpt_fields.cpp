// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file test_dpt_fields.cpp
 * @brief The building blocks of datapoint types: scaled numbers and fields.
 */

#include "unity.h"
#include "knx/application/dpt.hpp"
#include <array>
#include <cmath>
#include <limits>
#include <string>
#include <type_traits>

using namespace knx::application;
using namespace knx::application::value;

void setUp(void) {}
void tearDown(void) {}

namespace {

enum class Colour : uint8_t { Red = 0, Green = 1, Blue = 2 };

struct Inner {
    bool up{false};
    uint8_t step{0};
};
using InnerFields = DptFields<Inner, Reserved<4>, Field<&Inner::up, 1>, Field<&Inner::step, 3>>;

struct Everything {
    Colour colour{Colour::Red};
    bool flag{false};
    bool valid{true};
    uint16_t wide{0};
    int8_t negative{0};
    Scaling scaled{};
    float half{0.0f};
    float whole{0.0f};
    std::array<Inner, 2> steps{};
};
using EverythingFields =
    DptFields<Everything, Field<&Everything::colour, 4, 0, 2>, Reserved<1>, Field<&Everything::flag, 1>,
              InvertedFlag<&Everything::valid>, Reserved<1, true>, Field<&Everything::wide, 13>,
              Field<&Everything::negative, 3>, Field<&Everything::scaled, 8>, Field<&Everything::half, 16>,
              Field<&Everything::whole, 32>, NestedArray<&Everything::steps, InnerFields>>;

// Mixing up percent and steps does not compile.
static_assert(!std::is_convertible_v<int, Scaling>);
static_assert(!std::is_convertible_v<Scaling, int>);
static_assert(!std::is_constructible_v<Scaling, uint8_t>);
static_assert(!std::is_convertible_v<TimePeriod10Ms, TimePeriod100Ms>);
static_assert(sizeof(Scaling) == 1u && sizeof(TimePeriod100Ms) == 2u);

static_assert(Scaling::of(50).raw() == 128u);
static_assert(Scaling::of(100).raw() == 255u);
static_assert(Scaling::of(0.4f).raw() == 1u);
static_assert(Angle::of(180).raw() == 128u);
static_assert(PercentV16::of(-12.5f).raw() == -1250);
static_assert(TimePeriod100Ms::of(1500).raw() == 15u);

} // namespace

void test_scaled_numbers_round_to_the_nearest_step_and_stay_in_range(void)
{
    for (int percent = 0; percent <= 100; ++percent) {
        TEST_ASSERT_EQUAL(percent, Scaling::of(percent).to());
    }
    for (int degrees = 0; degrees <= 360; ++degrees) {
        TEST_ASSERT_TRUE(std::abs(Angle::of(degrees).to<float>() - static_cast<float>(degrees)) <= 0.71f);
    }
    TEST_ASSERT_EQUAL(255, Scaling::of(200).raw());
    TEST_ASSERT_EQUAL(0, Scaling::of(-1).raw());
    TEST_ASSERT_EQUAL(0, Scaling::of(std::numeric_limits<float>::quiet_NaN()).raw());
    TEST_ASSERT_EQUAL(255, Scaling::of(std::numeric_limits<float>::infinity()).raw());
    TEST_ASSERT_EQUAL(255, Scaling::of(std::numeric_limits<uint64_t>::max()).raw());
    TEST_ASSERT_EQUAL(0, Scaling::of(std::numeric_limits<int64_t>::min()).raw());
    TEST_ASSERT_EQUAL(-32768, DeltaTime100Ms::of(std::numeric_limits<int32_t>::min()).raw());
    TEST_ASSERT_EQUAL(-15, DeltaTime100Ms::of(-1451).raw());
    TEST_ASSERT_EQUAL(-1500, DeltaTime100Ms::fromRaw(-15).to());
}

void test_fields_are_laid_out_in_order(void)
{
    TEST_ASSERT_EQUAL_STRING("N4r1B2r1U13V3U8F16F32r4B1U3r4B1U3", dptNotation<EverythingFields>().data());
    static_assert(EverythingFields::kFormat.octets() == 12u);

    Everything value;
    value.colour = Colour::Blue;
    value.flag = true;
    value.valid = false;
    value.wide = 0x1234;
    value.negative = -3;
    value.scaled = Scaling::of(100);
    value.half = 21.0f;
    value.whole = 1.0f;
    value.steps = {Inner{true, 5}, Inner{false, 7}};

    std::array<uint8_t, 12> octets;
    octets.fill(0xAA);  // encode() clears what it does not set
    TEST_ASSERT_TRUE(EverythingFields::encode(value, octets).isOk());
    // 0010 0 1 1 0 | 1 0010 0011 0100 | 101
    const std::array<uint8_t, 12> expected{0x26, 0x91, 0xA5, 0xFF, 0x0C, 0x1A, 0x3F, 0x80, 0x00, 0x00, 0x0D, 0x07};
    TEST_ASSERT_TRUE(octets == expected);

    Everything back;
    TEST_ASSERT_TRUE(EverythingFields::decode(octets, back).isOk());
    TEST_ASSERT_TRUE(back.colour == Colour::Blue);
    TEST_ASSERT_TRUE(back.flag);
    TEST_ASSERT_FALSE(back.valid);
    TEST_ASSERT_EQUAL_HEX16(0x1234, back.wide);
    TEST_ASSERT_EQUAL(-3, back.negative);
    TEST_ASSERT_EQUAL(100, back.scaled.to());
    TEST_ASSERT_EQUAL_FLOAT(21.0f, back.half);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, back.whole);
    TEST_ASSERT_TRUE(back.steps[0].up);
    TEST_ASSERT_EQUAL(5, back.steps[0].step);
    TEST_ASSERT_EQUAL(7, back.steps[1].step);
}

void test_fields_refuse_what_is_out_of_range(void)
{
    std::array<uint8_t, 12> octets{};
    Everything value;
    value.wide = 0x2000;  // 14 bits
    TEST_ASSERT_TRUE(EverythingFields::encode(value, octets).isError());
    value.wide = 0;
    value.negative = 4;  // V3 is -4…3
    TEST_ASSERT_TRUE(EverythingFields::encode(value, octets).isError());
    value.negative = -4;
    TEST_ASSERT_TRUE(EverythingFields::encode(value, octets).isOk());
    value.whole = std::numeric_limits<float>::infinity();
    TEST_ASSERT_TRUE(EverythingFields::encode(value, octets).isError());

    Everything out;
    out.wide = 99;
    octets.fill(0);
    octets[0] = 0x30;  // colour 3 is reserved
    TEST_ASSERT_TRUE(EverythingFields::decode(octets, out).isError());
    octets[0] = 0x01;  // a reserved bit that has to be 0
    TEST_ASSERT_TRUE(EverythingFields::decode(octets, out).isError());
    TEST_ASSERT_EQUAL(99, out.wide);  // untouched
    octets[0] = 0x08;  // a reserved bit that is ignored
    TEST_ASSERT_TRUE(EverythingFields::decode(octets, out).isOk());
    TEST_ASSERT_TRUE(EverythingFields::decode(std::span<const uint8_t>(octets).first(11), out).isError());
    TEST_ASSERT_TRUE(EverythingFields::encode(value, std::span<uint8_t>(octets).first(11)).isError());
}

void test_single_values(void)
{
    using Three = DptEnum<Colour::Blue, 2>;
    std::array<uint8_t, 2> octets{};
    TEST_ASSERT_EQUAL_STRING("N2", dptNotation<Three>().data());
    TEST_ASSERT_TRUE(Three::encode(Colour::Blue, octets).isOk());
    TEST_ASSERT_EQUAL_HEX8(0x02, octets[0]);  // less than an octet: in its low bits
    octets[0] = 3;
    Colour colour = Colour::Green;
    TEST_ASSERT_TRUE(Three::decode(octets, colour).isError());
    TEST_ASSERT_TRUE(colour == Colour::Green);

    using Delay = DptScaledCodec<DeltaTime10Ms>;
    static_assert(Delay::kFormat == DptFormat{16, DptNumeric::Signed});
    TEST_ASSERT_EQUAL_STRING("V16", dptNotation<Delay>().data());
    TEST_ASSERT_TRUE(Delay::encode(DeltaTime10Ms::of(-20), octets).isOk());
    TEST_ASSERT_EQUAL_HEX8(0xFF, octets[0]);
    TEST_ASSERT_EQUAL_HEX8(0xFE, octets[1]);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_scaled_numbers_round_to_the_nearest_step_and_stay_in_range);
    RUN_TEST(test_fields_are_laid_out_in_order);
    RUN_TEST(test_fields_refuse_what_is_out_of_range);
    RUN_TEST(test_single_values);
    return UNITY_END();
}
