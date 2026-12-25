// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file security_failure_log.cpp
 * @brief The Security Failures Log and the Security Report (03/05/01 §6.3.9, §6.3.11).
 */

#include "knx/objects/security_failure_log.hpp"
#include <algorithm>

namespace knx {
namespace objects {

namespace {
constexpr uint8_t kReportedFlag = 0x01;
}  // namespace

std::optional<size_t> SecurityFailureLog::counterIndex(SecurityFailure type)
{
    switch (type) {
        case SecurityFailure::SequenceNumber:
            return 0;
        case SecurityFailure::Cryptographic:
            return 1;
        case SecurityFailure::AccessOrRole:
            return 2;
        case SecurityFailure::None:
            break;
    }
    return std::nullopt;
}

void SecurityFailureLog::record(SecurityFailure type, uint16_t source, uint64_t sequence)
{
    const auto index = counterIndex(type);
    if (!index.has_value()) {
        return;
    }
    if (_counters[*index] != 0xFFFFu) {
        ++_counters[*index];
    }
    std::copy_backward(_entries.begin(), _entries.end() - 1, _entries.end());
    _entries[0] = Entry{source, sequence, type};
    if (_count < kEntries) {
        ++_count;
    }
    _reported = true;
}

void SecurityFailureLog::clear()
{
    _counters.fill(0);
    _count = 0;
}

uint16_t SecurityFailureLog::counter(SecurityFailure type) const
{
    const auto index = counterIndex(type);
    return index.has_value() ? _counters[*index] : uint16_t{0};
}

std::span<const uint8_t> SecurityFailureLog::encode(Record& out) const
{
    size_t length = 0;
    const auto put = [&](uint64_t value, size_t bytes) {
        while (bytes-- > 0) {
            out[length++] = static_cast<uint8_t>(value >> (8u * bytes));
        }
    };
    put(_reported ? kReportedFlag : 0u, 1);
    for (const uint16_t counter : _counters) {
        put(counter, 2);
    }
    for (size_t i = 0; i < _count; ++i) {
        put(_entries[i].source, 2);
        put(_entries[i].sequence, 6);
        put(static_cast<uint8_t>(_entries[i].type), 1);
    }
    return std::span<const uint8_t>(out).first(length);
}

bool SecurityFailureLog::decode(std::span<const uint8_t> record)
{
    if (record.size() < kHeaderBytes || (record.size() - kHeaderBytes) % kEntryBytes != 0) {
        return false;
    }
    size_t position = 0;
    const auto take = [&](size_t bytes) {
        uint64_t value = 0;
        while (bytes-- > 0) {
            value = (value << 8) | record[position++];
        }
        return value;
    };
    SecurityFailureLog log;
    log._reported = (take(1) & kReportedFlag) != 0u;
    for (auto& counter : log._counters) {
        counter = static_cast<uint16_t>(take(2));
    }
    const size_t stored = (record.size() - kHeaderBytes) / kEntryBytes;
    log._count = static_cast<uint8_t>(std::min(stored, kEntries));
    for (size_t i = 0; i < log._count; ++i) {
        Entry& entry = log._entries[i];
        entry.source = static_cast<uint16_t>(take(2));
        entry.sequence = take(6);
        entry.type = static_cast<SecurityFailure>(take(1));
        if (!counterIndex(entry.type).has_value()) {
            return false;
        }
    }
    *this = log;
    return true;
}

bool EscalatingSaveTimer::due(uint32_t nowMs, bool dirty)
{
    if (!dirty) {
        _waiting = false;
        if (_waitMs != _firstMs && nowMs - _sinceMs >= _maxMs) {
            _waitMs = _firstMs;
        }
        return false;
    }
    if (!_waiting) {
        _waiting = true;
        _sinceMs = nowMs;
    }
    return nowMs - _sinceMs >= _waitMs;
}

void EscalatingSaveTimer::saved(uint32_t nowMs)
{
    _waiting = false;
    _sinceMs = nowMs;
    _waitMs = _waitMs > _maxMs / 2u ? _maxMs : _waitMs * 2u;
}

} // namespace objects
} // namespace knx
