// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

#pragma once

#include <cctype>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "knx/util/result.hpp"

namespace knx {
namespace util {

inline int hexNibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

// Parses hex into bytes. Ignores whitespace.
inline Result<size_t> parseHex(std::string_view hex, std::span<uint8_t> out) {
    if (hex.empty()) {
        return util::Result<size_t>(util::ErrorCode::InvalidParameter);
    }

    size_t written = 0;
    int high = -1;
    for (char c : hex) {
        if (std::isspace(static_cast<unsigned char>(c))) continue;
        const int n = hexNibble(c);
        if (n < 0) return util::Result<size_t>(util::ErrorCode::DecodeFailed);
        if (high < 0) {
            high = n;
        } else {
            if (written >= out.size()) return util::Result<size_t>(util::ErrorCode::BufferTooSmall);
            out[written++] = static_cast<uint8_t>((high << 4) | n);
            high = -1;
        }
    }

    if (high >= 0) {
        return util::Result<size_t>(util::ErrorCode::InvalidFrameSize);
    }
    return util::Result<size_t>(written);
}

inline std::string toHex(std::span<const uint8_t> data) {
    static const char* digits = "0123456789abcdef";
    std::string s;
    s.reserve(data.size() * 2);
    for (size_t i = 0; i < data.size(); ++i) {
        const uint8_t b = data[i];
        s.push_back(digits[(b >> 4) & 0x0F]);
        s.push_back(digits[b & 0x0F]);
    }
    return s;
}

/**
 * Octets as text for a log line, "[01 AB FF]", held in the object itself.
 *
 * For diagnostics only, and so it never touches the heap: a warning on a
 * corrupt frame runs on a device whose heap is locked (KNX_HEAP_POLICY
 * init_only), where an allocation would abort. Beyond kMaxBytes octets the
 * text ends with the number left out, "[01 02 ... 20 +231]"; a standard TP1
 * frame (at most 23 octets) always fits whole.
 */
class HexText {
public:
    static constexpr size_t kMaxBytes = 32u;

    explicit HexText(std::span<const uint8_t> data) noexcept {
        static constexpr char digits[] = "0123456789ABCDEF";
        const size_t shown = data.size() < kMaxBytes ? data.size() : kMaxBytes;
        size_t pos = 0u;
        _text[pos++] = '[';
        for (size_t index = 0; index < shown; ++index) {
            if (index != 0u) {
                _text[pos++] = ' ';
            }
            const uint8_t value = data[index];
            _text[pos++] = digits[(value >> 4) & 0x0Fu];
            _text[pos++] = digits[value & 0x0Fu];
        }
        if (shown < data.size()) {
            _text[pos++] = ' ';
            _text[pos++] = '+';
            char reversed[kCountDigits];
            size_t count = 0u;
            for (size_t rest = data.size() - shown; rest != 0u; rest /= 10u) {
                reversed[count++] = static_cast<char>('0' + (rest % 10u));
            }
            while (count != 0u) {
                _text[pos++] = reversed[--count];
            }
        }
        _text[pos++] = ']';
        _text[pos] = '\0';
        _length = pos;
    }

    const char* c_str() const noexcept { return _text; }
    std::string_view view() const noexcept { return {_text, _length}; }

private:
    // Decimal digits of the largest size_t (20 for 64 bits).
    static constexpr size_t kCountDigits = 20u;
    // "[" + kMaxBytes octets "XX" with separators + " +" + count + "]" + NUL.
    static constexpr size_t kCapacity = 1u + (kMaxBytes * 3u - 1u) + 2u + kCountDigits + 1u + 1u;

    char _text[kCapacity];
    size_t _length = 0u;
};

/// The octets as "[01 AB FF]" for a log line; see HexText. No heap.
inline HexText formatHexBytes(std::span<const uint8_t> data) noexcept {
    return HexText(data);
}

} // namespace util
} // namespace knx
