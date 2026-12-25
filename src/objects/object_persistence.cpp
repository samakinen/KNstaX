// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file object_persistence.cpp
 * @brief Object persistence implementation
 */

#include "knx/objects/object_persistence.hpp"
#include "knx/util/log.hpp"
#include "knx/util/result.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>

#if defined(ESP_PLATFORM)
#include <cstdlib>
#include <memory>
#include "esp_err.h"
#include "nvs_flash.h"
#include "nvs.h"
#elif !defined(KNX_PLATFORM_BAREMETAL)
#include <fstream>
#include <filesystem>
#include <map>
#include <cstdlib>
#include <string>
#include <unistd.h>
#endif

static const char* TAG = "KNX.Persistence";

namespace knx {
namespace objects {

#if !defined(ESP_PLATFORM) && !defined(KNX_PLATFORM_BAREMETAL)
namespace {

/// Default root when KNX_NVS_ROOT is unset. A pure function of the PID, so the
/// exit handler below can re-derive it without touching any static state.
std::string autoRootDir()
{
    return "/tmp/knx_nvs/p" + std::to_string(static_cast<long>(::getpid()));
}

/// Resolved once per process: wipes anything a recycled PID left behind and
/// arranges for the directory not to outlive the run.
const std::string& resolvedRootDir()
{
    static const std::string root = []() {
        if (const char* override_root = std::getenv("KNX_NVS_ROOT")) {
            if (override_root[0] != '\0') {
                // Caller-pinned location: leave its lifetime to the caller.
                return std::string(override_root);
            }
        }
        std::error_code ec;
        std::filesystem::remove_all(autoRootDir(), ec);
        std::atexit([]() {
            std::error_code cleanupEc;
            std::filesystem::remove_all(autoRootDir(), cleanupEc);
        });
        return autoRootDir();
    }();
    return root;
}

} // namespace
#endif

std::string persistenceRootDir()
{
#if defined(ESP_PLATFORM)
    // NVS-backed; no filesystem root involved.
    return std::string();
#elif !defined(KNX_PLATFORM_BAREMETAL)
    // Per-process by default. Host test binaries share namespace names (several
    // use "knx_objects") and wipe the namespace on startup, so a single shared
    // root means concurrently running tests delete each other's state.
    return resolvedRootDir();
#else
    // No filesystem; the product supplies its own persistence.
    return std::string();
#endif
}

std::string persistenceNamespaceDir(const std::string& namespace_name)
{
    const std::string root = persistenceRootDir();
    if (root.empty()) {
        return namespace_name;
    }
    return root + "/" + namespace_name;
}

namespace {

constexpr std::array<char, 6> makeCompactKey(uint16_t keyId)
{
    std::array<char, 6> key{};
    std::snprintf(key.data(), key.size(), "d%04X", static_cast<unsigned>(keyId));
    return key;
}

} // namespace

#if defined(ESP_PLATFORM)
/**
 * @brief ESP32 NVS-based persistence implementation
 */
class NvsPersistence : public ObjectPersistence {
public:
    NvsPersistence() : _handle(0), _initialized(false) {}
    
    ~NvsPersistence() override {
        close();
    }
    
    util::Result<void> init(const std::string& namespace_name) override {
        if (_initialized) {
            return util::Result<void>::ok();
        }
        
        // NVS belongs to the application, which initialises it first and alone
        // decides whether an unreadable partition may be erased: it holds Wi-Fi
        // credentials and the application's own settings as well as this
        // stack's state. Calling init again here is harmless when that has
        // happened; when it fails, the error goes back rather than an erase.
        esp_err_t err = nvs_flash_init();
        if (err != ESP_OK) {
            KNX_LOGE(TAG, "NVS not usable (%s); the application must initialise or repair it",
                     esp_err_to_name(err));
            return util::Result<void>::err(util::ErrorCode::OperationFailed);
        }
        
        // Open NVS handle
        err = nvs_open(namespace_name.c_str(), NVS_READWRITE, &_handle);
        if (err != ESP_OK) {
            KNX_LOGE(TAG, "Failed to open NVS namespace '%s': %s (%d)",
                     namespace_name.c_str(), esp_err_to_name(err), err);
            return util::Result<void>::err(util::ErrorCode::OperationFailed);
        }
        
        _namespace = namespace_name;
        _initialized = true;
        
        KNX_LOGD(TAG, "NVS persistence initialized (namespace: %s)", namespace_name.c_str());
        return util::Result<void>::ok();
    }
    
