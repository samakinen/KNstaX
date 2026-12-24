// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file test_product_interface_objects.cpp
 * @brief Interface objects a product adds, seen from the bus and after a restart
 *
 * Everything goes through a started device: requests are telegrams, and a
 * restart is a second device on the same storage.
 */

#include "unity.h"

#include "knx/bau/bau.hpp"
#include "knx/datalink/frame_codec.hpp"
#include "knx/objects/interface_object_manager.hpp"
#include "knx/objects/object_persistence.hpp"
#include "knx/platform/linux_platform.hpp"

#include "../mocks/mock_physical_layer.hpp"

#include <array>
#include <filesystem>
#include <initializer_list>
#include <memory>
#include <optional>
#include <vector>

using namespace knx;
using namespace knx::objects;
using application::PropertyDataType;
using application::PropertyID;

namespace {

constexpr uint16_t kMeterType = 50'001;
constexpr auto kPidLimit = static_cast<PropertyID>(201);    // persisted, read/write
constexpr auto kPidTotal = static_cast<PropertyID>(202);    // persisted, read only on the bus
constexpr auto kPidHistory = static_cast<PropertyID>(203);  // persisted, variable length
constexpr auto kPidService = static_cast<PropertyID>(204);  // level 1 to write, not persisted
constexpr auto kPidReset = static_cast<PropertyID>(205);    // function property

class Meter final : public ProductInterfaceObject {
public:
    explicit Meter(uint8_t slot) : _slot(slot) {}

    uint16_t limit{100};
    uint32_t total{0};
    std::vector<uint8_t> history;
    uint8_t service{0};
    std::optional<application::EraseCode> reset;

    void count(uint32_t amount)
    {
        total += amount;
        persistedValueChanged();
    }

    InterfaceObjectType objectType() const override { return InterfaceObjectType(kMeterType); }
    KernelBinding kernelBinding() const override
    {
        return {kProperties.data(), kProperties.size(), {const_cast<Meter*>(this)}};
    }
    uint8_t persistenceSlot() const override { return _slot; }
    PropertyDatapointType datapointType(PropertyID id) const override
    {
        return id == kPidTotal ? PropertyDatapointType{13, 10} : PropertyDatapointType{};
    }
    void onMasterReset(application::EraseCode code) override
    {
        reset = code;
        if (code == application::EraseCode::FactoryReset) {
            limit = 100;
            total = 0;
            history.clear();
        }
    }
#if KNX_FEATURE_FUNCTION_PROPERTIES
    util::Result<application::FunctionPropertyResult> invokeFunctionProperty(
        const IndividualAddress&, const application::FunctionPropertyRequest& request) override
    {
        if (request.propertyId != kPidReset) {
            return util::ErrorCode::OperationNotSupported;
        }
        if (request.invocation == application::FunctionPropertyInvocation::Command) {
            total = 0;
        }
        application::FunctionPropertyResult result;
        (void)result.data.push_back(_slot);
        return result;
    }
#endif

private:
    static constexpr ScalarPropertyData<Meter, uint16_t> kLimit{
        [](const Meter& m) { return util::Result<uint16_t>(m.limit); },
        [](Meter& m, const uint16_t& v) {
            if (v > 1000) {
                return util::Result<void>::err(util::ErrorCode::InvalidParameter);
            }
            m.limit = v;
            return util::Result<void>::ok();
        }};
    static constexpr ScalarPropertyData<Meter, uint32_t> kTotal{
        [](const Meter& m) { return util::Result<uint32_t>(m.total); },
        [](Meter& m, const uint32_t& v) { m.total = v; return util::Result<void>::ok(); }};
    static constexpr ScalarPropertyData<Meter, uint8_t> kService{
        [](const Meter& m) { return util::Result<uint8_t>(m.service); },
        [](Meter& m, const uint8_t& v) { m.service = v; return util::Result<void>::ok(); }};

