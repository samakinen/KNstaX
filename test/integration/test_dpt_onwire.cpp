// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file test_dpt_onwire.cpp
 * @brief Every datapoint type of the catalogue through a real group object:
 *        what a send, a received write and the answer to a read look like as
 *        TP1 octets, and which received values the object refuses.
 *
 * Whether the octets of a value are the right ones is test_dpt_layout's matter.
 */

#include "unity.h"

#include "knx/application/dpt.hpp"
#include "knx/bau/bau.hpp"
#include "knx/datalink/frame_codec.hpp"
#include "knx/objects/object_persistence.hpp"
#include "knx/platform/linux_platform.hpp"
#include "knx/types.hpp"

#include "../mocks/mock_physical_layer.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>

using namespace knx;
using namespace knx::application;
using Octets = std::vector<uint8_t>;

namespace {

constexpr uint8_t kRead = 0x00;
constexpr uint8_t kResponse = 0x40;
constexpr uint8_t kWrite = 0x80;

test::MockPhysicalLayer* physicalLayer;
std::unique_ptr<platform::LinuxPlatform> platformInstance;
std::unique_ptr<bau::BusAccessUnit> device;
std::vector<Octets> received;  // what the application was told

/// A group telegram to 0/1/@p sub, addressed from @p source.
Octets telegram(uint16_t source, uint8_t sub, uint8_t service, const Octets& value, bool compact)
{
    const uint8_t low = compact && !value.empty() ? value[0] : uint8_t{0};
    const size_t length = 1u + (compact ? 0u : value.size());
    const uint8_t src[2] = {static_cast<uint8_t>(source >> 8), static_cast<uint8_t>(source)};
    Octets frame;
    if (length <= 15u) {
        frame = {0xBC, src[0], src[1], 0x01, sub, static_cast<uint8_t>(0xE0u | length)};
    } else {
        frame = {0x3C, 0xE0, src[0], src[1], 0x01, sub, static_cast<uint8_t>(length)};
    }
    frame.push_back(0x00);
    frame.push_back(static_cast<uint8_t>(service | low));
    if (!compact) {
        frame.insert(frame.end(), value.begin(), value.end());
    }
    frame.push_back(datalink::FrameCodec::calculateChecksum(frame));
    return frame;
}

constexpr uint16_t kDevice = 0x110A;  // 1.1.10
constexpr uint16_t kPeer = 0x110B;    // 1.1.11

/// The next frame the device sends; empty if none comes.
Octets nextFrame(uint32_t timeoutMs = 500)
{
    Octets sent;
    for (uint32_t waited = 0; waited <= timeoutMs; ++waited) {
        device->loop();
        if (physicalLayer->getSentFrame(sent, waited < timeoutMs ? 1u : 0u)) {
            return sent;
        }
    }
    return {};
}

void receive(const Octets& frame)
{
    physicalLayer->injectFrame(frame);
    device->loop();
}

/// The answer to a read. Telegrams are handled in order, so what came in before
/// has been dealt with once it is there.
Octets readBack()
{
    receive(telegram(kPeer, 1, kRead, {}, true));
    return nextFrame();
}

/// The widest pattern the type can carry, or the smallest but one.
Octets pattern(DptFormat format, bool widest)
{
    Octets value(format.octets(), widest ? uint8_t{0xFF} : uint8_t{0x00});
    if (!widest) {
        value.back() = 0x01;
    } else if (format.bits() < 8u) {
        value[0] = static_cast<uint8_t>((1u << format.bits()) - 1u);
    }
    return value;
}

std::string failures;

void expect(bool ok, const char* name, const char* what)
{
    if (!ok) {
        failures += std::string("\n  ") + name + ": " + what;
    }
}

/// Runs @p check on an object of each type, and reports every type that fails.
template <typename Check>
void forEachType(Check&& check)
{
    failures.clear();
    size_t count = 0;
    for (const DptInfo& info : dptCatalogue()) {
        if (info.dpt.format.octets() > config::MAX_GROUP_OBJECT_PAYLOAD_BYTES) {
            continue;  // no product of this configuration can have it
        }
        setUp();
        const auto object = device->addGroupObject(GroupAddress(0, 1, 1), info.dpt, true, true, true, true);
        TEST_ASSERT_TRUE(object.isValid());
        check(info, object);
        ++count;
    }
    TEST_ASSERT_TRUE(count > 300u);
    if (!failures.empty()) {
        std::puts(failures.c_str());
    }
    TEST_ASSERT_TRUE(failures.empty());
}

} // namespace

void tearDown(void)
{
    if (device) {
        device->close();
        device.reset();
    }
    physicalLayer = nullptr;
    platformInstance.reset();
    received.clear();
}

void setUp(void)
{
    tearDown();
    std::error_code ec;
    (void)std::filesystem::remove_all(objects::persistenceNamespaceDir("knx_objects"), ec);

    platformInstance = std::make_unique<platform::LinuxPlatform>();
    auto physical = std::make_unique<test::MockPhysicalLayer>();
    physicalLayer = physical.get();
    device = std::make_unique<bau::BusAccessUnit>(
        *platformInstance, test::createTp1TestStackPort(*platformInstance, std::move(physical)));
    device->setGroupObjectWriteCallback([](GroupObjectIndex, std::span<const uint8_t> data) {
        received.emplace_back(data.begin(), data.end());
    });
    TEST_ASSERT_TRUE(device->init(IndividualAddress(1, 1, 10)).isOk());
    device->link().setPromiscuousMode(datalink::PromiscuousMode::Enable);
}

