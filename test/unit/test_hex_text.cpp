// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sami Mäkinen

/**
 * @file test_hex_text.cpp
 * @brief Unit tests for knx::util::formatHexBytes (HexText)
 */

#include "knx/util/hex.hpp"

#include <unity.h>

#include <array>
#include <cstdint>
#include <string>
#include <type_traits>
#include <vector>

using knx::util::formatHexBytes;
using knx::util::HexText;

void setUp() {}
void tearDown() {}

static void test_empty_is_brackets() {
    TEST_ASSERT_EQUAL_STRING("[]", formatHexBytes({}).c_str());
}

static void test_octets_upper_case_space_separated() {
    const std::array<uint8_t, 3> data{0x01, 0xAB, 0xFF};
    const auto text = formatHexBytes(data);
    TEST_ASSERT_EQUAL_STRING("[01 AB FF]", text.c_str());
    TEST_ASSERT_EQUAL_UINT(10u, text.view().size());
}

static void test_exactly_max_bytes_fits_whole() {
    std::vector<uint8_t> data(HexText::kMaxBytes, 0x5A);
    std::string expected = "[";
    for (size_t i = 0; i < data.size(); ++i) {
        expected += (i == 0 ? "5A" : " 5A");
    }
    expected += "]";
    TEST_ASSERT_EQUAL_STRING(expected.c_str(), formatHexBytes(data).c_str());
}

static void test_longer_input_is_cut_with_count_left_out() {
    std::vector<uint8_t> data(HexText::kMaxBytes + 231u);
    for (size_t i = 0; i < data.size(); ++i) {
        data[i] = static_cast<uint8_t>(i + 1u);
    }
    const auto text = formatHexBytes(data);
    const std::string s(text.view());
    TEST_ASSERT_EQUAL_STRING("[01 02 ", s.substr(0, 7).c_str());
    TEST_ASSERT_EQUAL_STRING(" 20 +231]", s.substr(s.size() - 9).c_str());
    TEST_ASSERT_EQUAL_UINT(s.size(), std::string(text.c_str()).size());
}

static void test_one_over_max_bytes() {
    std::vector<uint8_t> data(HexText::kMaxBytes + 1u, 0x00);
    const std::string s(formatHexBytes(data).view());
    TEST_ASSERT_EQUAL_STRING(" 00 +1]", s.substr(s.size() - 7).c_str());
}

static void test_holds_its_text_without_heap() {
    // The text lives in the object: copying it keeps a valid c_str() and the
    // type owns no pointer to heap storage.
    static_assert(std::is_trivially_copyable_v<HexText>);
    const std::array<uint8_t, 2> data{0x12, 0x34};
    const HexText copy = formatHexBytes(data);
    TEST_ASSERT_EQUAL_STRING("[12 34]", copy.c_str());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_empty_is_brackets);
    RUN_TEST(test_octets_upper_case_space_separated);
    RUN_TEST(test_exactly_max_bytes_fits_whole);
    RUN_TEST(test_longer_input_is_cut_with_count_left_out);
    RUN_TEST(test_one_over_max_bytes);
    RUN_TEST(test_holds_its_text_without_heap);
    return UNITY_END();
}
