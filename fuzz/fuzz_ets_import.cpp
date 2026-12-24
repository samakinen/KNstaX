// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

// The host tools' importers: ETS configuration blobs and KNXprog archives.

#include "fuzz_support.hpp"

#include "knx/ets/ets_config_loader.hpp"
#include "knx/ets/knxprog_importer.hpp"

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    static const knx::fuzz::Platform quiet;  // turns logging off
    const std::span<const uint8_t> buffer(data, size);
    using Loader = knx::ets::EtsConfigLoader;
    for (const auto level : {Loader::ValidationLevel::NoValidation, Loader::ValidationLevel::Full}) {
        Loader loader;
        (void)loader.loadWithDiagnostics(buffer, level);
        if (loader.loadFromBuffer(buffer, level).isOk()) {
            std::vector<uint8_t> out(size + 1024u);
            uint32_t written = 0;
            (void)loader.saveToBuffer(out, written);
        }
    }
    Loader loader;
    knx::ets::KnxprogImporter importer;
    (void)importer.importFromBuffer(buffer, loader);
    const std::string_view text(reinterpret_cast<const char*>(data), size);
    (void)importer.parseManifest(size ? text : std::string_view{});
    return 0;
}
