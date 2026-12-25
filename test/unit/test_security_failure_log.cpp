// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

#include "unity.h"

#include "knx/objects/security_failure_log.hpp"

#include <vector>

using namespace knx::objects;

void setUp(void) {}
void tearDown(void) {}

void test_failures_are_counted_per_type_latest_first(void) {
    SecurityFailureLog log;
    TEST_ASSERT_TRUE(log.latest(0) == nullptr);
    log.record(SecurityFailure::None, 1, 1);  // not a failure
    TEST_ASSERT_FALSE(log.reported());

    for (uint16_t i = 1; i <= SecurityFailureLog::kEntries + 2u; ++i) {
        log.record(SecurityFailure::SequenceNumber, i, 100u + i);
    }
    log.record(SecurityFailure::AccessOrRole, 0xAFFE, 0);
    TEST_ASSERT_EQUAL_UINT32(SecurityFailureLog::kEntries + 2u, log.counter(SecurityFailure::SequenceNumber));
    TEST_ASSERT_EQUAL_UINT32(0, log.counter(SecurityFailure::Cryptographic));
    TEST_ASSERT_EQUAL_UINT32(1, log.counter(SecurityFailure::AccessOrRole));
    TEST_ASSERT_EQUAL_HEX16(0xAFFE, log.latest(0)->source);
    if (SecurityFailureLog::kEntries > 1u) {
        TEST_ASSERT_EQUAL_UINT32(SecurityFailureLog::kEntries + 2u, log.latest(1)->source);
        TEST_ASSERT_EQUAL_UINT64(102u + SecurityFailureLog::kEntries, log.latest(1)->sequence);
    }
    TEST_ASSERT_TRUE(log.latest(SecurityFailureLog::kEntries) == nullptr);
}

// 03/05/01: a counter at 65 535 "shall not wrap around" (conformance 3.8.12.6).
void test_counters_stay_at_their_maximum(void) {
    SecurityFailureLog log;
    for (uint32_t i = 0; i < 0x10005u; ++i) {
        log.record(SecurityFailure::Cryptographic, 1, 1);
    }
    TEST_ASSERT_EQUAL_HEX16(0xFFFF, log.counter(SecurityFailure::Cryptographic));
}

void test_record_round_trips_and_malformed_ones_change_nothing(void) {
    SecurityFailureLog log;
    log.record(SecurityFailure::Cryptographic, 0x1234, 0x010203040506ull);
    log.record(SecurityFailure::AccessOrRole, 0x1101, 0);
    SecurityFailureLog::Record buffer{};
    const auto used = log.encode(buffer);
    std::vector<uint8_t> stored(used.begin(), used.end());

    SecurityFailureLog restored;
    TEST_ASSERT_TRUE(restored.decode(stored));
    TEST_ASSERT_TRUE(restored.reported());
    TEST_ASSERT_EQUAL_UINT32(1, restored.counter(SecurityFailure::Cryptographic));
    TEST_ASSERT_EQUAL_HEX16(0x1101, restored.latest(0)->source);
    if (SecurityFailureLog::kEntries > 1u) {
        TEST_ASSERT_EQUAL_UINT64(0x010203040506ull, restored.latest(1)->sequence);
    }

    auto bad = stored;
    bad.back() = 9;  // no such failure type
    if (SecurityFailureLog::kEntries > 1u) {
        TEST_ASSERT_FALSE(restored.decode(bad));
    }
    bad = stored;
    bad.pop_back();
    TEST_ASSERT_FALSE(restored.decode(bad));
    TEST_ASSERT_FALSE(restored.decode({}));
    TEST_ASSERT_EQUAL_HEX16(0x1101, restored.latest(0)->source);

    // From a build that kept more entries: the oldest are dropped.
    std::vector<uint8_t> longer = stored;
    while (longer.size() < SecurityFailureLog::kMaxRecordBytes + SecurityFailureLog::kEntryBytes) {
        longer.insert(longer.end(), stored.end() - SecurityFailureLog::kEntryBytes, stored.end());
    }
    TEST_ASSERT_TRUE(restored.decode(longer));
    TEST_ASSERT_TRUE(restored.latest(SecurityFailureLog::kEntries) == nullptr);
}

namespace {
constexpr uint32_t kMinute = 60000u;
constexpr uint32_t kDay = 86400000u;

/// Writes in @p days with a failure in every step but those @p quiet says.
template <typename Quiet>
uint32_t writesDuring(uint32_t startMs, uint32_t days, Quiet quiet) {
    EscalatingSaveTimer timer(kMinute, kDay);
    bool dirty = false;
    uint32_t writes = 0;
    constexpr uint32_t kStep = 10000u;
    for (uint64_t t = 0; t < static_cast<uint64_t>(days) * kDay; t += kStep) {
        dirty = dirty || !quiet(t);
        const uint32_t now = startMs + static_cast<uint32_t>(t);  // wraps on purpose
        if (timer.due(now, dirty)) {
            timer.saved(now);
            dirty = false;
            ++writes;
        }
    }
    return writes;
}
}  // namespace

// The point of the timer: an attack that never stops costs ten writes on its
// first day and one a day after, also across the wrap of the clock.
void test_endless_failures_cost_about_one_write_a_day(void) {
    const auto never = [](uint64_t) { return false; };
    TEST_ASSERT_TRUE(writesDuring(0u, 1u, never) <= 10u);
    TEST_ASSERT_TRUE(writesDuring(0xFFFFFFFFu - kDay, 100u, never) <= 110u);
}

// Nor does an attacker gain by pausing to make the timer start over.
void test_paced_failures_cost_no_more_than_two_writes_a_day(void) {
    for (const uint32_t pauseHours : {1u, 6u, 12u, 23u, 24u, 25u, 36u}) {
        const uint64_t period = (pauseHours * 3600ull + 120ull) * 1000ull;
        const uint32_t writes = writesDuring(0u, 100u, [period](uint64_t t) { return t % period >= 20000ull; });
        TEST_ASSERT_TRUE(writes <= 200u);
    }
}

void test_first_failure_is_stored_after_a_minute_and_again_after_a_quiet_day(void) {
    EscalatingSaveTimer timer(kMinute, kDay);
    TEST_ASSERT_FALSE(timer.due(1000u, true));
    TEST_ASSERT_FALSE(timer.due(kMinute, true));
    TEST_ASSERT_TRUE(timer.due(1000u + kMinute, true));
    timer.saved(1000u + kMinute);

    uint32_t now = 2000u + kMinute;
    TEST_ASSERT_FALSE(timer.due(now, true));
    TEST_ASSERT_FALSE(timer.due(now + kMinute, true));  // now twice as long
    TEST_ASSERT_TRUE(timer.due(now + 2u * kMinute, true));
    timer.saved(now + 2u * kMinute);

    now += 2u * kMinute + kDay;
    TEST_ASSERT_FALSE(timer.due(now, false));
    TEST_ASSERT_FALSE(timer.due(now, true));
    TEST_ASSERT_TRUE(timer.due(now + kMinute, true));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_failures_are_counted_per_type_latest_first);
    RUN_TEST(test_counters_stay_at_their_maximum);
    RUN_TEST(test_record_round_trips_and_malformed_ones_change_nothing);
    RUN_TEST(test_endless_failures_cost_about_one_write_a_day);
    RUN_TEST(test_paced_failures_cost_no_more_than_two_writes_a_day);
    RUN_TEST(test_first_failure_is_stored_after_a_minute_and_again_after_a_quiet_day);
    return UNITY_END();
}
