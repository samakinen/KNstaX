// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file test_programming_controls.cpp
 * @brief Unit tests for ProgrammingControls: button gestures, timeout and LED
 */

#include "knx/product/programming_controls.hpp"

#include <unity.h>

#include <cstdint>
#include <vector>

using knx::product::ProgrammingControls;
using knx::product::ProgrammingControlsConfig;
using knx::product::ProgrammingControlsEvent;
using knx::product::ProgrammingIndication;

namespace {

/// Drives a ProgrammingControls every millisecond, as a firmware loop would,
/// and keeps the events it returns. `programmingMode` follows the events the
/// way a firmware applying them would, unless `applyEvents` is off.
struct Harness {
    explicit Harness(ProgrammingControlsConfig config = {}) : controls(config) {}

    void run(uint32_t ms, bool pressed)
    {
        for (uint32_t i = 0; i < ms; ++i) {
            const auto event = controls.update(pressed, programmingMode, now);
            if (event != ProgrammingControlsEvent::None) {
                events.push_back(event);
                if (applyEvents) {
                    if (event == ProgrammingControlsEvent::EnterProgrammingMode) programmingMode = true;
                    if (event == ProgrammingControlsEvent::LeaveProgrammingMode
                        || event == ProgrammingControlsEvent::ProgrammingModeTimedOut) {
                        programmingMode = false;
                    }
                }
            }
            ++now;
        }
    }

    void press(uint32_t ms) { run(ms, true); }
    void release(uint32_t ms = 100) { run(ms, false); }

    ProgrammingControls controls;
    std::vector<ProgrammingControlsEvent> events;
    bool programmingMode{false};
    bool applyEvents{true};
    uint32_t now{1000};
};

} // namespace

void setUp(void) {}
void tearDown(void) {}

void test_short_press_enters_then_leaves_programming_mode(void)
{
    Harness h;
    h.release();
    h.press(200);
    TEST_ASSERT_TRUE(h.events.empty());  // acted on at the release, not the press
    h.release();
    TEST_ASSERT_EQUAL(1u, h.events.size());
    TEST_ASSERT_EQUAL(ProgrammingControlsEvent::EnterProgrammingMode, h.events[0]);
    TEST_ASSERT_TRUE(h.programmingMode);

    h.press(200);
    h.release();
    TEST_ASSERT_EQUAL(2u, h.events.size());
    TEST_ASSERT_EQUAL(ProgrammingControlsEvent::LeaveProgrammingMode, h.events[1]);
    TEST_ASSERT_FALSE(h.programmingMode);
}

void test_bounce_shorter_than_debounce_is_ignored(void)
{
    Harness h;
    h.release();
    for (int i = 0; i < 20; ++i) {
        h.press(10);
        h.release(10);
    }
    TEST_ASSERT_TRUE(h.events.empty());
}

