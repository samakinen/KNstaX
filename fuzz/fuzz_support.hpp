// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file fuzz_support.hpp
 * @brief What the fuzz targets share: reading the input, checks, a fake clock
 */

#pragma once

#include "knx/platform/cooperative_platform.hpp"
#include "knx/util/log.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <span>
#include <vector>

/// An invariant of the code under test. Not assert(): it must hold in every build type.
#define FUZZ_CHECK(condition)                                                                 \
    do {                                                                                      \
        if (!(condition)) {                                                                   \
            std::fprintf(stderr, "%s:%d: FUZZ_CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
            std::abort();                                                                     \
        }                                                                                     \
    } while (0)

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size);

namespace knx::fuzz {

/// Reads the fuzzer's octets front to back; past the end everything is zero or empty.
class Input {
public:
    Input(const uint8_t* data, size_t size) : _rest(data, size) {}

    bool empty() const { return _rest.empty(); }

    uint8_t u8()
    {
        if (_rest.empty()) return 0;
        const uint8_t value = _rest.front();
        _rest = _rest.subspan(1);
        return value;
    }

    uint16_t u16()
    {
        const uint8_t high = u8();
        return static_cast<uint16_t>((high << 8) | u8());
    }

    /// Up to @p count octets, in an allocation of exactly their size, so that
    /// AddressSanitizer sees a read past the end of the message.
    std::vector<uint8_t> bytes(size_t count)
    {
        const auto part = _rest.first(std::min(count, _rest.size()));
        _rest = _rest.subspan(part.size());
        return std::vector<uint8_t>(part.begin(), part.end());
    }

    /// One message: a length octet and that many octets.
    std::vector<uint8_t> message()
    {
        const size_t length = u8();
        return bytes(length);
    }

    std::vector<uint8_t> rest() { return bytes(_rest.size()); }

private:
    std::span<const uint8_t> _rest;
};

/// Thrown where the device resets: nothing after it runs, as on hardware. The
/// target destroys the device.
struct Restart {};

/// One thread and a clock that moves only when told to, so that a run is
/// repeatable and a timeout costs nothing.
class Platform {
public:
    Platform()
    {
        log::setLevel(log::Level::Error);
        log::setSink([](log::Level, const char*, const char*, va_list) {});
    }

    Platform(const Platform&) = delete;
    Platform& operator=(const Platform&) = delete;

    /// What the code under test is given.
    platform::CooperativePlatform& stack() { return _platform; }

    void advanceMs(uint32_t ms) { _nowMs += ms; }
    uint32_t nowMs() const { return static_cast<uint32_t>(_nowMs); }

private:
    static platform::CooperativeHooks hooks(Platform* self)
    {
        platform::CooperativeHooks hooks{};
        hooks.context = self;
        hooks.millis = [](void* c) { return static_cast<Platform*>(c)->nowMs(); };
        hooks.micros = [](void* c) { return static_cast<Platform*>(c)->_nowMs * 1000u; };
        hooks.idle = [](void* c) { ++static_cast<Platform*>(c)->_nowMs; };
        hooks.serialNumber = [](void*) -> uint32_t { return 0x12345678u; };
        hooks.restart = [](void*) { throw Restart{}; };
        hooks.randomBytes = [](void* c, uint8_t* out, size_t length) {
            for (size_t i = 0; i < length; ++i) out[i] = static_cast<Platform*>(c)->_random++;
        };
        return hooks;
    }

    uint64_t _nowMs{1000};
    uint8_t _random{0x40};
    platform::CooperativePlatform _platform{hooks(this)};
};

} // namespace knx::fuzz
