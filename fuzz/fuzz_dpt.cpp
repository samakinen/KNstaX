// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

// Group object values: every datapoint type's codec on any payload (03/07/02).

#include "fuzz_support.hpp"

#include "knx/application/dpt.hpp"

#include <array>

namespace {

using namespace knx::application;

/// What a codec makes of any octets it encodes again, within its width, and reads back.
template <typename Codec>
void check(std::span<const uint8_t> payload)
{
    typename Codec::Value value{};
    if (Codec::decode(payload, value).isError()) return;
    std::array<uint8_t, 256> buffer{};
    const auto encoded = Codec::encode(value, buffer);
    if (encoded.isError()) return;
    FUZZ_CHECK(encoded.value() >= Codec::kFormat.minOctets() && encoded.value() <= Codec::kFormat.octets());
    FUZZ_CHECK(Codec::decode(std::span<const uint8_t>(buffer).first(encoded.value()), value).isOk());
    // A buffer that is one octet short is refused, not overrun.
    std::vector<uint8_t> small(encoded.value() - 1u);
    FUZZ_CHECK(Codec::encode(value, small).isError());
}

using Check = void (*)(std::span<const uint8_t>);

/// nullptr for a codec that is configured out of this build.
template <typename Codec>
constexpr Check checkOf()
{
    if constexpr (dptCodecEnabled<Codec>) {
        return &check<Codec>;
    } else {
        return nullptr;
    }
}

constexpr Check kChecks[] = {
#define KNX_DPT_CATALOG_ENTRY(symbol, mainNumber, subNumber, name, unit, ...) checkOf<__VA_ARGS__>(),
#include "knx/application/dpt_catalog.inc"
#undef KNX_DPT_CATALOG_ENTRY
};

} // namespace

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    knx::fuzz::Input input(data, size);
    if (const Check run = kChecks[input.u16() % std::size(kChecks)]; run != nullptr) {
        run(input.rest());
    }
    return 0;
}