void test_press_shorter_than_hold_but_long_still_toggles(void)
{
    Harness h;
    h.release();
    h.press(9'000);
    h.release();
    TEST_ASSERT_EQUAL(1u, h.events.size());
    TEST_ASSERT_EQUAL(ProgrammingControlsEvent::EnterProgrammingMode, h.events[0]);
}

void test_hold_then_release_in_window_resets(void)
{
    Harness h;
    h.release();
    h.press(10'100);
    TEST_ASSERT_EQUAL(1u, h.events.size());
    TEST_ASSERT_EQUAL(ProgrammingControlsEvent::FactoryResetArmed, h.events[0]);
    TEST_ASSERT_TRUE(h.controls.factoryResetArmed());
    h.release();
    TEST_ASSERT_EQUAL(2u, h.events.size());
    TEST_ASSERT_EQUAL(ProgrammingControlsEvent::FactoryReset, h.events[1]);
    TEST_ASSERT_FALSE(h.programmingMode);  // the reset gesture never touches programming mode
}

void test_hold_past_window_cancels(void)
{
    Harness h;
    h.release();
    h.press(15'100);
    TEST_ASSERT_EQUAL(2u, h.events.size());
    TEST_ASSERT_EQUAL(ProgrammingControlsEvent::FactoryResetArmed, h.events[0]);
    TEST_ASSERT_EQUAL(ProgrammingControlsEvent::FactoryResetCancelled, h.events[1]);
    TEST_ASSERT_FALSE(h.controls.factoryResetArmed());
    h.release();
    TEST_ASSERT_EQUAL(2u, h.events.size());  // nothing at the release
    TEST_ASSERT_FALSE(h.programmingMode);

    h.press(100);  // the next press is a normal one again
    h.release();
    TEST_ASSERT_EQUAL(ProgrammingControlsEvent::EnterProgrammingMode, h.events.back());
}

void test_button_pressed_at_start_is_ignored_until_released(void)
{
    Harness h;
    h.press(20'000);  // stuck from power-up
    h.release();
    TEST_ASSERT_TRUE(h.events.empty());
    h.press(100);
    h.release();
    TEST_ASSERT_EQUAL(1u, h.events.size());
    TEST_ASSERT_EQUAL(ProgrammingControlsEvent::EnterProgrammingMode, h.events[0]);
}

void test_programming_mode_times_out_whoever_turned_it_on(void)
{
    ProgrammingControlsConfig config;
    config.programmingModeTimeoutMs = 5'000;
    Harness h(config);
    h.release();
    h.programmingMode = true;  // ETS, or the product starting in programming mode
    h.release(4'990);
    TEST_ASSERT_TRUE(h.events.empty());
    h.release(20);
    TEST_ASSERT_EQUAL(1u, h.events.size());
    TEST_ASSERT_EQUAL(ProgrammingControlsEvent::ProgrammingModeTimedOut, h.events[0]);
    TEST_ASSERT_FALSE(h.programmingMode);
}

void test_timeout_restarts_when_programming_mode_comes_on_again(void)
{
    ProgrammingControlsConfig config;
    config.programmingModeTimeoutMs = 5'000;
    Harness h(config);
    h.release();
    h.programmingMode = true;
    h.release(3'000);
    h.programmingMode = false;  // ETS turned it off
    h.release(100);
    h.programmingMode = true;
    h.release(4'000);  // 7.1 s after the first entry, 4 s after the second
    TEST_ASSERT_TRUE(h.events.empty());
    h.release(1'100);
    TEST_ASSERT_EQUAL(ProgrammingControlsEvent::ProgrammingModeTimedOut, h.events.back());
}

void test_timeout_zero_never_ends_programming_mode(void)
{
    ProgrammingControlsConfig config;
    config.programmingModeTimeoutMs = 0;
    Harness h(config);
    h.programmingMode = true;
    h.release(60'000);
    TEST_ASSERT_TRUE(h.events.empty());
}

void test_timeout_not_applied_repeats_once_per_period(void)
{
    ProgrammingControlsConfig config;
    config.programmingModeTimeoutMs = 1'000;
    Harness h(config);
    h.applyEvents = false;  // a firmware that cannot leave programming mode yet
    h.programmingMode = true;
    h.release(3'500);
    TEST_ASSERT_EQUAL(3u, h.events.size());
}

void test_leave_follows_programming_mode_as_the_device_holds_it(void)
{
    Harness h;
    h.release();
    h.press(100);
    h.programmingMode = true;  // ETS turned it on while the button was down
    h.release();
    TEST_ASSERT_EQUAL(ProgrammingControlsEvent::LeaveProgrammingMode, h.events.back());
}

void test_led_priorities(void)
{
    Harness h;
    h.release();
    TEST_ASSERT_FALSE(h.controls.ledOn(h.now));
    TEST_ASSERT_TRUE(h.controls.ledOn(h.now, ProgrammingIndication{.identify = false, .application = true}));

    h.programmingMode = true;
    h.release(10);
    TEST_ASSERT_TRUE(h.controls.ledOn(h.now));

    // Identify blinks over programming mode: off for half of each second.
    int off = 0;
    for (uint32_t t = 0; t < 1000; ++t) {
        if (!h.controls.ledOn(h.now + t, ProgrammingIndication{.identify = true, .application = false})) ++off;
    }
    TEST_ASSERT_EQUAL(500, off);

    // The armed factory reset flashes over everything, at 5 Hz.
    h.press(10'100);
    TEST_ASSERT_TRUE(h.controls.factoryResetArmed());
    int transitions = 0;
    bool last = h.controls.ledOn(h.now, ProgrammingIndication{.identify = true, .application = true});
    for (uint32_t t = 1; t <= 1000; ++t) {
        const bool on = h.controls.ledOn(h.now + t, ProgrammingIndication{.identify = true, .application = true});
        if (on != last) ++transitions;
        last = on;
    }
    TEST_ASSERT_EQUAL(10, transitions);
}

void test_clock_wrap(void)
{
    ProgrammingControlsConfig config;
    config.programmingModeTimeoutMs = 2'000;
    Harness h(config);
    h.now = UINT32_MAX - 500u;
    h.release();
    h.press(100);
    h.release();
    TEST_ASSERT_EQUAL(ProgrammingControlsEvent::EnterProgrammingMode, h.events.back());
    h.release(2'000);
    TEST_ASSERT_EQUAL(ProgrammingControlsEvent::ProgrammingModeTimedOut, h.events.back());
}

void test_event_names(void)
{
    TEST_ASSERT_EQUAL_STRING("factory reset",
                             knx::product::programmingControlsEventName(ProgrammingControlsEvent::FactoryReset));
    TEST_ASSERT_EQUAL_STRING("enter programming mode",
                             knx::product::programmingControlsEventName(
                                 ProgrammingControlsEvent::EnterProgrammingMode));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_short_press_enters_then_leaves_programming_mode);
    RUN_TEST(test_bounce_shorter_than_debounce_is_ignored);
    RUN_TEST(test_press_shorter_than_hold_but_long_still_toggles);
    RUN_TEST(test_hold_then_release_in_window_resets);
    RUN_TEST(test_hold_past_window_cancels);
    RUN_TEST(test_button_pressed_at_start_is_ignored_until_released);
    RUN_TEST(test_programming_mode_times_out_whoever_turned_it_on);
    RUN_TEST(test_timeout_restarts_when_programming_mode_comes_on_again);
    RUN_TEST(test_timeout_zero_never_ends_programming_mode);
    RUN_TEST(test_timeout_not_applied_repeats_once_per_period);
    RUN_TEST(test_leave_follows_programming_mode_as_the_device_holds_it);
    RUN_TEST(test_led_priorities);
    RUN_TEST(test_clock_wrap);
    RUN_TEST(test_event_names);
    return UNITY_END();
}