    void close() override {
        if (_initialized && _handle != 0) {
            nvs_close(_handle);
            _handle = 0;
            _initialized = false;
        }
    }
    
    util::Result<void> save(const std::string& key, std::span<const uint8_t> data) override {
        if (!_initialized) {
            return util::ErrorCode::NotInitialized;
        }

        static constexpr uint8_t kEmptyBlobByte = 0;
        const void* blobData = data.empty() ? static_cast<const void*>(&kEmptyBlobByte)
                                            : static_cast<const void*>(data.data());
        esp_err_t err = nvs_set_blob(_handle, key.c_str(), blobData, data.size());
        if (err != ESP_OK) {
            KNX_LOGE(TAG, "Failed to save key '%s': %d", key.c_str(), err);
            return (err == ESP_ERR_NVS_NOT_ENOUGH_SPACE) ? 
                   util::ErrorCode::StorageFull : util::ErrorCode::StorageError;
        }
        
        // Commit to flash
        err = nvs_commit(_handle);
        if (err != ESP_OK) {
            KNX_LOGE(TAG, "Failed to commit key '%s': %d", key.c_str(), err);
            return util::ErrorCode::StorageError;
        }
        
        KNX_LOGD(TAG, "Saved key '%s' (%zu bytes)", key.c_str(), data.size());
        return util::Result<void>::ok();
    }

    util::Result<void> saveById(uint16_t keyId, std::span<const uint8_t> data) override {
        const auto key = makeCompactKey(keyId);
        if (!_initialized) {
            return util::ErrorCode::NotInitialized;
        }

        static constexpr uint8_t kEmptyBlobByte = 0;
        const void* blobData = data.empty() ? static_cast<const void*>(&kEmptyBlobByte)
                                            : static_cast<const void*>(data.data());
        esp_err_t err = nvs_set_blob(_handle, key.data(), blobData, data.size());
        if (err != ESP_OK) {
            KNX_LOGE(TAG, "Failed to save id '%s': %d", key.data(), err);
            return (err == ESP_ERR_NVS_NOT_ENOUGH_SPACE) ?
                   util::ErrorCode::StorageFull : util::ErrorCode::StorageError;
        }

        err = nvs_commit(_handle);
        if (err != ESP_OK) {
            KNX_LOGE(TAG, "Failed to commit id '%s': %d", key.data(), err);
            return util::ErrorCode::StorageError;
        }

        KNX_LOGD(TAG, "Saved id '%s' (%zu bytes)", key.data(), data.size());
        return util::Result<void>::ok();
    }
    
    util::Result<void> load(const std::string& key, std::vector<uint8_t>& data) override {
        if (!_initialized) {
            return util::ErrorCode::NotInitialized;
        }
        
        // Get blob size
        size_t required_size = 0;
        esp_err_t err = nvs_get_blob(_handle, key.c_str(), nullptr, &required_size);
        if (err == ESP_ERR_NVS_NOT_FOUND) {
            return util::ErrorCode::NotFound;
        }
        if (err != ESP_OK) {
            KNX_LOGE(TAG, "Failed to get size for key '%s': %d", key.c_str(), err);
            return util::ErrorCode::StorageError;
        }
        
        // Read blob
        data.resize(required_size);
        err = nvs_get_blob(_handle, key.c_str(), data.data(), &required_size);
        if (err != ESP_OK) {
            KNX_LOGE(TAG, "Failed to load key '%s': %d", key.c_str(), err);
            return util::ErrorCode::StorageError;
        }
        
        KNX_LOGD(TAG, "Loaded key '%s' (%zu bytes)", key.c_str(), data.size());
        return util::Result<void>::ok();
    }

