// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/// Storage of the product's own. A map stands in for a chip the stack does not
/// know, say battery-backed RAM: it outlives the product object, as the chip
/// outlives a restart.

#pragma once

#include "knx/objects/object_persistence.hpp"

#include <algorithm>
#include <map>
#include <memory>
#include <string>
#include <vector>

class RamStorage final : public knx::objects::ObjectPersistence {
public:
    using Result = knx::util::Result<void>;

    /// What knx::objects::setPersistenceFactory() takes.
    static std::unique_ptr<knx::objects::ObjectPersistence> create() { return std::make_unique<RamStorage>(); }

    /// The chip.
    static std::map<std::string, std::vector<uint8_t>>& memory()
    {
        static std::map<std::string, std::vector<uint8_t>> contents;
        return contents;
    }

    Result init(const std::string& nameSpace) override
    {
        _prefix = nameSpace + "/";
        return Result::ok();
    }
    void close() override {}

    Result save(const std::string& key, std::span<const uint8_t> data) override
    {
        memory()[_prefix + key].assign(data.begin(), data.end());
        return Result::ok();
    }
    Result load(const std::string& key, std::vector<uint8_t>& data) override
    {
        const auto record = memory().find(_prefix + key);
        if (record == memory().end()) {
            return knx::util::ErrorCode::NotFound;
        }
        data = record->second;
        return Result::ok();
    }
    knx::util::Result<bool> exists(const std::string& key) override { return memory().contains(_prefix + key); }
    Result erase(const std::string& key) override
    {
        memory().erase(_prefix + key);
        return Result::ok();
    }
    Result eraseAll() override
    {
        std::erase_if(memory(), [this](const auto& record) { return record.first.starts_with(_prefix); });
        return Result::ok();
    }

    Result saveById(uint16_t id, std::span<const uint8_t> data) override { return save(name(id), data); }
    Result loadById(uint16_t id, std::vector<uint8_t>& data) override { return load(name(id), data); }
    knx::util::Result<bool> existsById(uint16_t id) override { return exists(name(id)); }
    Result eraseById(uint16_t id) override { return erase(name(id)); }

    /// Optional: with it, a save writes only the records that changed.
    knx::util::Result<bool> matchesById(uint16_t id, std::span<const uint8_t> data) override
    {
        const auto record = memory().find(_prefix + name(id));
        return record != memory().end() && std::ranges::equal(record->second, data);
    }
    /// Optional: tells a new device from one with state of an unknown version.
    knx::util::Result<bool> isEmpty() override
    {
        return std::ranges::none_of(memory(), [this](const auto& record) { return record.first.starts_with(_prefix); });
    }

private:
    static std::string name(uint16_t id) { return "#" + std::to_string(id); }
    std::string _prefix;
};