// 03/03/07 Figures 5 to 8: up to 6 bits travel in the APCI octet, anything wider
// in octets of its own, whatever its value is.
void test_every_type_is_sent_in_its_form(void)
{
    forEachType([](const DptInfo& info, GroupObjectIndex object) {
        Octets longer = pattern(info.dpt.format, false);
        longer.push_back(0x55);
        expect(device->sendGroupValueForObject(object, longer).isError(), info.name, "sends a value of another size");
        for (const bool widest : {false, true}) {
            const Octets value = pattern(info.dpt.format, widest);
            TEST_ASSERT_TRUE(device->sendGroupValueForObject(object, value).isOk());
            expect(nextFrame() == telegram(kDevice, 1, kWrite, value, info.dpt.format.bits() <= 6u),
                   info.name, widest ? "wrong telegram for the widest value" : "wrong telegram for 1");
        }
    });
}

void test_every_type_is_received_and_answered(void)
{
    forEachType([](const DptInfo& info, GroupObjectIndex) {
        const bool compact = info.dpt.format.bits() <= 6u;
        for (const bool widest : {false, true}) {
            const Octets value = pattern(info.dpt.format, widest);
            received.clear();
            receive(telegram(kPeer, 1, kWrite, value, compact));
            expect(readBack() == telegram(kDevice, 1, kResponse, value, compact), info.name,
                   "wrong answer to a read");
            expect(received == std::vector<Octets>{value}, info.name, "a write did not arrive unchanged");
        }
    });
}

// A value of another size is not a value of the type: it must neither replace
// the object's value nor reach the application.
void test_every_type_refuses_a_value_of_another_size(void)
{
    forEachType([](const DptInfo& info, GroupObjectIndex) {
        if (info.dpt.format.isVariable()) {
            return;
        }
        const bool compact = info.dpt.format.bits() <= 6u;
        const Octets value = pattern(info.dpt.format, false);
        const Octets answer = telegram(kDevice, 1, kResponse, value, compact);
        receive(telegram(kPeer, 1, kWrite, value, compact));
        expect(readBack() == answer, info.name, "wrong answer to a read");
        received.clear();

        Octets longer = value;
        longer.push_back(0x55);
        receive(telegram(kPeer, 1, kWrite, longer, false));
        expect(readBack() == answer, info.name, "a value that is too long changed the object");
        expect(received.empty(), info.name, "a value that is too long reached the application");
        if (value.size() > 1u) {
            received.clear();
            receive(telegram(kPeer, 1, kWrite, Octets(value.size() - 1u, 0x55), false));
            expect(readBack() == answer, info.name, "a value that is too short changed the object");
            expect(received.empty(), info.name, "a value that is too short reached the application");
        }
    });
}

// A text of variable length has the octets it needs; of one that is too long the
// receiver takes what it has room for.
void test_text_of_variable_length(void)
{
    const auto object = device->addGroupObject(GroupAddress(0, 1, 1), dpt::UTF8::descriptor, true, true, true, true);
    TEST_ASSERT_TRUE(device->groupObject(object)->set<dpt::UTF8>("hello").isOk());
    TEST_ASSERT_TRUE(readBack() == telegram(kDevice, 1, kResponse, {'h', 'e', 'l', 'l', 'o', 0}, false));

    receive(telegram(kPeer, 1, kWrite, {'h', 'i', 0}, false));
    TEST_ASSERT_TRUE(readBack() == telegram(kDevice, 1, kResponse, {'h', 'i', 0}, false));
    TEST_ASSERT_TRUE(device->groupObject(object)->get<dpt::UTF8>().value().view() == "hi");

    if constexpr (config::MAX_APDU_LENGTH > config::MAX_GROUP_OBJECT_PAYLOAD_BYTES + 2u) {
        received.clear();
        receive(telegram(kPeer, 1, kWrite, Octets(config::MAX_GROUP_OBJECT_PAYLOAD_BYTES + 1u, 'x'), false));
        TEST_ASSERT_TRUE(readBack() == telegram(kDevice, 1, kResponse,
                                                Octets(config::MAX_GROUP_OBJECT_PAYLOAD_BYTES, 'x'), false));
        TEST_ASSERT_EQUAL_UINT32(1u, received.size());
        TEST_ASSERT_TRUE(received[0] == Octets(config::MAX_GROUP_OBJECT_PAYLOAD_BYTES, 'x'));
        TEST_ASSERT_EQUAL_UINT32(config::MAX_GROUP_OBJECT_PAYLOAD_BYTES - 1u,
                                 device->groupObject(object)->get<dpt::UTF8>().value().size());
    }
}

// "Unused data bits shall be set to zero" (03/03/07 §3.1.3); a sender that does
// not must not make this device repeat them.
void test_unused_bits_are_dropped_on_reception(void)
{
    forEachType([](const DptInfo& info, GroupObjectIndex) {
        if (info.dpt.format.bits() >= 8u) {
            return;
        }
        const Octets widest = pattern(info.dpt.format, true);
        for (const bool compact : {true, false}) {
            const Octets dirty{compact ? uint8_t{0x3F} : uint8_t{0xFF}};
            received.clear();
            receive(telegram(kPeer, 1, kWrite, dirty, compact));
            expect(readBack() == telegram(kDevice, 1, kResponse, widest, true), info.name,
                   "unused bits were sent on");
            expect(received == std::vector<Octets>{widest}, info.name, "unused bits reached the application");
        }
    });
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_every_type_is_sent_in_its_form);
    RUN_TEST(test_every_type_is_received_and_answered);
    RUN_TEST(test_every_type_refuses_a_value_of_another_size);
    RUN_TEST(test_text_of_variable_length);
    RUN_TEST(test_unused_bits_are_dropped_on_reception);
    return UNITY_END();
}