    util::Result<void> loadById(uint16_t keyId, std::vector<uint8_t>& data) override {
        const auto key = makeCompactKey(keyId);
        if (!_initialized) {
            return util::ErrorCode::NotInitialized;
        }

        size_t required_size = 0;
        esp_err_t err = nvs_get_blob(_handle, key.data(), nullptr, &required_size);
        if (err == ESP_ERR_NVS_NOT_FOUND) {
            return util::ErrorCode::NotFound;
        }
        if (err != ESP_OK) {
            KNX_LOGE(TAG, "Failed to get size for id '%s': %d", key.data(), err);
            return util::ErrorCode::StorageError;
        }

        data.resize(required_size);
        err = nvs_get_blob(_handle, key.data(), data.data(), &required_size);
        if (err != ESP_OK) {
            KNX_LOGE(TAG, "Failed to load id '%s': %d", key.data(), err);
            return util::ErrorCode::StorageError;
        }

        KNX_LOGD(TAG, "Loaded id '%s' (%zu bytes)", key.data(), data.size());
        return util::Result<void>::ok();
    }
    
    util::Result<bool> exists(const std::string& key) override {
        if (!_initialized) {
            return util::Result<bool>(util::ErrorCode::NotInitialized);
        }
        
        size_t required_size = 0;
        esp_err_t err = nvs_get_blob(_handle, key.c_str(), nullptr, &required_size);
        return util::Result<bool>(err == ESP_OK);
    }

    util::Result<bool> existsById(uint16_t keyId) override {
        const auto key = makeCompactKey(keyId);
        if (!_initialized) {
            return util::Result<bool>(util::ErrorCode::NotInitialized);
        }

        size_t required_size = 0;
        esp_err_t err = nvs_get_blob(_handle, key.data(), nullptr, &required_size);
        return util::Result<bool>(err == ESP_OK);
    }
    
    util::Result<bool> matchesById(uint16_t keyId, std::span<const uint8_t> data) override {
        const auto key = makeCompactKey(keyId);
        if (!_initialized) {
            return util::ErrorCode::NotInitialized;
        }

        size_t storedSize = 0;
        esp_err_t err = nvs_get_blob(_handle, key.data(), nullptr, &storedSize);
        if (err == ESP_ERR_NVS_NOT_FOUND) {
            return false;
        }
        if (err != ESP_OK) {
            return util::ErrorCode::StorageError;
        }
        if (storedSize != data.size()) {
            return false;
        }
        if (storedSize == 0u) {
            return true;
        }
        // NVS reads a blob only as a whole. malloc() as NVS itself uses for
        // every operation: the heap policy governs operator new.
        const std::unique_ptr<uint8_t, decltype(&std::free)> stored(
            static_cast<uint8_t*>(std::malloc(storedSize)), &std::free);
        if (!stored) {
            return util::ErrorCode::ResourceUnavailable;
        }
        err = nvs_get_blob(_handle, key.data(), stored.get(), &storedSize);
        if (err != ESP_OK) {
            return util::ErrorCode::StorageError;
        }
        return std::memcmp(stored.get(), data.data(), storedSize) == 0;
    }

    util::Result<void> erase(const std::string& key) override {
        if (!_initialized) {
            return util::ErrorCode::NotInitialized;
        }
        
        esp_err_t err = nvs_erase_key(_handle, key.c_str());
        if (err == ESP_ERR_NVS_NOT_FOUND) {
            return util::ErrorCode::NotFound;
        }
        if (err != ESP_OK) {
            KNX_LOGE(TAG, "Failed to erase key '%s': %d", key.c_str(), err);
            return util::ErrorCode::StorageError;
        }
        
        nvs_commit(_handle);
        KNX_LOGD(TAG, "Erased key '%s'", key.c_str());
        return util::Result<void>::ok();
    }

