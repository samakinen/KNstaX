// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

// The storage of a generic (reference) interface object: room set aside per
// property when the object is built, values written in parts, a refused write
// changing nothing.

#include "unity.h"

#include "knx/objects/generic_interface_object.hpp"
#include "knx/objects/interface_object_manager.hpp"

#include <array>
#include <cstdint>
#include <vector>

using knx::InterfaceObjectInstance;
using knx::InterfaceObjectType;
using knx::application::PropertyID;
using knx::objects::GenericInterfaceObject;
using knx::objects::InterfaceObjectManager;

namespace {

/// PID_FRIENDLY_NAME: 30 octets.
constexpr auto kFriendlyName = static_cast<PropertyID>(76);
/// PID_PASSWORD_HASHES: eight 16-octet elements.
constexpr auto kPasswordHashes = static_cast<PropertyID>(93);

struct Fixture {
    GenericInterfaceObject object{InterfaceObjectType::knxNetIpParameter()};
    InterfaceObjectManager manager;

    Fixture()
    {
        TEST_ASSERT_TRUE(manager.init(false).isOk());
        TEST_ASSERT_TRUE(manager.registerReferenceObject(object).isOk());
    }

    knx::util::Result<void> write(PropertyID pid, uint16_t start, const std::vector<uint8_t>& data)
    {
        return manager.writeProperty(InterfaceObjectType::knxNetIpParameter(), InterfaceObjectInstance(1), pid,
                                     start, data);
    }
};

} // namespace

void setUp(void) {}
void tearDown(void) {}

void test_a_value_written_in_parts_reads_back_whole(void)
{
    Fixture f;
    TEST_ASSERT_TRUE(f.write(kFriendlyName, 1, std::vector<uint8_t>(10, 'a')).isOk());
    TEST_ASSERT_TRUE(f.write(kFriendlyName, 11, std::vector<uint8_t>(5, 'b')).isOk());
    const auto value = f.object.propertyValue(kFriendlyName);
    TEST_ASSERT_EQUAL_UINT32(15, value.size());
    TEST_ASSERT_EQUAL_UINT8('a', value[9]);
    TEST_ASSERT_EQUAL_UINT8('b', value[10]);

    knx::application::PropertyServiceDataBuffer read;
    TEST_ASSERT_TRUE(f.manager.readProperty(InterfaceObjectType::knxNetIpParameter(), InterfaceObjectInstance(1),
                                            kFriendlyName, 10, 2, read)
                         .isOk());
    TEST_ASSERT_EQUAL_UINT32(2, read.size());
    TEST_ASSERT_EQUAL_UINT8('a', read[0]);
    TEST_ASSERT_EQUAL_UINT8('b', read[1]);
}

void test_writes_past_the_value_or_the_capacity_are_refused(void)
{
    Fixture f;
    TEST_ASSERT_TRUE(f.write(kFriendlyName, 1, std::vector<uint8_t>(4, 'x')).isOk());
    // A gap after the current value.
    TEST_ASSERT_TRUE(f.write(kFriendlyName, 10, {'y'}).isError());
    // More than the 30 octets declared.
    TEST_ASSERT_TRUE(f.write(kFriendlyName, 1, std::vector<uint8_t>(31, 'z')).isError());
    TEST_ASSERT_EQUAL_UINT32(4, f.object.propertyValue(kFriendlyName).size());
    TEST_ASSERT_TRUE(f.object.setPropertyValue(kFriendlyName, std::vector<uint8_t>(31, 0)).isError());
}

void test_a_refused_write_leaves_the_value_unchanged(void)
{
    Fixture f;
    TEST_ASSERT_TRUE(f.write(kFriendlyName, 1, {'o', 'l', 'd'}).isOk());
    f.object.setWriteValidator([](PropertyID, std::span<const uint8_t> value) -> knx::util::Result<void> {
        if (value.size() > 3) return knx::util::ErrorCode::InvalidParameter;
        return knx::util::Result<void>::ok();
    });
    TEST_ASSERT_TRUE(f.write(kFriendlyName, 3, {'n', 'e', 'w'}).isError());
    const auto value = f.object.propertyValue(kFriendlyName);
    TEST_ASSERT_EQUAL_UINT32(3, value.size());
    TEST_ASSERT_EQUAL_UINT8('d', value[2]);
}

void test_the_observer_sees_the_value_before_and_after(void)
{
    Fixture f;
    TEST_ASSERT_TRUE(f.write(kFriendlyName, 1, {'a', 'b'}).isOk());
    std::vector<uint8_t> before;
    std::vector<uint8_t> after;
    f.object.setWriteObserver([&](PropertyID, std::span<const uint8_t> previous, std::span<const uint8_t> value) {
        before.assign(previous.begin(), previous.end());
        after.assign(value.begin(), value.end());
    });
    TEST_ASSERT_TRUE(f.write(kFriendlyName, 2, {'c', 'd'}).isOk());
    TEST_ASSERT_TRUE((before == std::vector<uint8_t>{'a', 'b'}));
    TEST_ASSERT_TRUE((after == std::vector<uint8_t>{'a', 'c', 'd'}));
}

void test_copy_property_value_needs_no_allocation_and_reports_its_length(void)
{
    Fixture f;
    std::vector<uint8_t> hashes(32, 0x11);
    TEST_ASSERT_TRUE(f.object.setPropertyValue(kPasswordHashes, hashes).isOk());
    std::array<uint8_t, 128> out{};
    const auto copied = f.object.copyPropertyValue(kPasswordHashes, out);
    TEST_ASSERT_TRUE(copied.isOk());
    TEST_ASSERT_EQUAL_UINT32(32, copied.value());
    std::array<uint8_t, 16> small{};
    TEST_ASSERT_TRUE(f.object.copyPropertyValue(kPasswordHashes, small).isError());
    TEST_ASSERT_TRUE(f.object.copyPropertyValue(static_cast<PropertyID>(250), out).isError());
    // The eight declared elements fit; a ninth does not.
    TEST_ASSERT_TRUE(f.object.setPropertyValue(kPasswordHashes, std::vector<uint8_t>(128, 0)).isOk());
    TEST_ASSERT_TRUE(f.object.setPropertyValue(kPasswordHashes, std::vector<uint8_t>(144, 0)).isError());
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_a_value_written_in_parts_reads_back_whole);
    RUN_TEST(test_writes_past_the_value_or_the_capacity_are_refused);
    RUN_TEST(test_a_refused_write_leaves_the_value_unchanged);
    RUN_TEST(test_the_observer_sees_the_value_before_and_after);
    RUN_TEST(test_copy_property_value_needs_no_allocation_and_reports_its_length);
    return UNITY_END();
}
