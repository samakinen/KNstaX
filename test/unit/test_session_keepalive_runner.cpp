// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file test_session_keepalive_runner.cpp
 * @brief The keepalive thread starts, pulses, takes a new interval and stops at once
 */

#include "unity.h"
#include "knx/netip/session_keepalive_runner.hpp"

#include <atomic>
#include <chrono>
#include <thread>

using knx::netip::SessionKeepaliveRunner;
using Clock = std::chrono::steady_clock;

namespace {

std::atomic<unsigned> pulses{0};

long long elapsedMs(Clock::time_point since)
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - since).count();
}

bool waitForPulses(unsigned count)
{
    for (int i = 0; i < 3000 && pulses.load() < count; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return pulses.load() >= count;
}

} // namespace

void setUp(void) { pulses.store(0u); }
void tearDown(void) {}

// A stop that arrives while the thread is only just starting used to get lost
// between its check of the flag and its wait: closing a tunnel then hung for a
// whole keepalive interval, 60 s by default. The delay before the stop moves
// it across that window.
void test_stop_right_after_start_does_not_wait_for_the_interval(void)
{
    for (int i = 0; i < 400; ++i) {
        SessionKeepaliveRunner runner([]() { pulses.fetch_add(1u); });
        runner.start(5000u);
        const auto spinUntil = Clock::now() + std::chrono::microseconds(i / 2);
        while (Clock::now() < spinUntil) {
        }
        const auto start = Clock::now();
        runner.stop();
        TEST_ASSERT_TRUE(elapsedMs(start) < 2500);
        TEST_ASSERT_FALSE(runner.isActive());
    }
    TEST_ASSERT_EQUAL_UINT32(0u, pulses.load());
}

void test_pulses_every_interval_and_takes_a_new_one_at_once(void)
{
    SessionKeepaliveRunner runner([]() { pulses.fetch_add(1u); });
    runner.start(60000u);
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    TEST_ASSERT_EQUAL_UINT32(0u, pulses.load());
    runner.start(5u);  // shorter: must not sit out the minute
    TEST_ASSERT_TRUE(waitForPulses(3u));
    runner.stop();
    const unsigned after = pulses.load();
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    TEST_ASSERT_EQUAL_UINT32(after, pulses.load());
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_stop_right_after_start_does_not_wait_for_the_interval);
    RUN_TEST(test_pulses_every_interval_and_takes_a_new_one_at_once);
    return UNITY_END();
}
