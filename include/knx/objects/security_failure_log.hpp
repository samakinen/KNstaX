// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file security_failure_log.hpp
 * @brief The Security Failures Log and the Security Report (03/05/01 §6.3.9, §6.3.11).
 */

#pragma once

#include "knx/config.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace knx {
namespace objects {

/// The security failures KNX distinguishes; the values are the Error Types of
/// PID_SECURITY_FAILURES_LOG.
enum class SecurityFailure : uint8_t {
    None = 0,
    SequenceNumber = 2,  ///< a sequence number lower than the last valid one
    Cryptographic = 3,   ///< wrong MAC, or not the length a secure frame has
    AccessOrRole = 4,    ///< the Access Policies refuse the request, a plain one included
};

/**
 * @brief Counters per failure type, the latest failures and the report flag.
 *
 * Plain data without a lock: the Security Interface Object guards it. It is
 * kept in RAM and stored as one record; when that happens is the owner's
 * business (EscalatingSaveTimer).
 */
class SecurityFailureLog {
public:
    static constexpr size_t kEntries = config::SECURITY_FAILURE_LOG_ENTRIES;

    struct Entry {
        uint16_t source{0};
        uint64_t sequence{0};  ///< 0 when the message carried none
        SecurityFailure type{SecurityFailure::None};
    };

    /// Counts @p type (a counter stays at FFFFh), makes it the latest failure
    /// and sets the report flag.
    void record(SecurityFailure type, uint16_t source, uint64_t sequence);

    /// Counters and latest failures; the report flag stays (§6.3.9.3.1).
    void clear();

    uint16_t counter(SecurityFailure type) const;
    /// Failure @p index, 0 being the latest; nullptr when there is none.
    const Entry* latest(size_t index) const { return index < _count ? &_entries[index] : nullptr; }

    bool reported() const { return _reported; }
    void setReported(bool reported) { _reported = reported; }

    // Record: flags(1) | three counters(2 each) | per failure, latest first:
    // source(2) | sequence(6) | type(1).
    static constexpr size_t kHeaderBytes = 7;
    static constexpr size_t kEntryBytes = 9;
    static constexpr size_t kMaxRecordBytes = kHeaderBytes + kEntries * kEntryBytes;
    using Record = std::array<uint8_t, kMaxRecordBytes>;

    /// @return the used part of @p out.
    std::span<const uint8_t> encode(Record& out) const;
    /// Adopts a stored record. One from a build with more entries loses the
    /// oldest; a malformed one is refused and changes nothing.
    bool decode(std::span<const uint8_t> record);

private:
    static std::optional<size_t> counterIndex(SecurityFailure type);

    std::array<uint16_t, 3> _counters{};
    std::array<Entry, kEntries> _entries{};
    uint8_t _count{0};
    bool _reported{false};
};

/**
 * @brief When to store state that anyone on the bus can make change.
 *
 * The first change is stored after @p firstMs. Each save doubles the wait of
 * the next one up to @p maxMs, so changes that never stop cost one write per
 * @p maxMs, however fast they come. @p maxMs without a change starts over.
 */
class EscalatingSaveTimer {
public:
    constexpr EscalatingSaveTimer(uint32_t firstMs, uint32_t maxMs)
        : _firstMs(firstMs < maxMs ? firstMs : maxMs), _maxMs(maxMs), _waitMs(_firstMs) {}

    /// Call on every pass, with whether there is something to store.
    bool due(uint32_t nowMs, bool dirty);
    /// A save was made, or tried and failed: a flash that fails is not
    /// written more often than one that works.
    void saved(uint32_t nowMs);

private:
    uint32_t _firstMs;
    uint32_t _maxMs;
    uint32_t _waitMs;
    uint32_t _sinceMs{0};   // the first unsaved change, or the last save
    bool _waiting{false};
};

} // namespace objects
} // namespace knx
