// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

// FlashLog on a flash region with any contents: worn, torn or overwritten.

#include "fuzz_support.hpp"

#include "knx/objects/flash_hal_virtual.hpp"
#include "knx/objects/flash_log.hpp"

#include <map>

namespace {

constexpr uint32_t kPage = 128;
constexpr uint32_t kPages = 4;
constexpr uint32_t kBank = kPage * kPages / 2;

uint16_t crc16(std::span<const uint8_t> data, uint16_t crc = 0xFFFFu)
{
    for (const uint8_t octet : data) {
        crc = static_cast<uint16_t>(crc ^ (octet << 8));
        for (int bit = 0; bit < 8; ++bit) {
            crc = static_cast<uint16_t>((crc & 0x8000u) ? ((crc << 1) ^ 0x1021u) : (crc << 1));
        }
    }
    return crc;
}

void put16(std::vector<uint8_t>& out, uint16_t v)
{
    out.push_back(static_cast<uint8_t>(v));
    out.push_back(static_cast<uint8_t>(v >> 8));
}

/// One bank from the input: a right header if asked for, then records that are
/// raw octets or have right checks (flash_log.hpp describes the layout).
std::vector<uint8_t> bank(knx::fuzz::Input& in, uint32_t unit)
{
    std::vector<uint8_t> out;
    const auto pad = [&] { while (out.size() % unit != 0u) out.push_back(0xFFu); };
    const uint8_t kind = in.u8();
    if (kind & 1u) {
        out = {0x4B, 0x4C, 0x4F, 0x47, in.u8(), 0, 0, 0, 1, 0};
        put16(out, crc16(out));
        pad();
    }
    for (uint8_t left = static_cast<uint8_t>((kind >> 1) & 0x0Fu); left > 0 && !in.empty(); --left) {
        const uint8_t how = in.u8();
        if (how & 1u) {
            const auto raw = in.message();
            out.insert(out.end(), raw.begin(), raw.end());
        } else {
            const uint16_t id = in.u8();
            const auto body = (how & 2u) ? std::vector<uint8_t>{} : in.message();
            const auto length = static_cast<uint16_t>(body.size() | ((how & 2u) ? 0x8000u : 0u));
            std::vector<uint8_t> record;
            put16(record, id);
            put16(record, length);
            const uint16_t crc = crc16(body, crc16(record));
            put16(record, static_cast<uint16_t>(~(id ^ length ^ 0x5AA5u)));
            put16(record, crc);
            record.insert(record.end(), body.begin(), body.end());
            out.insert(out.end(), record.begin(), record.end());
        }
        pad();
    }
    out.resize(kBank, 0xFFu);
    return out;
}

} // namespace

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    using namespace knx::objects;
    knx::fuzz::Input in(data, size);
    const uint32_t unit = 1u << (in.u8() % 6u);
    FlashHalVirtual flash({0x1000u, kPage, kPages, unit});
    for (uint32_t b = 0; b < 2; ++b) {
        const auto contents = bank(in, unit);
        std::copy(contents.begin(), contents.end(), flash.memory().begin() + b * kBank);
    }

    FlashLog log(flash.hal());
    FUZZ_CHECK(log.mount().isOk());
    // What the log says it holds, it holds, through saves, compactions and remounts.
    std::map<uint16_t, std::vector<uint8_t>> expected;
    std::vector<uint16_t> ids;
    FUZZ_CHECK(log.listIds(ids).isOk());
    for (const uint16_t id : ids) {
        FUZZ_CHECK(log.load(id, expected[id]).isOk());
    }
    for (int step = 0; step < 64 && !in.empty(); ++step) {
        const uint8_t op = in.u8();
        const uint16_t id = static_cast<uint16_t>((op >> 3) & 0x0Fu);
        switch (op & 7u) {
            case 0:
            case 1:
            case 2: {
                const auto value = in.message();
                const auto saved = log.save(id, value);
                if (saved.isOk()) {
                    expected[id] = value;
                } else {  // refused; the flash itself never fails here
                    FUZZ_CHECK(saved.error() != knx::util::ErrorCode::StorageError);
                }
                break;
            }
            case 3: {
                const auto erased = log.erase(id);
                if (erased.isOk()) {
                    expected.erase(id);
                } else {
                    FUZZ_CHECK(erased.error() != knx::util::ErrorCode::StorageError);
                }
                break;
            }
            case 4:
            case 5:
                FUZZ_CHECK(log.service().isOk());
                break;
            case 6:
                FUZZ_CHECK(log.mount().isOk());
                break;
            default:
                FUZZ_CHECK(log.eraseAll().isOk());
                expected.clear();
                break;
        }
    }
    FUZZ_CHECK(log.mount().isOk());
    for (const auto& [id, value] : expected) {
        std::vector<uint8_t> stored;
        FUZZ_CHECK(log.load(id, stored).isOk());
        FUZZ_CHECK(stored == value);
    }
    ids.clear();
    FUZZ_CHECK(log.listIds(ids).isOk());
    FUZZ_CHECK(ids.size() == expected.size());
    return 0;
}
