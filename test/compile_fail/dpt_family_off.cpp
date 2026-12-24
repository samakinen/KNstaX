// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file dpt_family_off.cpp
 * @brief Must not compile: a port of a datapoint type that is configured out
 *
 * The test that builds this passes when the compiler names the setting to turn
 * on. Do not write that name here: the compiler may quote this file.
 */

#include "knx/product/endpoint_semantics.hpp"

enum class Port : uint16_t { Room };

constexpr auto kBits =
    knx::product::endpoint::semantics::TemperatureState<Port::Room, "room">::dpt.format.bits();
