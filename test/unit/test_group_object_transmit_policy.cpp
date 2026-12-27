// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file test_group_object_transmit_policy.cpp
 * @brief Unit tests for GroupObject send-on-change / cyclic / min-interval policy.
 */

#include "unity.h"

#include <cmath>
#include "knx/application/group_object.hpp"

#include <cstddef>
#include <cstdlib>
#include <new>

// Count every allocation in this test, to show that a reserved policy slot
// makes setTransmitPolicy() allocation-free.
namespace {
std::size_t g_allocations = 0;
}
void* operator new(std::size_t size) {
    ++g_allocations;
    if (void* p = std::malloc(size != 0u ? size : 1u)) {
        return p;
    }
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

using namespace knx;
using namespace knx::application;

namespace {

GroupObjectConfig makeConfig(DptDescriptor dpt, const GroupObjectTransmitPolicy& policy) {
    GroupObjectConfig config{};
    config.address = GroupAddress(1, 2, 3);
    config.dpt = dpt;
    config.flags.read = true;
    config.flags.write = false;
    config.flags.transmit = true;
    config.flags.update = false;
    config.transmitPolicy = policy;
    return config;
}

// Simulate a publish: store the value, decide, and (on Send) mark transmitted.
PublishDecision publish(GroupObject& go, float value, uint32_t nowMs) {
    (void)go.set<dpt::ValueTemp>(value);
    const auto decision = go.decidePublish(nowMs);
    if (decision == PublishDecision::Send) {
        go.noteTransmitted(nowMs);
    }
    return decision;
}

PublishDecision publish(GroupObject& go, bool value, uint32_t nowMs) {
    (void)go.set<dpt::Bit>(value);
    const auto decision = go.decidePublish(nowMs);
    if (decision == PublishDecision::Send) {
        go.noteTransmitted(nowMs);
    }
    return decision;
}

} // namespace

void setUp() {}
void tearDown() {}

// Default policy is inert: every publish is sent, matching legacy behaviour.
void test_default_policy_always_sends() {
    GroupObject go(makeConfig(dpt::ValueTemp::descriptor, {}));
    TEST_ASSERT_EQUAL(PublishDecision::Send, publish(go, 20.0f, 0));
    TEST_ASSERT_EQUAL(PublishDecision::Send, publish(go, 20.0f, 10));   // unchanged still sends
    TEST_ASSERT_EQUAL(PublishDecision::Send, publish(go, 21.0f, 20));
}

// Send-on-change suppresses sub-threshold updates, sends threshold-crossing ones.
void test_on_change_threshold() {
    GroupObjectTransmitPolicy policy{};
    policy.onChangeEnabled = true;
    policy.changeThreshold = 0.5;  // 0.5 °C
    GroupObject go(makeConfig(dpt::ValueTemp::descriptor, policy));

    TEST_ASSERT_EQUAL(PublishDecision::Send, publish(go, 20.0f, 0));       // first always sends
    TEST_ASSERT_EQUAL(PublishDecision::Suppress, publish(go, 20.1f, 10));  // +0.1 < 0.5 → drop
    TEST_ASSERT_EQUAL(PublishDecision::Suppress, publish(go, 20.4f, 20));  // still < 0.5 from 20.0
    TEST_ASSERT_EQUAL(PublishDecision::Send, publish(go, 22.0f, 30));      // +2.0 → send
    // Baseline is now 22.0; a small drop is suppressed again.
    TEST_ASSERT_EQUAL(PublishDecision::Suppress, publish(go, 21.8f, 40));
}

// Any-change semantics (threshold 0) for a boolean object.
void test_on_change_bool_any_change() {
    GroupObjectTransmitPolicy policy{};
    policy.onChangeEnabled = true;  // threshold 0 → any change
    GroupObject go(makeConfig(dpt::Bit::descriptor, policy));

    TEST_ASSERT_EQUAL(PublishDecision::Send, publish(go, false, 0));
    TEST_ASSERT_EQUAL(PublishDecision::Suppress, publish(go, false, 10)); // unchanged
    TEST_ASSERT_EQUAL(PublishDecision::Send, publish(go, true, 20));      // flipped
    TEST_ASSERT_EQUAL(PublishDecision::Suppress, publish(go, true, 30));
}

// Cyclic heartbeat becomes due once the interval elapses since the last send.
void test_cyclic_heartbeat() {
    GroupObjectTransmitPolicy policy{};
    policy.cyclicIntervalMs = 1000;
    GroupObject go(makeConfig(dpt::ValueTemp::descriptor, policy));

    TEST_ASSERT_EQUAL(PublishDecision::Send, publish(go, 20.0f, 0));
    TEST_ASSERT_FALSE(go.dueForCyclic(999));    // not yet
    TEST_ASSERT_TRUE(go.dueForCyclic(1000));    // interval elapsed
    TEST_ASSERT_TRUE(go.dueForCyclic(5000));

    // A real send resets the cyclic timer.
    go.noteTransmitted(1000);
    TEST_ASSERT_FALSE(go.dueForCyclic(1500));
    TEST_ASSERT_TRUE(go.dueForCyclic(2000));
}

// A value that is held and never published is sent cyclically as well.
void test_cyclic_without_a_publish() {
    GroupObjectTransmitPolicy policy{};
    policy.cyclicIntervalMs = 1000;
    GroupObject go(makeConfig(dpt::ValueTemp::descriptor, policy));

    TEST_ASSERT_FALSE(go.dueForCyclic(5000));   // no value of the application's yet
    go.startCyclic(5000);
    TEST_ASSERT_FALSE(go.dueForCyclic(5999));
    TEST_ASSERT_TRUE(go.dueForCyclic(6000));
    go.startCyclic(5900);                       // running: does not start over
    TEST_ASSERT_TRUE(go.dueForCyclic(6000));
    TEST_ASSERT_EQUAL(PublishDecision::Send, publish(go, 20.0f, 5950));  // still the first publish
}

// A publish inside the min-interval floor defers; the pump releases it later.
void test_min_interval_defers() {
    GroupObjectTransmitPolicy policy{};
    policy.minIntervalMs = 500;
    GroupObject go(makeConfig(dpt::ValueTemp::descriptor, policy));

    TEST_ASSERT_EQUAL(PublishDecision::Send, publish(go, 20.0f, 0));

    // 100 ms later — too soon.
    (void)go.set<dpt::ValueTemp>(20.5f);
    TEST_ASSERT_EQUAL(PublishDecision::Defer, go.decidePublish(100));
    go.setPendingSend(true);

    TEST_ASSERT_FALSE(go.readyToSendDeferred(400));  // still inside the floor
    TEST_ASSERT_TRUE(go.readyToSendDeferred(500));   // floor elapsed → releasable

    // After the deferred send goes out, the flag clears.
    go.noteTransmitted(500);
    TEST_ASSERT_FALSE(go.pendingSend());
    TEST_ASSERT_FALSE(go.readyToSendDeferred(1000));
}

// Combined send-on-change + cyclic: unchanged values are suppressed on publish
// but the heartbeat still forces a periodic re-send.
void test_change_plus_cyclic() {
    GroupObjectTransmitPolicy policy{};
    policy.onChangeEnabled = true;
    policy.changeThreshold = 0.5;
    policy.cyclicIntervalMs = 1000;
    GroupObject go(makeConfig(dpt::ValueTemp::descriptor, policy));

    TEST_ASSERT_EQUAL(PublishDecision::Send, publish(go, 20.0f, 0));
    TEST_ASSERT_EQUAL(PublishDecision::Suppress, publish(go, 20.1f, 100)); // no change → drop
    TEST_ASSERT_TRUE(go.dueForCyclic(1000));                               // but heartbeat is due
}

// A reserved slot keeps the inert default (every publish sent) and lets a
// later policy be set without allocating: what a product that locks the heap
// after start needs.
void test_reserved_policy_stays_inert_and_setting_it_does_not_allocate() {
    GroupObject go(makeConfig(dpt::ValueTemp::descriptor, {}));
    TEST_ASSERT_TRUE(go.reserveTransmitPolicy().isOk());
    TEST_ASSERT_TRUE(go.reserveTransmitPolicy().isOk());  // again: same slot
    TEST_ASSERT_EQUAL(PublishDecision::Send, publish(go, 20.0f, 0));
    TEST_ASSERT_EQUAL(PublishDecision::Send, publish(go, 20.0f, 10));

    GroupObjectTransmitPolicy policy{};
    policy.cyclicIntervalMs = 1000u;
    policy.minIntervalMs = 100u;
    const std::size_t before = g_allocations;
    TEST_ASSERT_TRUE(go.setTransmitPolicy(policy).isOk());
    TEST_ASSERT_TRUE(go.setTransmitPolicy(GroupObjectTransmitPolicy{}).isOk());
    TEST_ASSERT_TRUE(go.setTransmitPolicy(policy).isOk());
    TEST_ASSERT_EQUAL_UINT32(before, g_allocations);
    TEST_ASSERT_EQUAL_UINT32(1000u, go.transmitPolicy().cyclicIntervalMs);
}

// Reserving keeps a policy already in force.
void test_reserve_keeps_the_policy_in_force() {
    GroupObjectTransmitPolicy policy{};
    policy.cyclicIntervalMs = 500u;
    GroupObject go(makeConfig(dpt::ValueTemp::descriptor, policy));
    TEST_ASSERT_TRUE(go.reserveTransmitPolicy().isOk());
    TEST_ASSERT_EQUAL_UINT32(500u, go.transmitPolicy().cyclicIntervalMs);
}

namespace {

/// Whether a move from @p from to @p to is sent under this change threshold.
template <typename DptT>
bool isSent(const typename DptT::value_type& from, const typename DptT::value_type& to, unsigned threshold)
{
    GroupObjectTransmitPolicy policy;
    policy.onChangeEnabled = true;
    policy.changeThreshold = threshold;
    GroupObject go(makeConfig(DptT::descriptor, policy));
    TEST_ASSERT_TRUE(go.set<DptT>(from).isOk());
    go.noteTransmitted(0);
    TEST_ASSERT_TRUE(go.set<DptT>(to).isOk());
    return go.decidePublish(1) == PublishDecision::Send;
}

} // namespace

// The threshold compares numbers in the datapoint's own unit, whatever its width and sign.
void test_change_threshold_follows_the_datapoint_format(void) {
    TEST_ASSERT_FALSE(isSent<dpt::Value1Ucount>(200, 191, 10));
    TEST_ASSERT_TRUE(isSent<dpt::Scaling>(value::Scaling::fromRaw(200), value::Scaling::fromRaw(190), 10));
    TEST_ASSERT_FALSE(isSent<dpt::Value1Count>(-4, 5, 10));
    TEST_ASSERT_TRUE(isSent<dpt::Value1Count>(-5, 5, 10));
    TEST_ASSERT_TRUE(isSent<dpt::Value1Count>(-128, 127, 255));
    TEST_ASSERT_FALSE(isSent<dpt::Value2Ucount>(256, 255, 2));
    TEST_ASSERT_FALSE(isSent<dpt::ActiveEnergy>(-1, 98, 100));
    TEST_ASSERT_TRUE(isSent<dpt::ActiveEnergy>(-1, 99, 100));
    TEST_ASSERT_FALSE(isSent<dpt::ActiveEnergyV64>(-0x100000000, -0x100000000 + 9, 10));
    TEST_ASSERT_TRUE(isSent<dpt::ActiveEnergyV64>(INT64_MIN, INT64_MAX, 10));
    TEST_ASSERT_TRUE(isSent<dpt::Float32>(1.0f, 3.0f, 2));
    TEST_ASSERT_FALSE(isSent<dpt::Float32>(1.0f, 2.9f, 2));

    // Not a number, or no longer one: any difference is a change.
    TEST_ASSERT_TRUE(isSent<dpt::StatusGen>({.fault = true}, {.inAlarm = true}, 10));
    TEST_ASSERT_TRUE(isSent<dpt::SceneNumber>({1}, {2}, 10));
    TEST_ASSERT_TRUE(isSent<dpt::ValueTemp>(20.0f, NAN, 5));
    TEST_ASSERT_TRUE(isSent<dpt::ValueTemp>(NAN, 20.0f, 5));
    TEST_ASSERT_FALSE(isSent<dpt::Value1Ucount>(7, 7, 0));
    TEST_ASSERT_TRUE(isSent<dpt::Value1Ucount>(7, 8, 0));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_reserved_policy_stays_inert_and_setting_it_does_not_allocate);
    RUN_TEST(test_reserve_keeps_the_policy_in_force);
    RUN_TEST(test_default_policy_always_sends);
    RUN_TEST(test_on_change_threshold);
    RUN_TEST(test_on_change_bool_any_change);
    RUN_TEST(test_cyclic_heartbeat);
    RUN_TEST(test_cyclic_without_a_publish);
    RUN_TEST(test_min_interval_defers);
    RUN_TEST(test_change_plus_cyclic);
    RUN_TEST(test_change_threshold_follows_the_datapoint_format);
    return UNITY_END();
}