    static constexpr PropertyHandler historyProperty()
    {
        PropertyHandler handler{};
        handler.id = kPidHistory;
        handler.type = PropertyDataType::UnsignedChar;
        handler.capability = PropertyCapability::ReadWrite;
        handler.maxElements = 40;
        handler.read = [](const PropertyContext& context, DomainIndex start, uint16_t count, util::ByteWriter& out,
                          const void*) {
            const auto& history = static_cast<const Meter*>(context.domain)->history;
            for (uint16_t i = 0; i < count; ++i) {
                if (start.value + i >= history.size() || out.u8(history[start.value + i]).isError()) {
                    return util::Result<void>::err(util::ErrorCode::InvalidParameter);
                }
            }
            return util::Result<void>::ok();
        };
        handler.write = [](const PropertyContext& context, DomainIndex start, uint16_t count, util::ByteReader& in,
                           const void*) {
            auto& history = static_cast<Meter*>(context.domain)->history;
            if (history.size() < size_t{start.value} + count) {
                history.resize(size_t{start.value} + count);
            }
            for (uint16_t i = 0; i < count; ++i) {
                history[start.value + i] = in.u8().value();
            }
            return util::Result<void>::ok();
        };
        handler.count = [](const PropertyContext& context, const void*) {
            return util::Result<uint16_t>(
                static_cast<uint16_t>(static_cast<const Meter*>(context.domain)->history.size()));
        };
        handler.resize = [](const PropertyContext& context, uint16_t count, const void*) {
            static_cast<Meter*>(context.domain)->history.resize(count);
            return util::Result<void>::ok();
        };
        return handler;
    }