    util::Result<void> eraseById(uint16_t keyId) override {
        const auto key = makeCompactKey(keyId);
        if (!_initialized) {
            return util::ErrorCode::NotInitialized;
        }

        esp_err_t err = nvs_erase_key(_handle, key.data());
        if (err == ESP_ERR_NVS_NOT_FOUND) {
            return util::ErrorCode::NotFound;
        }
        if (err != ESP_OK) {
            KNX_LOGE(TAG, "Failed to erase id '%s': %d", key.data(), err);
            return util::ErrorCode::StorageError;
        }

        nvs_commit(_handle);
        KNX_LOGD(TAG, "Erased id '%s'", key.data());
        return util::Result<void>::ok();
    }
    
    util::Result<void> eraseAll() override {
        if (!_initialized) {
            return util::ErrorCode::NotInitialized;
        }
        
        esp_err_t err = nvs_erase_all(_handle);
        if (err != ESP_OK) {
            KNX_LOGE(TAG, "Failed to erase all: %d", err);
            return util::ErrorCode::StorageError;
        }
        
        nvs_commit(_handle);
        KNX_LOGI(TAG, "Erased all keys in namespace");
        return util::Result<void>::ok();
    }
    
    util::Result<bool> isEmpty() override {
        if (!_initialized) {
            return util::ErrorCode::NotInitialized;
        }
        // All state is stored as blobs, so other entries do not count.
        nvs_iterator_t it = nullptr;
        const esp_err_t err = nvs_entry_find("nvs", _namespace.c_str(), NVS_TYPE_BLOB, &it);
        nvs_release_iterator(it);
        if (err == ESP_ERR_NVS_NOT_FOUND) {
            return true;
        }
        if (err != ESP_OK) {
            KNX_LOGE(TAG, "Failed to look for stored keys: %d", err);
            return util::ErrorCode::StorageError;
        }
        return false;
    }

private:
    nvs_handle_t _handle;
    std::string _namespace;
    bool _initialized;
};

#elif !defined(KNX_PLATFORM_BAREMETAL)

/**
 * @brief File-based persistence implementation
 */
class FilePersistence : public ObjectPersistence {
public:
    FilePersistence() : _initialized(false) {}
    
    ~FilePersistence() override {
        close();
    }
    
    util::Result<void> init(const std::string& namespace_name) override {
        if (_initialized) {
            return util::Result<void>::ok();
        }
        
        _directory = persistenceNamespaceDir(namespace_name);

        // Create directory
        std::error_code ec;
        std::filesystem::create_directories(_directory, ec);
        if (ec) {
            KNX_LOGE(TAG, "Failed to create directory '%s': %s", 
                     _directory.c_str(), ec.message().c_str());
            return util::Result<void>::err(util::ErrorCode::OperationFailed);
        }
        
        _initialized = true;
        KNX_LOGD(TAG, "File persistence initialized (directory: %s)", _directory.c_str());
        return util::Result<void>::ok();
    }
    
    void close() override {
        _initialized = false;
    }
    
    util::Result<void> save(const std::string& key, std::span<const uint8_t> data) override {
        if (!_initialized) {
            return util::ErrorCode::NotInitialized;
        }
        
        return writeFile(_directory + "/" + key + ".bin", data);
    }

    util::Result<void> saveById(uint16_t keyId, std::span<const uint8_t> data) override {
        if (!_initialized) {
            return util::ErrorCode::NotInitialized;
        }

        const auto key = makeCompactKey(keyId);
        return writeFile(_directory + "/" + std::string(key.data()) + ".bin", data);
    }
    
    util::Result<void> load(const std::string& key, std::vector<uint8_t>& data) override {
        if (!_initialized) {
            return util::ErrorCode::NotInitialized;
        }
        
        std::string filepath = _directory + "/" + key + ".bin";
        std::ifstream file(filepath, std::ios::binary | std::ios::ate);
        if (!file) {
            return util::ErrorCode::NotFound;
        }
        
        std::streamsize size = file.tellg();
        file.seekg(0, std::ios::beg);
        
        data.resize(static_cast<size_t>(size));
        if (!file.read(reinterpret_cast<char*>(data.data()), size)) {
            KNX_LOGE(TAG, "Failed to read file '%s'", filepath.c_str());
            return util::ErrorCode::StorageError;
        }
        
        KNX_LOGD(TAG, "Loaded key '%s' (%zu bytes)", key.c_str(), data.size());
        return util::Result<void>::ok();
    }

