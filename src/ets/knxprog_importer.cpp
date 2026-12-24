// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

#include "knx/ets/knxprog_importer.hpp"
#include "knx/ets/ets_format_validator.hpp"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <vector>
#if KNX_HAS_ZLIB
#include <zlib.h>
#endif

namespace knx::ets {

/**
 * Minimal ZIP reader for .knxprod containers, covering only what ETS product
 * files require: entries located via the central directory, stored (method 0)
 * or DEFLATE (method 8). DEFLATE needs zlib and is compiled in only when
 * KNX_HAS_ZLIB is set; without it, compressed entries fail to extract.
 * Zip64, encryption and multi-part archives are not supported.
 */
namespace zip_support {

// ZIP file format constants
constexpr uint32_t CENTRAL_DIR_SIGNATURE = 0x02014b50;
constexpr uint32_t LOCAL_FILE_SIGNATURE = 0x04034b50;
constexpr uint32_t END_CENTRAL_DIR_SIGNATURE = 0x06054b50;

/**
 * Simple ZIP entry information
 */
struct ZipEntry {
    std::string filename;
    uint32_t compressedSize;
    uint32_t uncompressedSize;
    uint32_t localHeaderOffset;
    uint16_t compressionMethod;
    bool isDirectory;
};

/// Largest member that is unpacked. The size comes from the archive, and the
/// memory for it is taken before the first octet is inflated.
constexpr uint32_t MAX_UNCOMPRESSED_SIZE = 100u * 1024u * 1024u;

constexpr size_t END_CENTRAL_DIR_SIZE = 22;
constexpr size_t CENTRAL_DIR_ENTRY_SIZE = 46;
constexpr size_t LOCAL_HEADER_SIZE = 30;

// Little-endian fields; the caller has checked that they are in the buffer.
uint16_t le16(std::span<const uint8_t> data, size_t at) {
    return static_cast<uint16_t>(data[at] | (data[at + 1] << 8));
}

uint32_t le32(std::span<const uint8_t> data, size_t at) {
    return le16(data, at) | (static_cast<uint32_t>(le16(data, at + 2)) << 16);
}

/**
 * Extract entries from ZIP central directory
 */
bool extractZipEntries(
    std::span<const uint8_t> buffer,
    std::vector<ZipEntry>& entries
) {
    if (buffer.size() < END_CENTRAL_DIR_SIZE) return false;

    // Find end of central directory record (search backwards)
    size_t end = buffer.size() - END_CENTRAL_DIR_SIZE;
    while (le32(buffer, end) != END_CENTRAL_DIR_SIGNATURE) {
        if (end == 0) return false;
        --end;
    }

    const uint16_t numEntries = le16(buffer, end + 10);
    size_t pos = le32(buffer, end + 16);

    // The central directory lies before its end record.
    const auto directory = buffer.first(end);
    for (uint16_t i = 0; i < numEntries; ++i) {
        if (pos > directory.size() || directory.size() - pos < CENTRAL_DIR_ENTRY_SIZE) break;
        if (le32(directory, pos) != CENTRAL_DIR_SIGNATURE) break;

        const size_t filenameLen = le16(directory, pos + 28);
        const size_t extraLen = le16(directory, pos + 30);
        const size_t commentLen = le16(directory, pos + 32);
        const auto name = directory.subspan(pos + CENTRAL_DIR_ENTRY_SIZE);
        if (name.size() < filenameLen) break;

        ZipEntry entry;
        entry.filename.assign(reinterpret_cast<const char*>(name.data()), filenameLen);
        entry.compressionMethod = le16(directory, pos + 10);
        entry.compressedSize = le32(directory, pos + 20);
        entry.uncompressedSize = le32(directory, pos + 24);
        entry.localHeaderOffset = le32(directory, pos + 42);
        entry.isDirectory = !entry.filename.empty() && entry.filename.back() == '/';

        entries.push_back(entry);

        pos += CENTRAL_DIR_ENTRY_SIZE + filenameLen + extraLen + commentLen;
    }

    return !entries.empty();
}

/**
 * Extract file data from ZIP
 */
bool extractFileData(
    std::span<const uint8_t> buffer,
    const ZipEntry& entry,
    std::vector<uint8_t>& data
) {
    const size_t header = entry.localHeaderOffset;
    if (header > buffer.size() || buffer.size() - header < LOCAL_HEADER_SIZE) return false;
    if (le32(buffer, header) != LOCAL_FILE_SIGNATURE) return false;

    const size_t dataOffset = header + LOCAL_HEADER_SIZE + le16(buffer, header + 26) + le16(buffer, header + 28);
    const size_t dataSize = entry.compressedSize;
    if (dataOffset > buffer.size() || buffer.size() - dataOffset < dataSize) return false;

    // Only support uncompressed (method 0) and DEFLATE (method 8)
    if (entry.compressionMethod == 0) {
        data.assign(buffer.data() + dataOffset, buffer.data() + dataOffset + dataSize);
        return true;
    }

    if (entry.compressionMethod == 8) {
#if KNX_HAS_ZLIB
        // DEFLATE (raw, no zlib/gzip wrapper) — used by most real ETS .knxprog files
        if (entry.uncompressedSize > MAX_UNCOMPRESSED_SIZE) return false;
        data.resize(entry.uncompressedSize);

        z_stream zs{};
        zs.next_in  = const_cast<Bytef*>(buffer.data() + dataOffset);
        zs.avail_in = entry.compressedSize;
        zs.next_out = data.data();
        zs.avail_out = entry.uncompressedSize;

        // inflateInit2 with -MAX_WBITS selects raw DEFLATE (no header/trailer)
        if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) {
            data.clear();
            return false;
        }

        const int ret = inflate(&zs, Z_FINISH);
        inflateEnd(&zs);

        if (ret != Z_STREAM_END) {
            data.clear();
            return false;
        }
        return true;
#else
        return false;
#endif
    }

