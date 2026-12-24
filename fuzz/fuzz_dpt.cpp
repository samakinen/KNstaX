// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

// Group object values: every datapoint type's codec on any payload (03/07/02).

#include "fuzz_support.hpp"

#include "knx/application/dpt.hpp"

#include <array>

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    using namespace knx::application;
    knx::fuzz::Input input(data, size);
    DptId id{};
    id.main = static_cast<DptMainType>(input.u16());
    id.sub = input.u16();
    const std::vector<uint8_t> payload = input.rest();

    const auto value = decodeDptValue(id, payload);
    if (value.isError()) return 0;
    std::array<uint8_t, 32> buffer{};
    const auto encoded = encodeDptValue(id, value.value(), buffer);
    if (encoded.isError()) return 0;
    FUZZ_CHECK(encoded.value() <= buffer.size());
    FUZZ_CHECK(decodeDptValue(id, std::span<const uint8_t>(buffer).first(encoded.value())).isOk());
    return 0;
}