    util::Result<void> loadById(uint16_t keyId, std::vector<uint8_t>& data) override {
        if (!_initialized) {
            return util::ErrorCode::NotInitialized;
        }

        const auto key = makeCompactKey(keyId);
        std::string filepath = _directory + "/" + std::string(key.data()) + ".bin";
        std::ifstream file(filepath, std::ios::binary | std::ios::ate);
        if (!file) {
            return util::ErrorCode::NotFound;
        }

        std::streamsize size = file.tellg();
        file.seekg(0, std::ios::beg);

        data.resize(static_cast<size_t>(size));
        if (!file.read(reinterpret_cast<char*>(data.data()), size)) {
            KNX_LOGE(TAG, "Failed to read file '%s'", filepath.c_str());
            return util::ErrorCode::StorageError;
        }

        KNX_LOGD(TAG, "Loaded id '%s' (%zu bytes)", key.data(), data.size());
        return util::Result<void>::ok();
    }
    
    util::Result<bool> exists(const std::string& key) override {
        if (!_initialized) {
            return util::Result<bool>(util::ErrorCode::NotInitialized);
        }
        
        std::string filepath = _directory + "/" + key + ".bin";
        return util::Result<bool>(std::filesystem::exists(filepath));
    }

    util::Result<bool> existsById(uint16_t keyId) override {
        if (!_initialized) {
            return util::Result<bool>(util::ErrorCode::NotInitialized);
        }

        const auto key = makeCompactKey(keyId);
        std::string filepath = _directory + "/" + std::string(key.data()) + ".bin";
        return util::Result<bool>(std::filesystem::exists(filepath));
    }
    
    util::Result<bool> matchesById(uint16_t keyId, std::span<const uint8_t> data) override {
        std::vector<uint8_t> stored;
        const auto res = loadById(keyId, stored);
        if (res.error() == util::ErrorCode::NotFound) {
            return false;
        }
        if (res.isError()) {
            return res.error();
        }
        return std::equal(stored.begin(), stored.end(), data.begin(), data.end());
    }

    util::Result<void> erase(const std::string& key) override {
        if (!_initialized) {
            return util::ErrorCode::NotInitialized;
        }
        
        std::string filepath = _directory + "/" + key + ".bin";
        std::error_code ec;
        if (!std::filesystem::remove(filepath, ec)) {
            if (ec) {
                KNX_LOGE(TAG, "Failed to erase key '%s': %s", key.c_str(), ec.message().c_str());
                return util::ErrorCode::StorageError;
            }
            return util::ErrorCode::NotFound;
        }
        
        KNX_LOGD(TAG, "Erased key '%s'", key.c_str());
        return util::Result<void>::ok();
    }

    util::Result<void> eraseById(uint16_t keyId) override {
        if (!_initialized) {
            return util::ErrorCode::NotInitialized;
        }

        const auto key = makeCompactKey(keyId);
        std::string filepath = _directory + "/" + std::string(key.data()) + ".bin";
        std::error_code ec;
        if (!std::filesystem::remove(filepath, ec)) {
            if (ec) {
                KNX_LOGE(TAG, "Failed to erase id '%s': %s", key.data(), ec.message().c_str());
                return util::ErrorCode::StorageError;
            }
            return util::ErrorCode::NotFound;
        }

        KNX_LOGD(TAG, "Erased id '%s'", key.data());
        return util::Result<void>::ok();
    }
    
    util::Result<void> eraseAll() override {
        if (!_initialized) {
            return util::ErrorCode::NotInitialized;
        }
        
        std::error_code ec;
        for (const auto& entry : std::filesystem::directory_iterator(_directory, ec)) {
            std::filesystem::remove(entry.path(), ec);
        }
        
        KNX_LOGI(TAG, "Erased all keys in namespace");
        return util::Result<void>::ok();
    }
    
