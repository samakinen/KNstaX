// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/// A datapoint type the standard does not have: a mode and a counter in one
/// value, 40 bits on the bus.

#pragma once

#include "knx/application/dpt.hpp"

#include <cstdint>
#include <span>

struct PumpStatus {
    uint8_t mode{0};
    uint32_t litres{0};
    bool operator==(const PumpStatus&) const = default;
};

struct PumpStatusCodec {
    using Value = PumpStatus;
    static constexpr knx::application::DptFormat kFormat{40};

    static knx::util::Result<size_t> encode(const Value& value, std::span<uint8_t> data)
    {
        if (data.size() < 5) {
            return knx::util::ErrorCode::BufferTooSmall;
        }
        data[0] = value.mode;
        for (size_t i = 0; i < 4; ++i) {
            data[1 + i] = static_cast<uint8_t>(value.litres >> (24 - 8 * i));
        }
        return size_t{5};
    }

    static knx::util::Result<void> decode(std::span<const uint8_t> data, Value& value)
    {
        if (data.size() != 5) {
            return knx::util::ErrorCode::DecodeFailed;
        }
        value.mode = data[0];
        value.litres = 0;
        for (size_t i = 0; i < 4; ++i) {
            value.litres = (value.litres << 8) | data[1 + i];
        }
        return knx::util::Result<void>::ok();
    }
};

/// Main and sub numbers from 60 000 are the manufacturer's.
using PumpStatusDpt = knx::application::DptType<PumpStatusCodec, 60001, 1>;
