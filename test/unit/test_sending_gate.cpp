// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file test_sending_gate.cpp
 * @brief When a device may send after a start (knx/product/sending_gate.hpp)
 */

#include "unity.h"
#include "knx/product/sending_gate.hpp"

#include <cstdint>

using knx::product::SendingGate;

void setUp(void) {}
void tearDown(void) {}

// A commissioned device: Operational from the first update, sending once the
// delay is over, the hold reported once and the one-off sends due once.
void test_commissioned_start_holds_then_sends_once(void) {
    SendingGate gate(1000u, 500u);

    auto step = gate.update(1000u, true);
    TEST_ASSERT_TRUE(step.becameOperational);
    TEST_ASSERT_TRUE(step.holdStarted);
    TEST_ASSERT_FALSE(step.startedSending);
    TEST_ASSERT_FALSE(gate.sending());

    step = gate.update(1499u, true);
    TEST_ASSERT_FALSE(step.becameOperational);
    TEST_ASSERT_FALSE(step.holdStarted);
    TEST_ASSERT_FALSE(gate.sending());

    step = gate.update(1500u, true);
    TEST_ASSERT_TRUE(step.startedSending);
    TEST_ASSERT_TRUE(step.firstSinceStart);
    TEST_ASSERT_TRUE(gate.sending());

    step = gate.update(1600u, true);
    TEST_ASSERT_FALSE(step.startedSending);
    TEST_ASSERT_FALSE(step.firstSinceStart);
    TEST_ASSERT_TRUE(gate.sending());
}

// Without a delay sending starts on the first Operational update, unheld.
void test_no_delay_sends_at_once(void) {
    SendingGate gate(0u, 0u);
    const auto step = gate.update(0u, true);
    TEST_ASSERT_TRUE(step.becameOperational);
    TEST_ASSERT_FALSE(step.holdStarted);
    TEST_ASSERT_TRUE(step.startedSending);
    TEST_ASSERT_TRUE(step.firstSinceStart);
}

// Programming mode stops sending; leaving it resumes without the one-off
// sends and without a new delay, and reports the return to Operational.
void test_programming_mode_pauses_and_resumes(void) {
    SendingGate gate(0u, 100u);
    (void)gate.update(0u, true);
    (void)gate.update(100u, true);
    TEST_ASSERT_TRUE(gate.sending());

    auto step = gate.update(200u, false);
    TEST_ASSERT_FALSE(step.becameOperational);
    TEST_ASSERT_FALSE(gate.sending());

    step = gate.update(201u, true);
    TEST_ASSERT_TRUE(step.becameOperational);
    TEST_ASSERT_TRUE(step.startedSending);
    TEST_ASSERT_FALSE(step.firstSinceStart);
    TEST_ASSERT_FALSE(step.holdStarted);
}

// An uncommissioned device sends nothing; commissioned later, it waits for
// whatever is left of the delay, then sends its one-off values.
void test_commissioned_after_the_start(void) {
    SendingGate gate(0u, 1000u);
    auto step = gate.update(10u, false);
    TEST_ASSERT_FALSE(step.becameOperational);
    TEST_ASSERT_FALSE(step.holdStarted);

    step = gate.update(400u, true);
    TEST_ASSERT_TRUE(step.becameOperational);
    TEST_ASSERT_TRUE(step.holdStarted);

    step = gate.update(5000u, true);
    TEST_ASSERT_TRUE(step.startedSending);
    TEST_ASSERT_TRUE(step.firstSinceStart);
}

// The delay holds across the wrap of the 32-bit count.
void test_delay_across_wrap_around(void) {
    SendingGate gate(0xFFFFFF00u, 0x200u);
    TEST_ASSERT_FALSE(gate.update(0xFFFFFFFFu, true).startedSending);
    TEST_ASSERT_FALSE(gate.update(0x000000FFu, true).startedSending);
    TEST_ASSERT_TRUE(gate.update(0x00000100u, true).startedSending);
}

// start() makes a new start: the hold and the one-off sends again.
void test_start_again(void) {
    SendingGate gate(0u, 0u);
    (void)gate.update(0u, true);
    gate.start(50u, 10u);
    TEST_ASSERT_FALSE(gate.sending());
    auto step = gate.update(50u, true);
    TEST_ASSERT_TRUE(step.becameOperational);
    TEST_ASSERT_TRUE(step.holdStarted);
    step = gate.update(60u, true);
    TEST_ASSERT_TRUE(step.firstSinceStart);
    TEST_ASSERT_EQUAL_UINT32(10u, gate.delay());
}

static_assert(SendingGate(0u, 0u).update(0u, true).startedSending, "usable in constant expressions");

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_commissioned_start_holds_then_sends_once);
    RUN_TEST(test_no_delay_sends_at_once);
    RUN_TEST(test_programming_mode_pauses_and_resumes);
    RUN_TEST(test_commissioned_after_the_start);
    RUN_TEST(test_delay_across_wrap_around);
    RUN_TEST(test_start_again);
    return UNITY_END();
}
