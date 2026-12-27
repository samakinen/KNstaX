// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file test_dpt_layout.cpp
 * @brief Every type of the catalogue has the standard's layout and name.
 *
 * The formulas below are those of the "Format" lines of 03/07/02, with the
 * reserved bits (r) where the drawing of the octets has them, and those of the
 * field lists of ETS for the later types. Three "Format" lines are not what the
 * same clause draws, and the drawing holds: 206.105 (written N8U16), 245.600 (no
 * reserved bits) and 265.x (B1 for an octet).
 */

#include "unity.h"
#include "knx/application/dpt.hpp"
#include <cctype>
#include <cstdio>
#include <string>
#include <string_view>

using namespace knx::application;

void setUp(void) {}
void tearDown(void) {}

namespace {

#define KNX_DATE_TIME "U8r4U4r3U5U3U5r2U6r2U6B10r6"
#define KNX_REGISTER "V32U8r6B2"
#define KNX_REGISTERS_4 KNX_REGISTER KNX_REGISTER KNX_REGISTER KNX_REGISTER
#define KNX_REGISTERS_5 KNX_REGISTERS_4 KNX_REGISTER
#define KNX_REGISTERS_6 KNX_REGISTERS_5 KNX_REGISTER
#define KNX_REGISTERS_11 KNX_REGISTERS_6 KNX_REGISTERS_5

struct Layout {
    uint16_t main;
    uint16_t firstSub;
    uint16_t lastSub;
    std::string_view formula;
};

constexpr Layout kLayouts[] = {
    {1, 1, 1201, "B1"},
    {2, 1, 12, "B2"},
    {3, 7, 8, "B1U3"},
    {4, 1, 2, "A8"},
    {5, 1, 100, "U8"},
    {6, 1, 10, "V8"},
    {6, 20, 20, "B5N3"},
    {7, 1, 600, "U16"},
    {8, 1, 12, "V16"},
    {9, 1, 31, "F16"},
    {10, 1, 1, "N3U5r2U6r2U6"},
    {11, 1, 1, "r3U5r4U4r1U7"},
    {12, 1, 1201, "U32"},
    {13, 1, 1201, "V32"},
    {14, 0, 1201, "F32"},
    {15, 0, 0, "U4U4U4U4U4U4B4N4"},
    {16, 0, 1, "A112"},
    {17, 1, 1, "r2U6"},
    {18, 1, 1, "B1r1U6"},
    {19, 1, 1, KNX_DATE_TIME},
    {20, 1, 1221, "N8"},
    {21, 1, 1, "r3B5"},
    {21, 2, 2, "r5B3"},
    {21, 100, 100, "B8"},
    {21, 101, 101, "r7B1"},
    {21, 102, 102, "B8"},
    {21, 103, 104, "r5B3"},
    {21, 105, 105, "r7B1"},
    {21, 106, 106, "r4B4"},
    {21, 107, 107, "r3B5"},
    {21, 601, 601, "r1B7"},
    {21, 1000, 1001, "r5B3"},
    {21, 1002, 1002, "r7B1"},
    {21, 1010, 1200, "B8"},
    {21, 1201, 1201, "r5B3"},
    {22, 100, 100, "r8B8"},
    {22, 101, 101, "r1B15"},
    {22, 102, 103, "r7B9"},
    {22, 1000, 1000, "r10B2r1B2r1"},
    {22, 1010, 1010, "B16"},
    {23, 1, 102, "N2"},
    {25, 1000, 1000, "U4U4"},
    {26, 1, 1, "r1B1U6"},
    {27, 1, 1, "B32"},
    {29, 10, 12, "V64"},
    {30, 1010, 1010, "B24"},
    {31, 101, 101, "N3"},
    {200, 100, 101, "r7B1Z8"},
    {201, 100, 109, "N8Z8"},
    {202, 1, 2, "U8Z8"},
    {203, 2, 104, "U16Z8"},
    {204, 1, 1, "V8Z8"},
    {205, 2, 103, "V16Z8"},
    {206, 100, 105, "U16N8"},
    {207, 100, 100, "U8r4B4"},
    {207, 101, 102, "U8r6B2"},
    {207, 104, 104, "U8r4B4"},
    {207, 105, 105, "U8r3B5"},
    {207, 600, 600, "U8B8"},
    {209, 100, 100, "V16r3B5"},
    {209, 101, 102, "V16r4B4"},
    {209, 103, 103, "V16r5B3"},
    {210, 100, 100, "V16r4B12"},
    {211, 100, 100, "U8N8"},
    {212, 100, 101, "V16V16V16"},
    {213, 100, 102, "V16V16V16V16"},
    {214, 100, 100, "V16U8r2B6"},
    {214, 101, 101, "V16U8r5B3"},
    {215, 100, 100, "V16U8r4B12"},
    {215, 101, 101, "V16U8r8B8"},
    {216, 100, 100, "U16U8N8r5B3"},
    {217, 1, 1, "U5U5U6"},
    {218, 1, 2, "V32Z8"},
    {219, 1, 1, "U8N8N8N8r4B4r5B3"},
    {220, 100, 100, "U16V16"},
    {221, 1, 1, "N16U32"},
    {222, 100, 101, "F16F16F16"},
    {223, 100, 100, "V8N8N8"},
    {224, 100, 100, "V16V16N8N8"},
    {225, 1, 3, "U16U8"},
    {229, 1, 1, "V32N8Z8"},
    {230, 1000, 1000, "U16U32U8N8"},
    {231, 1, 1, "A32"},
    {232, 600, 601, "U8U8U8"},
    {234, 1, 2, "A16"},
    {235, 1, 1, "V32U8r6B2"},
    {236, 1, 1, "B1N3N4"},
    {237, 600, 600, "r5B5U6"},
    {238, 1, 600, "B2U6"},
    {239, 1, 1, "U8r7B1"},
    {240, 800, 800, "U8U8r6B2"},
    {241, 800, 800, "U8U8B2r3B11"},
    {242, 600, 600, "U16U16U8r6B2"},
    {243, 600, 600, "U16U16U16U8r6B2"},
    {244, 600, 600, "N4r2B2N2N2N2N2"},
    {245, 600, 600, "N4N4N4r4N2N2N2r2U16U8"},
    {246, 600, 600, "r5B3U8"},
    {247, 600, 600, KNX_DATE_TIME "U16U16"},
    {248, 600, 600, "N8U8U8U8B8"},
    {249, 600, 600, "U16U16U8r5B3"},
    {250, 600, 600, "r4B1U3r4B1U3r6B2"},
    {251, 600, 601, "U8U8U8U8r12B4"},
    {252, 600, 601, "r4B1U3r4B1U3r4B1U3r4B1U3r4B4"},
    {253, 600, 600, "r4B1U3r4B1U3r4B1U3r5B3"},
    {254, 600, 601, "r4B1U3r4B1U3r4B1U3"},
    {255, 1, 1, "F32F32"},
    {256, 1, 1, KNX_DATE_TIME KNX_DATE_TIME},
    {257, 1200, 1202, "F32F32F32"},
    {265, 1, 1201, KNX_DATE_TIME "r7B1"},
    {266, 27, 80, KNX_DATE_TIME "F32"},
    {268, 1203, 1206, KNX_DATE_TIME "N8"},
    {269, 1200, 1200, KNX_DATE_TIME "V32U8r6B2"},
    {270, 1200, 1202, KNX_DATE_TIME "F32F32F32"},
    {271, 1200, 1200, "N3U5r2U6r2U6U4U4U8U6N2r1B7"},
    {272, 600, 600, "N8U16U16U8U8"},
    {273, 1, 7, "r4B4U16U8F16F16"},
    {274, 1, 1, "r4B4U16U8U8U8"},
    {275, 100, 101, "F16F16F16F16"},
    {276, 1200, 1200, "U8U8U8r3B5"},
    {277, 1200, 1200, "A96" KNX_REGISTERS_4},
    {278, 1200, 1200, "A96" KNX_REGISTERS_5},
    {279, 1200, 1200, "A96" KNX_REGISTERS_6},
    {280, 1200, 1200, "A96" KNX_REGISTERS_11},
    {281, 1200, 1200, KNX_DATE_TIME "A96" KNX_REGISTERS_4},
    {282, 1200, 1200, KNX_DATE_TIME "A96" KNX_REGISTERS_5},
    {283, 1200, 1200, KNX_DATE_TIME "A96" KNX_REGISTERS_6},
    {284, 1200, 1200, KNX_DATE_TIME "A96" KNX_REGISTERS_11},
    {285, 1, 1, "U8U8U8U8U8U8U8U8U8U8U8U8U8U8U8U8"},
    {287, 600, 600, "U16U16U8U8U8r3B5"},
    {288, 600, 601, "U16U8U8U8U8U8r2B6"},
};

std::string_view formulaOf(DptId id)
{
    for (const auto& layout : kLayouts) {
        if (layout.main == id.main && id.sub >= layout.firstSub && id.sub <= layout.lastSub) {
            return layout.formula;
        }
    }
    return {};
}

/// Neighbouring reserved bits and flags add up, as dptNotation() has them.
std::string joined(std::string_view formula)
{
    std::string out;
    char letter = 0;
    unsigned bits = 0;
    const auto flush = [&] {
        if (bits != 0u) {
            out += letter + std::to_string(bits);
        }
        bits = 0;
    };
    for (size_t i = 0; i < formula.size();) {
        const char next = formula[i++];
        unsigned width = 0;
        while (i < formula.size() && std::isdigit(static_cast<unsigned char>(formula[i])) != 0) {
            width = width * 10u + static_cast<unsigned>(formula[i++] - '0');
        }
        if (next != letter || (next != 'r' && next != 'B' && next != 'A')) {
            flush();
        }
        letter = next;
        bits += width;
    }
    flush();
    return out;
}

/// The bits of a formula.
unsigned width(std::string_view formula)
{
    unsigned total = 0;
    unsigned number = 0;
    for (const char c : formula) {
        if (std::isdigit(static_cast<unsigned char>(c)) != 0) {
            number = number * 10u + static_cast<unsigned>(c - '0');
        } else {
            total += number;
            number = 0;
        }
    }
    return total + number;
}

/// The C++ name of a type, from the standard's: without DPT_, _, /, - and
/// brackets, each part beginning with a capital. A name that would begin with a
/// digit has the number at its end instead.
std::string symbolOf(std::string_view name)
{
    std::string out;
    bool start = true;
    for (size_t i = std::string_view("DPT_").size(); i < name.size(); ++i) {
        const char c = name[i];
        if (c == '_' || c == '/' || c == '-' || c == '[') {
            start = true;
        } else if (c == ']') {
            continue;
        } else if (name.substr(i).starts_with("µ")) {
            out += 'U';
            ++i;  // two octets in UTF-8
            start = false;
        } else {
            out += start ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c;
            start = false;
        }
    }
    if (const auto at = out.find("Apparant"); at != std::string::npos) {
        out.replace(at, 8, "Apparent");  // as ETS spells it
    }
    if (const auto at = out.find("EnergyRegisters"); at != std::string::npos) {
        size_t digits = at;
        while (digits > 0 && std::isdigit(static_cast<unsigned char>(out[digits - 1u])) != 0) {
            --digits;
        }
        const std::string number = out.substr(digits, at - digits);
        out.erase(digits, at - digits);
        out += number;
    }
    return out == "Ipv6" ? "IPv6" : out;
}

unsigned failures = 0;
unsigned checked = 0;

void expectSame(const std::string& expected, const std::string& actual, DptId id, const char* what)
{
    if (expected != actual) {
        ++failures;
        std::printf("DPT %u.%03u %s: expected %s, is %s\n", id.main, id.sub, what, expected.c_str(), actual.c_str());
    }
}

template <typename Codec>
void checkLayout(DptId id, DptFormat format)
{
    if (id.isGeneral()) {
        return;
    }
    ++checked;
    if constexpr (requires(dpt_detail::Notation& out) { Codec::notation(out); }) {
        const std::string_view formula = formulaOf(id);
        expectSame(joined(formula), dptNotation<Codec>().data(), id, "layout");
        expectSame(std::to_string(width(formula)), std::to_string(format.bits()), id, "width");
    } else {
        // 24.001, 28.001 and 267.001: A[n], after a date and time in the last.
        expectSame(id.main == 267u ? "9" : "1", std::to_string(format.minOctets()), id, "fewest octets");
        TEST_ASSERT_TRUE(format.isVariable());
    }
}

} // namespace

