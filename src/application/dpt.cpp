// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file dpt.cpp
 * @brief What the datapoint codecs share, and the run-time catalogue.
 */

#include "knx/application/dpt.hpp"
#include <algorithm>

namespace knx {
namespace application {

namespace dpt_detail {

void putBits(uint8_t* data, unsigned position, unsigned width, uint32_t value)
{
    // Octet by octet, least significant bits first.
    for (unsigned end = position + width; end > position;) {
        const unsigned shift = 7u - (end - 1u) % 8u;
        const unsigned count = std::min(8u - shift, end - position);
        const unsigned mask = ((1u << count) - 1u) << shift;
        uint8_t& target = data[(end - 1u) / 8u];
        target = static_cast<uint8_t>((target & ~mask) | ((value << shift) & mask));
        value >>= count;
        end -= count;
    }
}

uint32_t getBits(const uint8_t* data, unsigned position, unsigned width)
{
    uint32_t value = 0;
    for (const unsigned end = position + width; position < end;) {
        const unsigned count = std::min(8u - position % 8u, end - position);
        const unsigned shift = 8u - position % 8u - count;
        value = (value << count) | ((data[position / 8u] >> shift) & ((1u << count) - 1u));
        position += count;
    }
    return value;
}

util::Result<size_t> storeWord(uint32_t word, std::span<uint8_t> data, unsigned octets)
{
    if (data.size() < octets) {
        return util::ErrorCode::BufferTooSmall;
    }
    for (unsigned i = octets; i-- > 0u; word >>= 8) {
        data[i] = static_cast<uint8_t>(word);
    }
    return size_t{octets};
}

bool loadWord(std::span<const uint8_t> data, unsigned octets, uint32_t& word)
{
    word = 0;
    if (data.size() != octets) {
        return false;
    }
    for (const uint8_t octet : data) {
        word = (word << 8) | octet;
    }
    return true;
}

void putText(uint8_t* data, unsigned octets, std::string_view text)
{
    for (unsigned i = 0; i < octets; ++i) {
        data[i] = i < text.size() ? static_cast<uint8_t>(text[i]) : 0u;
    }
}

unsigned textLength(const uint8_t* data, unsigned octets)
{
    unsigned length = 0;
    while (length < octets && data[length] != 0u) {
        ++length;
    }
    return length;
}

size_t utf8Length(std::string_view text, size_t octets)
{
    size_t length = std::min(text.size(), octets);
    // Without its end a character is dropped, and in malformed text what is
    // then the last one may be incomplete as well.
    for (size_t back = 1; back <= 4u && back <= length;) {
        const auto lead = static_cast<uint8_t>(text[length - back]);
        if ((lead & 0xC0u) == 0x80u) {
            ++back;
            continue;
        }
        const size_t needed = lead < 0xC0u || lead >= 0xF8u ? 1u : lead < 0xE0u ? 2u : lead < 0xF0u ? 3u : 4u;
        if (needed <= back) {
            break;
        }
        length -= back;
        back = 1;
    }
    return length;
}

#if KNX_FEATURE_DPT_FLOAT
bool float16Bits(float value, uint32_t& bits)
{
    const auto encoded = float16Encoded(value);
    bits = encoded.value_or(0u);
    return encoded.has_value();
}

float float16Value(uint32_t bits)
{
    return float16Decoded(bits);
}
#endif  // KNX_FEATURE_DPT_FLOAT

} // namespace dpt_detail

namespace value {

StatusCommand StatusCommand::of(const StatusGen& status)
{
    StatusCommand z;
    (void)StatusGen::Layout::encode(status, std::span(&z.octet, 1));  // flags have no value that is refused
    return z;
}

StatusGen StatusCommand::status() const
{
    StatusGen status;
    (void)StatusGen::Layout::decode(std::span(&octet, 1), status);
    return status;
}

bool DateTime::normalise()
{
    if (noWorkingDay) {
        workingDay = false;
    }
    if (noYear) {
        year = 1900;
    }
    if (noDate) {
        month = 0;
        day = 0;
    } else if (month < 1u || month > 12u || day < 1u) {
        return false;
    }
    if (noDayOfWeek) {
        dayOfWeek = DayOfWeek::Any;
    }
    if (noTime) {
        hour = 0;
        minute = 0;
        second = 0;
    }
    // 24:00:00 is the end of the day; no other time has the hour 24 (Note 11).
    return minute <= 59u && second <= 59u && (hour <= 23u || (hour == 24u && minute == 0u && second == 0u));
}

} // namespace value

#if KNX_FEATURE_DPT_CATALOGUE
namespace {
#define KNX_DPT_CATALOG_ENTRY(symbol, mainNumber, subNumber, name, unit, ...) \
    {dpt::symbol::descriptor, name, unit},
constexpr DptInfo kCatalogue[] = {
#include "knx/application/dpt_catalog.inc"
};
#undef KNX_DPT_CATALOG_ENTRY
} // namespace

std::span<const DptInfo> dptCatalogue()
{
    return kCatalogue;
}

const DptInfo* lookupDptInfo(DptId id)
{
    const DptInfo* general = nullptr;
    for (const auto& info : kCatalogue) {
        if (info.dpt.id == id) {
            return &info;
        }
        if (info.dpt.id == DptId{id.main}) {
            general = &info;
        }
    }
    return general;
}
#endif  // KNX_FEATURE_DPT_CATALOGUE

} // namespace application
} // namespace knx