    util::Result<bool> isEmpty() override {
        if (!_initialized) {
            return util::ErrorCode::NotInitialized;
        }
        std::error_code ec;
        std::filesystem::directory_iterator entries(_directory, ec);
        if (ec) {
            return util::ErrorCode::StorageError;
        }
        return std::none_of(begin(entries), end(entries), [](const std::filesystem::directory_entry& entry) {
            return entry.path().extension() == ".bin";
        });
    }

private:
    /// Written beside the file and renamed over it, so that a process killed
    /// in between leaves the old record rather than half of the new one.
    static util::Result<void> writeFile(const std::string& filepath, std::span<const uint8_t> data) {
        const std::string temporary = filepath + ".tmp";
        {
            std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
            if (!file) {
                KNX_LOGE(TAG, "Failed to open file '%s' for writing", temporary.c_str());
                return util::ErrorCode::StorageError;
            }
            if (!data.empty()) {
                file.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
            }
            file.close();
            if (!file) {
                KNX_LOGE(TAG, "Failed to write file '%s'", temporary.c_str());
                return util::ErrorCode::StorageError;
            }
        }
        std::error_code ec;
        std::filesystem::rename(temporary, filepath, ec);
        if (ec) {
            KNX_LOGE(TAG, "Failed to replace file '%s': %s", filepath.c_str(), ec.message().c_str());
            return util::ErrorCode::StorageError;
        }
        KNX_LOGD(TAG, "Saved '%s' (%zu bytes)", filepath.c_str(), data.size());
        return util::Result<void>::ok();
    }

    std::string _directory;
    bool _initialized;
};

#endif

namespace {
PersistenceFactory g_persistenceFactory = nullptr;
ObjectPersistence* g_lentPersistence = nullptr;
}  // namespace

void setPersistenceFactory(PersistenceFactory factory) {
    g_persistenceFactory = factory;
}

// Factory function
void lendPersistence(ObjectPersistence* backend) {
    g_lentPersistence = backend;
}

ObjectPersistence* lentPersistence() {
    return g_lentPersistence;
}

std::unique_ptr<ObjectPersistence> createPersistence() {
    if (g_persistenceFactory != nullptr) {
        return g_persistenceFactory();
    }
#if defined(ESP_PLATFORM)
    return std::make_unique<NvsPersistence>();
#elif !defined(KNX_PLATFORM_BAREMETAL)
    return std::make_unique<FilePersistence>();
#else
    // A bare-metal build has no default storage; the product registers one.
    return nullptr;
#endif
}

// PersistenceManager implementation
PersistenceManager::PersistenceManager(ObjectPersistence& persistence)
    : _persistence(persistence)
{
}

util::Result<void> PersistenceManager::saveObject(const SerializableObject& object) {
    std::vector<uint8_t> data;
    auto serializeRes = object.serialize(data);
    if (serializeRes.isError()) {
        KNX_LOGE(TAG, "Failed to serialize object '%s'", object.getStorageKey().c_str());
        return util::ErrorCode::EncodeFailed;
    }
    
    return _persistence.save(object.getStorageKey(), data);
}

util::Result<void> PersistenceManager::loadObject(SerializableObject& object) {
    std::vector<uint8_t> data;
    auto result = _persistence.load(object.getStorageKey(), data);
    if (result.isError()) {
        return result;
    }
    
    auto deserializeRes = object.deserialize(data);
    if (deserializeRes.isError()) {
        KNX_LOGE(TAG, "Failed to deserialize object '%s'", object.getStorageKey().c_str());
        return util::ErrorCode::DecodeFailed;
    }
    
    return util::Result<void>::ok();
}

util::Result<bool> PersistenceManager::objectExists(const SerializableObject& object) {
    return _persistence.exists(object.getStorageKey());
}

util::Result<void> PersistenceManager::eraseObject(const SerializableObject& object) {
    return _persistence.erase(object.getStorageKey());
}

} // namespace objects
} // namespace knx