    return false;  // Unsupported compression method
}

}  // namespace zip_support

// ============================================================================
// KnxprogImporter Implementation
// ============================================================================

KnxprogImportResult KnxprogImporter::importFromFile(
    std::string_view filePath,
    EtsConfigLoader& loader
) {
    KnxprogImportResult result;

    // Open file in binary mode
    std::ifstream file(std::string(filePath), std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        result.errorMessage = "Failed to open file: ";
        result.errorMessage += filePath;
        return result;
    }

    // Get file size
    std::streamsize fileSize = file.tellg();
    if (fileSize <= 0 || fileSize > 100 * 1024 * 1024) {  // Limit to 100MB
        result.errorMessage = "Invalid file size";
        return result;
    }
    file.seekg(0, std::ios::beg);

    // Read entire file into memory
    std::vector<uint8_t> buffer(static_cast<size_t>(fileSize));
    if (!file.read(reinterpret_cast<char*>(buffer.data()), fileSize)) {
        result.errorMessage = "Failed to read file";
        return result;
    }
    file.close();

    // Delegate to span-based import
    return importFromBuffer(std::span<const uint8_t>(buffer), loader);
}

KnxprogImportResult KnxprogImporter::importFromBuffer(
    std::span<const uint8_t> buffer,
    EtsConfigLoader& loader
) {
    (void)loader;
    KnxprogImportResult result;

    if (buffer.empty()) {
        result.errorMessage = "Invalid buffer";
        return result;
    }

    // Extract ZIP archive
    auto extractResult = extractZipArchive(buffer);
    if (extractResult.isError()) {
        result.errorMessage = "Failed to extract ZIP archive";
        return result;
    }

    // Look for manifest.xml
    auto manifestIt = _files.find("manifest.xml");
    if (manifestIt == _files.end()) {
            result.errorMessage = "No manifest.xml found in KNXprog file";
            return result;
    }

    // Parse manifest
        auto manifestResult = parseManifest(manifestIt->second);
        if (manifestResult.isError()) {
        result.errorMessage = "Failed to parse manifest.xml";
        return result;
    }

    // Look for project.xml (optional for basic imports)
    auto projectIt = _files.find("project.xml");
    if (projectIt != _files.end()) {
        // Parse project details if available
        auto projectResult = parseProjectXml(projectIt->second);
        if (projectResult.isError()) {
            result.errorMessage = "Failed to parse project.xml";
            return result;
        }
    }

    result.success = true;
    result.projectName = _projectName;
    result.projectDescription = _projectDescription;
    result.importedDevices = _exportedDevices;
    result.bytesProcessed = static_cast<uint32_t>(buffer.size());

    return result;
}

util::Result<void> KnxprogImporter::extractZipArchive(
    std::span<const uint8_t> buffer
) {
    if (buffer.empty()) {
        return util::ErrorCode::InvalidParameter;
    }
    std::vector<zip_support::ZipEntry> entries;

    if (!zip_support::extractZipEntries(buffer, entries)) {
        return util::ErrorCode::DecodeFailed;
    }

    for (const auto& entry : entries) {
        if (entry.isDirectory) continue;

        std::vector<uint8_t> data;
        if (zip_support::extractFileData(buffer, entry, data)) {
            _files[entry.filename].assign(
                reinterpret_cast<const char*>(data.data()),
                data.size()
            );
        }
    }

    if (_files.empty()) {
        return util::ErrorCode::DecodeFailed;
    }

    return util::Result<void>::ok();
}

