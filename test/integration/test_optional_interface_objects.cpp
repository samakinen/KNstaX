// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file test_optional_interface_objects.cpp
 * @brief KNX_ENABLE_REFERENCE_OBJECTS, on and off, seen from a started device
 *
 * On, a product can declare any of the standard's optional interface objects.
 * Off (a TP1 end device), the device has the objects every device has and no
 * others, and nothing else about it changes. What a product that declares one
 * anyway is told is in test/compile_fail/reference_objects_off.cpp.
 */

#include "unity.h"

#include "knx/bau/bau.hpp"
#include "knx/objects/interface_object_manager.hpp"
#include "knx/objects/object_persistence.hpp"
#include "knx/platform/linux_platform.hpp"
#include "knx/types.hpp"

#include "../mocks/mock_physical_layer.hpp"

#include <array>
#include <filesystem>
#include <memory>

using namespace knx;

namespace {

constexpr auto kPidObjectType = application::PropertyID::ObjectType;

struct Device {
    std::unique_ptr<platform::LinuxPlatform> platform = std::make_unique<platform::LinuxPlatform>();
    std::unique_ptr<bau::BusAccessUnit> bau;

    Device()
    {
        auto stackPort = test::createTp1TestStackPort(*platform, std::make_unique<test::MockPhysicalLayer>());
        bau = std::make_unique<bau::BusAccessUnit>(*platform, std::move(stackPort));
    }
    ~Device() { bau->close(); }

    void init() { TEST_ASSERT_TRUE(bau->init(IndividualAddress(1, 1, 10)).isOk()); }

    /// Whether the device answers PID_OBJECT_TYPE for @p type, with that type.
    bool has(InterfaceObjectType type)
    {
        std::array<uint8_t, 2> value{};
        const auto read = bau->readProperty(type, InterfaceObjectInstance(1), kPidObjectType, 1, 1, value);
        return read.isOk() && read.value() == 2u && ((value[0] << 8) | value[1]) == type.value();
    }
};

}  // namespace

void setUp(void)
{
    std::error_code ec;
    (void)std::filesystem::remove_all(objects::persistenceNamespaceDir("knx_objects"), ec);
}
void tearDown(void) {}

void test_every_device_has_the_core_objects(void)
{
    Device device;
    device.init();
    for (const auto type : {InterfaceObjectType::device(), InterfaceObjectType::addressTable(),
                            InterfaceObjectType::associationTable(), InterfaceObjectType::applicationProgram(),
                            InterfaceObjectType::groupObjectTable()}) {
        TEST_ASSERT_TRUE(device.has(type));
    }
    TEST_ASSERT_FALSE(device.has(InterfaceObjectType::textCatalogue()));
    TEST_ASSERT_EQUAL(KNX_FEATURE_NETIP != 0, device.has(InterfaceObjectType::knxNetIpParameter()));
}

#if KNX_FEATURE_REFERENCE_OBJECTS

void test_a_declared_object_exists_and_holds_its_values(void)
{
    constexpr auto kType = InterfaceObjectType::textCatalogue();
    constexpr auto kActiveLocale = static_cast<application::PropertyID>(53);
    Device device;
    // Declared twice, and beside a type every device has: one object results.
    device.bau->management().setReferenceInterfaceObjectTypes({kType, kType, InterfaceObjectType::device()});
    device.init();
    TEST_ASSERT_TRUE(device.has(kType));
    const auto& types = device.bau->management().referenceInterfaceObjectTypes();
    TEST_ASSERT_EQUAL_UINT32(1u + (KNX_FEATURE_NETIP ? 1u : 0u), static_cast<uint32_t>(types.size()));

    const std::array<uint8_t, 4> locale{'e', 'n', 'G', 'B'};
    TEST_ASSERT_TRUE(device.bau->management().setReferenceObjectProperty(kType, kActiveLocale, locale).isOk());
    std::array<uint8_t, 4> read{};
    TEST_ASSERT_TRUE(device.bau->readProperty(kType, InterfaceObjectInstance(1), kActiveLocale, 1, 1, read).isOk());
    TEST_ASSERT_EQUAL_MEMORY(locale.data(), read.data(), locale.size());
}

#else

void test_without_the_feature_there_is_room_for_the_core_objects_only(void)
{
    static_assert(objects::kReferenceObjectTypeCount == 0u);
    static_assert(objects::InterfaceObjectManager::kMaxInterfaceObjects
                  == objects::InterfaceObjectManager::kCoreObjectCount);
    Device device;
    device.init();
    for (uint16_t type = 5; type <= 21; ++type) {
        if (InterfaceObjectType(type) == InterfaceObjectType::groupObjectTable()
            || (KNX_SECURE_ENABLED && InterfaceObjectType(type) == InterfaceObjectType::security())) {
            continue;
        }
        TEST_ASSERT_FALSE(device.has(InterfaceObjectType(type)));
    }
}

#endif

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_every_device_has_the_core_objects);
#if KNX_FEATURE_REFERENCE_OBJECTS
    RUN_TEST(test_a_declared_object_exists_and_holds_its_values);
#else
    RUN_TEST(test_without_the_feature_there_is_room_for_the_core_objects_only);
#endif
    return UNITY_END();
}