void test_every_type_has_the_layout_of_the_standard(void)
{
    failures = 0;
    checked = 0;
#define KNX_DPT_CATALOG_ENTRY(symbol, mainNumber, subNumber, name, unit, ...) \
    checkLayout<__VA_ARGS__>(DptId(mainNumber, subNumber), dpt::symbol::format);
#include "knx/application/dpt_catalog.inc"
#undef KNX_DPT_CATALOG_ENTRY
    TEST_ASSERT_EQUAL_UINT32(0u, failures);
    TEST_ASSERT_EQUAL_UINT32(475u, checked);
}

void test_every_type_has_the_name_of_the_standard(void)
{
    failures = 0;
#define KNX_DPT_CATALOG_ENTRY(symbol, mainNumber, subNumber, name, unit, ...)            \
    if (!DptId(mainNumber, subNumber).isGeneral()) {                                     \
        expectSame(symbolOf(name), #symbol, DptId(mainNumber, subNumber), "name");       \
    }
#include "knx/application/dpt_catalog.inc"
#undef KNX_DPT_CATALOG_ENTRY
    TEST_ASSERT_EQUAL_UINT32(0u, failures);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_every_type_has_the_layout_of_the_standard);
    RUN_TEST(test_every_type_has_the_name_of_the_standard);
    return UNITY_END();
}