util::Result<void> KnxprogImporter::parseManifest(std::string_view manifestXml) {
    if (manifestXml.empty()) {
        return util::ErrorCode::InvalidParameter;
    }
    // Extract basic project information from manifest
    // Format: <?xml version="1.0"?>
    //         <ManifestHeader ProjectName="MyProject" .../>

    std::string projectName;
    auto tagResult = parseXmlTag(manifestXml, "ManifestHeader", projectName);
    if (tagResult.isError()) {
        return tagResult.error();
    }

    // Extract ProjectName attribute
    std::string mstr(manifestXml);
    size_t namePos = mstr.find("ProjectName=\"");
    if (namePos != std::string::npos) {
        namePos += 13;  // length of 'ProjectName="'
        size_t endPos = mstr.find('"', namePos);
        if (endPos != std::string::npos) {
            _projectName = mstr.substr(namePos, endPos - namePos);
        }
    }

    return util::Result<void>::ok();
}

util::Result<void> KnxprogImporter::parseProjectXml(std::string_view projectXml) {
    if (projectXml.empty()) {
        return util::ErrorCode::InvalidParameter;
    }
    // Extract project description and device information
    _projectDescription = findXmlTagContent(projectXml, "Description");
    
    // Count group objects (basic extraction)
    size_t goCount = 0;
    size_t pos = 0;
    while ((pos = projectXml.find("<GroupObject", pos)) != std::string::npos) {
        goCount++;
        pos += 12;
    }
    _totalGroupObjects = static_cast<uint32_t>(goCount);

    // Extract device information
    pos = 0;
    while ((pos = projectXml.find("<Device", pos)) != std::string::npos) {
        size_t nameStart = projectXml.find("Name=\"", pos);
        if (nameStart != std::string::npos) {
            nameStart += 6;
            size_t nameEnd = projectXml.find('"', nameStart);
            if (nameEnd != std::string::npos) {
                auto sv = projectXml.substr(nameStart, nameEnd - nameStart);
                std::string deviceName(sv);
                _exportedDevices.push_back(deviceName);
            }
        }
        pos += 7;
    }

    return util::Result<void>::ok();
}

util::Result<void> KnxprogImporter::extractDeviceConfig(
    std::string_view deviceXml,
    EtsConfigLoader& loader
) {
    // INCOMPLETE: this is currently a validation-only pass. It confirms the
    // device section carries an <IndividualAddress> element and reports
    // DecodeFailed if not, but does not parse the address or any other device
    // data, and writes nothing into `loader`. Callers cannot rely on the loader
    // being populated by a successful return.
    //
    // Completing it means parsing the "area.line.device" address plus the
    // ComObject, group-address and parameter tables, and committing them to
    // `loader`.
    (void)loader;
    if (deviceXml.empty()) {
        return util::ErrorCode::InvalidParameter;
    }

    std::string addrStr = findXmlTagContent(deviceXml, "IndividualAddress");
    if (addrStr.empty()) {
        return util::ErrorCode::DecodeFailed;
    }

    return util::Result<void>::ok();
}

util::Result<void> KnxprogImporter::parseXmlTag(
    std::string_view xml,
    std::string_view tag,
    std::string& value
) {
    value.clear();
    if (xml.empty() || tag.empty()) {
        return util::ErrorCode::InvalidParameter;
    }
    std::string openTag = std::string("<") + std::string(tag);
    size_t pos = xml.find(openTag);
    if (pos == std::string::npos) {
        return util::ErrorCode::DecodeFailed;
    }
    return util::Result<void>::ok();
}

std::string KnxprogImporter::findXmlTagContent(
    std::string_view xml,
    std::string_view tag
) {
    std::string openTag = std::string("<") + std::string(tag) + ">";
    std::string closeTag = std::string("</") + std::string(tag) + ">";

    size_t startPos = xml.find(openTag);
    if (startPos == std::string::npos) {
        return "";
    }

    startPos += openTag.length();
    size_t endPos = xml.find(closeTag, startPos);
    if (endPos == std::string::npos) {
        return "";
    }

    return std::string(xml.substr(startPos, endPos - startPos));
}

}  // namespace knx::ets