    static const std::array<PropertyHandler, 6> kProperties;
    uint8_t _slot;
};

constexpr std::array<PropertyHandler, 6> Meter::kProperties{
    objectTypeProperty<kMeterType>(),
    persistedProperty(ScalarProperty<Meter, uint16_t>::make(kPidLimit, PropertyDataType::UnsignedInt,
                                                            PropertyCapability::ReadWrite, &kLimit)),
    persistedProperty(ScalarProperty<Meter, uint32_t>::make(kPidTotal, PropertyDataType::UnsignedLong,
                                                            PropertyCapability::ReadWrite, &kTotal),
                      PropertyCapability::ReadOnly),
    persistedProperty(historyProperty()),
    withAccessLevels(ScalarProperty<Meter, uint8_t>::make(kPidService, PropertyDataType::UnsignedChar,
                                                          PropertyCapability::ReadWrite, &kService),
                     3, 1),
    FunctionProperty::make(kPidReset),
};

/// An object with only its type, or nothing at all.
class Bare final : public ProductInterfaceObject {
public:
    Bare(uint16_t type, const PropertyHandler* handlers, size_t count) : _type(type), _binding{handlers, count, {}} {}
    InterfaceObjectType objectType() const override { return InterfaceObjectType(_type); }
    KernelBinding kernelBinding() const override { return _binding; }

private:
    uint16_t _type;
    KernelBinding _binding;
};
constexpr PropertyHandler kBareProperties[] = {objectTypeProperty<60'000>()};

/// The host platform's restart() ends the process.
class Platform final : public platform::LinuxPlatform {
public:
    int restarts{0};
    void restart() override { ++restarts; }
};

struct Device {
    Platform platform;
    test::MockPhysicalLayer* physical;
    std::unique_ptr<bau::BusAccessUnit> bau;

    Device()
    {
        auto owned = std::make_unique<test::MockPhysicalLayer>();
        physical = owned.get();
        bau = std::make_unique<bau::BusAccessUnit>(platform, test::createTp1TestStackPort(platform, std::move(owned)));
    }
    ~Device() { bau->close(); }

    util::Result<void> add(ProductInterfaceObject& object) { return bau->management().addInterfaceObject(object); }
    void init() { TEST_ASSERT_TRUE(bau->init(IndividualAddress(1, 1, 10)).isOk()); }

    /// Send an APDU (from the APCI on, connectionless) and return the APDU of
    /// the answer; empty when there is none.
    std::vector<uint8_t> request(std::initializer_list<uint8_t> apdu)
    {
        std::vector<uint8_t> frame{0x88, 0x11, 0x0B, 0x11, 0x0A, static_cast<uint8_t>(0x60 + apdu.size() - 1)};
        frame.insert(frame.end(), apdu);
        frame.push_back(datalink::FrameCodec::calculateChecksum(frame));
        std::vector<uint8_t> sent;
        while (physical->getSentFrame(sent, 0)) {
        }
        physical->injectFrame(frame);
        for (int attempt = 0; attempt < 100; ++attempt) {
            bau->loop();
            if (physical->getSentFrame(sent, 5)) {
                // An answer that is too long for a standard frame comes in an
                // extended one, whose header has one octet more.
                const size_t header = (sent[0] & 0x80) != 0 ? 6 : 7;
                return {sent.begin() + static_cast<std::ptrdiff_t>(header), sent.end() - 1};
            }
        }
        return {};
    }

    /// The index of a meter, found as ETS finds it: PID_OBJECT_TYPE by index.
    uint8_t meterIndex(int instance)
    {
        for (uint8_t index = 0; index < 32; ++index) {
            const auto answer = request({0x03, 0xD5, index, 1, 0x10, 0x01});
            if (answer.size() == 8 && ((answer[6] << 8) | answer[7]) == kMeterType && --instance == 0) {
                return index;
            }
        }
        TEST_FAIL_MESSAGE("no such meter");
        return 0;
    }
};

void assertOctets(std::initializer_list<uint8_t> expected, const std::vector<uint8_t>& actual)
{
    TEST_ASSERT_EQUAL_UINT32(expected.size(), actual.size());
    TEST_ASSERT_EQUAL_MEMORY(expected.begin(), actual.data(), expected.size());
}

constexpr uint8_t hi(uint16_t v) { return static_cast<uint8_t>(v >> 8); }
constexpr uint8_t lo(uint16_t v) { return static_cast<uint8_t>(v & 0xFF); }

}  // namespace

void setUp(void)
{
    std::error_code ec;
    (void)std::filesystem::remove_all(persistenceNamespaceDir("knx_objects"), ec);
}
void tearDown(void) {}

void test_the_core_objects_keep_the_indices_ets_assumes(void)
{
    Meter meter(0);
    Device device;
    TEST_ASSERT_TRUE(device.add(meter).isOk());
    device.init();
    const uint16_t expected[] = {0, 1, 2, 9, 3};
    for (uint8_t index = 0; index < 5; ++index) {
        assertOctets({0x03, 0xD6, index, 1, 0x10, 0x01, 0, static_cast<uint8_t>(expected[index])},
                     device.request({0x03, 0xD5, index, 1, 0x10, 0x01}));
    }
}

void test_classic_services_reach_the_object_by_index(void)
{
    Meter first(0);
    Meter second(1);
    Device device;
    TEST_ASSERT_TRUE(device.add(first).isOk());
    TEST_ASSERT_TRUE(device.add(second).isOk());
    device.init();

    const uint8_t one = device.meterIndex(1);
    const uint8_t two = device.meterIndex(2);
    TEST_ASSERT_EQUAL(one + 1, two);

    assertOctets({0x03, 0xD6, two, 201, 0x10, 0x01, 0x01, 0x2C}, device.request({0x03, 0xD7, two, 201, 0x10, 0x01, 0x01, 0x2C}));
    TEST_ASSERT_EQUAL(100, first.limit);
    TEST_ASSERT_EQUAL(300, second.limit);
    // The object refuses 1001: a negative response, and nothing changed.
    assertOctets({0x03, 0xD6, two, 201, 0x00, 0x01}, device.request({0x03, 0xD7, two, 201, 0x10, 0x01, 0x03, 0xE9}));
    TEST_ASSERT_EQUAL(300, second.limit);
    // Read only on the bus.
    assertOctets({0x03, 0xD6, one, 202, 0x00, 0x01}, device.request({0x03, 0xD7, one, 202, 0x10, 0x01, 0, 0, 0, 1}));
    TEST_ASSERT_EQUAL_UINT32(0u, first.total);
}

void test_extended_services_reach_the_object_by_instance(void)
{
    Meter first(0);
    Meter second(1);
    second.total = 0x01020304;
    Device device;
    TEST_ASSERT_TRUE(device.add(first).isOk());
    TEST_ASSERT_TRUE(device.add(second).isOk());
    device.init();

    // A_PropertyExtValue_Read of instance 2, PID 202.
    assertOctets({0x01, 0xCD, hi(kMeterType), lo(kMeterType), 0x00, 0x20, 202, 1, 0, 1, 1, 2, 3, 4},
                 device.request({0x01, 0xCC, hi(kMeterType), lo(kMeterType), 0x00, 0x20, 202, 1, 0, 1}));
    // There is no instance 3: E_ADDRESS_VOID or its like, and no value.
    const auto none = device.request({0x01, 0xCC, hi(kMeterType), lo(kMeterType), 0x00, 0x30, 202, 1, 0, 1});
    TEST_ASSERT_TRUE(none.size() >= 11 && none[7] == 0 && (none[10] & 0x80) != 0);
    // A_PropertyExtDescription_Read names the product's datapoint type, 13.010.
    // The answer is longer than the 15-octet APDU of the smallest devices.
    if (config::MAX_APDU_LENGTH > 15) {
        const auto description = device.request({0x01, 0xD2, hi(kMeterType), lo(kMeterType), 0x00, 0x20, 202, 0, 0});
        TEST_ASSERT_EQUAL_HEX8(0xD3, description.at(1));
        TEST_ASSERT_EQUAL(13, (description.at(9) << 8) | description.at(10));
        TEST_ASSERT_EQUAL(10, (description.at(11) << 8) | description.at(12));
    }
}

void test_the_description_and_io_list_include_the_object(void)
{
    Meter meter(0);
    Device device;
    TEST_ASSERT_TRUE(device.add(meter).isOk());
    device.init();
    const uint8_t index = device.meterIndex(1);

    // A_PropertyDescription_Read: PDT_UNSIGNED_CHAR writable, 1 element, levels 3/1.
    const auto writable = device.request({0x03, 0xD8, index, 204, 0});
    assertOctets({0x03, 0xD9, index, 204, 4, static_cast<uint8_t>(0x80 | static_cast<uint8_t>(PropertyDataType::UnsignedChar)),
                  0x00, 0x01, 0x31}, writable);
    // What cannot be written reports write level 0.
    TEST_ASSERT_EQUAL_HEX8(0x30, device.request({0x03, 0xD8, index, 202, 0}).at(8));

    // PID_IO_LIST (71) has one entry an object, at the object's index.
    const auto entry = static_cast<uint8_t>(index + 1);
    assertOctets({0x03, 0xD6, 0, 71, 0x10, entry, hi(kMeterType), lo(kMeterType)},
                 device.request({0x03, 0xD5, 0, 71, 0x10, entry}));
}

void test_access_levels_of_the_table_are_enforced(void)
{
    // What both service families ask, with a partner whose level is stated:
    // over the bus, a level other than 0 takes a connection and a set of keys.
    Meter meter(0);
    InterfaceObjectManager manager;
    TEST_ASSERT_TRUE(manager.init(false).isOk());
    TEST_ASSERT_TRUE(manager.registerProductObject(meter).isOk());
    uint8_t level = 1;
    application::PropertyGateway gateway;
    gateway.setBackend(&manager);
    gateway.setAccessLevelQuery([&level](const IndividualAddress&) { return level; });
    const auto index = gateway.findObject(kMeterType, 1);
    TEST_ASSERT_TRUE(index.has_value());
    const IndividualAddress partner(1, 1, 11);

    TEST_ASSERT_TRUE(gateway.authorize(partner, *index, 204, true).isOk());
    level = 2;
    TEST_ASSERT_TRUE(gateway.authorize(partner, *index, 204, true).error() == util::ErrorCode::AccessDenied);
    TEST_ASSERT_TRUE(gateway.authorize(partner, *index, 204, false).isOk());
    TEST_ASSERT_TRUE(gateway.authorize(partner, *index, 201, true).isOk());

#if KNX_FEATURE_FUNCTION_PROPERTIES
    // The levels of a function property hold too: PID 205 has 3/3.
    gateway.setFunctionPropertyHandler([&](const IndividualAddress& source,
                                           const application::FunctionPropertyRequest& request) {
        return meter.invokeFunctionProperty(source, request);
    });
    application::FunctionPropertyRequest request;
    request.objectIndex = *index;
    request.propertyId = kPidReset;
    request.invocation = application::FunctionPropertyInvocation::Command;
    level = 3;
    TEST_ASSERT_TRUE(gateway.invoke(partner, request).isOk());
    level = 4;
    TEST_ASSERT_TRUE(gateway.invoke(partner, request).error() == util::ErrorCode::AccessDenied);
#endif
}

void test_persisted_properties_come_back_whatever_the_order(void)
{
    {
        Meter first(3);
        Meter second(7);
        Device device;
        TEST_ASSERT_TRUE(device.add(first).isOk());
        TEST_ASSERT_TRUE(device.add(second).isOk());
        device.init();
        const uint8_t two = device.meterIndex(2);
        TEST_ASSERT_EQUAL_HEX8(0x10, device.request({0x03, 0xD7, two, 201, 0x10, 0x01, 0x01, 0x2C}).at(4));
        TEST_ASSERT_EQUAL_HEX8(0x30, device.request({0x03, 0xD7, two, 203, 0x30, 0x01, 9, 8, 7}).at(4));
        first.service = 5;  // not persisted
        device.bau->flushPendingPersistence();
        // Changed by the object itself, with nothing else to save.
        first.count(70'000);
        device.bau->flushPendingPersistence();
    }
    Meter first(3);
    Meter second(7);
    second.history.assign(12, 1);  // a default longer than what is stored
    Device device;
    TEST_ASSERT_TRUE(device.add(second).isOk());
    TEST_ASSERT_TRUE(device.add(first).isOk());
    device.init();
    TEST_ASSERT_EQUAL_UINT32(70'000u, first.total);
    TEST_ASSERT_EQUAL(100, first.limit);
    TEST_ASSERT_EQUAL(0, first.service);
    TEST_ASSERT_EQUAL(300, second.limit);
    assertOctets({9, 8, 7}, second.history);
}

#if KNX_FEATURE_FUNCTION_PROPERTIES
void test_function_property_runs_in_the_object(void)
{
    Meter first(0);
    Meter second(1);
    first.total = 5;
    second.total = 6;
    Device device;
    TEST_ASSERT_TRUE(device.add(first).isOk());
    TEST_ASSERT_TRUE(device.add(second).isOk());
    device.init();
    const uint8_t two = device.meterIndex(2);

    // Classic, by index: return code 0 and the slot as output.
    assertOctets({0x02, 0xC9, two, 205, 0x00, 1}, device.request({0x02, 0xC7, two, 205, 0x00}));
    TEST_ASSERT_EQUAL_UINT32(5u, first.total);
    TEST_ASSERT_EQUAL_UINT32(0u, second.total);
    // Extended, by instance.
    const auto extended = device.request({0x01, 0xD4, hi(kMeterType), lo(kMeterType), 0x00, 0x10, 205, 0x00});
    assertOctets({0x01, 0xD6, hi(kMeterType), lo(kMeterType), 0x00, 0x10, 205, 0x00, 0}, extended);
    TEST_ASSERT_EQUAL_UINT32(0u, first.total);
    // A value property is not a function: the answer has no return code.
    assertOctets({0x02, 0xC9, two, 201}, device.request({0x02, 0xC7, two, 201, 0x00}));
}
#endif

void test_factory_reset_reaches_the_object_and_is_stored(void)
{
    {
        Meter meter(0);
        Device device;
        TEST_ASSERT_TRUE(device.add(meter).isOk());
        device.init();
        meter.limit = 300;
        meter.history = {1, 2, 3};
        meter.count(9);
        device.bau->flushPendingPersistence();
        TEST_ASSERT_TRUE(device.bau->management().factoryReset().isOk());
        TEST_ASSERT_EQUAL(1, device.platform.restarts);
        TEST_ASSERT_TRUE(meter.reset == application::EraseCode::FactoryReset);
    }
    Meter meter(0);
    Device device;
    TEST_ASSERT_TRUE(device.add(meter).isOk());
    device.init();
    TEST_ASSERT_EQUAL(100, meter.limit);
    TEST_ASSERT_EQUAL_UINT32(0u, meter.total);
    TEST_ASSERT_TRUE(meter.history.empty());
}

void test_mistakes_are_refused_when_the_object_is_added(void)
{
    // Declared before the device: they have to outlive it.
    std::vector<std::unique_ptr<Bare>> others;
    Bare standardType(9, kBareProperties, 1);
    Bare noProperties(60'000, nullptr, 0);
    Meter noSlot(ProductInterfaceObject::kNoPersistenceSlot);
    Meter meter(4);
    Meter sameSlot(4);
    Bare oneTooMany(60'000, kBareProperties, 1);
    Device device;
    TEST_ASSERT_TRUE(device.add(standardType).error() == util::ErrorCode::InvalidParameter);
    TEST_ASSERT_TRUE(device.add(noProperties).error() == util::ErrorCode::InvalidParameter);
    TEST_ASSERT_TRUE(device.add(noSlot).error() == util::ErrorCode::InvalidParameter);
    TEST_ASSERT_TRUE(device.add(meter).isOk());
    TEST_ASSERT_TRUE(device.add(meter).error() == util::ErrorCode::InvalidParameter);
    TEST_ASSERT_TRUE(device.add(sameSlot).error() == util::ErrorCode::InvalidParameter);

    for (int i = 1; i < config::PRODUCT_INTERFACE_OBJECTS; ++i) {
        others.push_back(std::make_unique<Bare>(60'000, kBareProperties, 1));
        TEST_ASSERT_TRUE(device.add(*others.back()).isOk());
    }
    TEST_ASSERT_TRUE(device.add(oneTooMany).error() == util::ErrorCode::ResourceUnavailable);
    device.init();
    TEST_ASSERT_TRUE(device.add(oneTooMany).error() == util::ErrorCode::AlreadyInitialized);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_the_core_objects_keep_the_indices_ets_assumes);
    RUN_TEST(test_classic_services_reach_the_object_by_index);
    RUN_TEST(test_extended_services_reach_the_object_by_instance);
    RUN_TEST(test_the_description_and_io_list_include_the_object);
    RUN_TEST(test_access_levels_of_the_table_are_enforced);
    RUN_TEST(test_persisted_properties_come_back_whatever_the_order);
#if KNX_FEATURE_FUNCTION_PROPERTIES
    RUN_TEST(test_function_property_runs_in_the_object);
#endif
    RUN_TEST(test_factory_reset_reaches_the_object_and_is_stored);
    RUN_TEST(test_mistakes_are_refused_when_the_object_is_added);
    return UNITY_END();
}
