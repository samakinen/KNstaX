// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file test_group_object_table.cpp
 * @brief Group Object Table Object tests
 */

#include "knx/config.hpp"
#include "unity.h"
#include "knx/objects/group_object_table_object.hpp"
#include "knx/objects/property_kernel.hpp"
#include "knx/application/group_object.hpp"
#include <memory>

using namespace knx;
using namespace knx::objects;

static util::Result<void> readGroupTableProperty(const GroupObjectTableObject& obj,
                                                 application::PropertyID id,
                                                 uint16_t elementCount,
                                                 std::vector<uint8_t>& out) {
    const auto binding = obj.kernelBinding();
    return readProperty(binding.handlers, binding.handlerCount, binding.context, id, 1, elementCount, out);
}

static util::Result<void> writeGroupTableProperty(GroupObjectTableObject& obj,
                                                  application::PropertyID id,
                                                  std::span<const uint8_t> value) {
    const auto binding = obj.kernelBinding();
    return writeProperty(binding.handlers, binding.handlerCount, binding.context, id, 1, value);
}

static util::Result<uint16_t> groupTableLength(const GroupObjectTableObject& obj, application::PropertyID id) {
    const auto binding = obj.kernelBinding();
    return propertyElementCount(binding.handlers, binding.handlerCount, binding.context, id);
}
using namespace knx::application;

namespace {
// Kernel describeProperty() with its result spread over out-parameters.
[[maybe_unused]] knx::util::Result<void> describeInto(const knx::objects::PropertyHandler* handlers,
                                                      size_t count,
                                                      knx::application::PropertyID propertyId,
                                                      knx::PropertyIndex propertyIndex,
                                                      knx::application::PropertyID& resolved,
                                                      knx::application::PropertyDataType& type,
                                                      uint16_t& maxElements,
                                                      knx::objects::PropertyCapability& capability)
{
    knx::objects::PropertyDescription description;
    const auto res = knx::objects::describeProperty(handlers, count, propertyId,
                                                    propertyIndex.value(), description);
    resolved = description.id;
    type = description.type;
    maxElements = description.maxElements;
    capability = description.capability;
    return res;
}
} // namespace

void setUp(void) {
    // Set up before each test
}

void tearDown(void) {
    // Clean up after each test
}

// === Construction Tests ===

void test_GroupObjectTable_DefaultConstruction() {
    GroupObjectTableObject table;
    
    TEST_ASSERT_EQUAL_UINT16(0, table.objectCount());
    TEST_ASSERT_EQUAL_UINT16(256, table.maxObjects());
    TEST_ASSERT_TRUE(table.isValid());
}

// === Object Management Tests ===

void test_GroupObjectTable_AddObject() {
    GroupObjectTableObject table;
    
    GroupObjectConfig config{};
    config.address = GroupAddress(1, 2, 3);
    config.dpt = application::dpt::Bit::descriptor;
    config.flags.read = true;
    config.flags.write = true;
    config.flags.transmit = false;
    config.flags.update = true;
    
    auto obj = std::make_unique<GroupObject>(config);
    GroupObjectIndex index = table.addGroupObject(std::move(obj));
    
    TEST_ASSERT_TRUE(index.isValid());
    TEST_ASSERT_EQUAL_UINT16(0, index.value());
    TEST_ASSERT_EQUAL_UINT16(1, table.objectCount());
}

void test_GroupObjectTable_AddNullObject() {
    GroupObjectTableObject table;
    
    GroupObjectIndex index = table.addGroupObject(nullptr);
    
    TEST_ASSERT_FALSE(index.isValid());
    TEST_ASSERT_EQUAL_UINT16(0, table.objectCount());
}

void test_GroupObjectTable_AddMultipleObjects() {
    GroupObjectTableObject table;
    
    for (uint16_t i = 0; i < 10; ++i) {
        GroupObjectConfig config{};
        config.address = GroupAddress(1, 2, i);
        config.dpt = application::dpt::Bit::descriptor;
        
        auto obj = std::make_unique<GroupObject>(config);
        GroupObjectIndex index = table.addGroupObject(std::move(obj));
        
        TEST_ASSERT_EQUAL_UINT16(i, index.value());
    }
    
    TEST_ASSERT_EQUAL_UINT16(10, table.objectCount());
}

void test_GroupObjectTable_GetObject() {
    GroupObjectTableObject table;
    
    GroupObjectConfig config{};
    config.address = GroupAddress(1, 2, 3);
    config.dpt = application::dpt::Bit::descriptor;
    
    auto obj = std::make_unique<GroupObject>(config);
    GroupObjectIndex index = table.addGroupObject(std::move(obj));
    
    auto* retrieved = table.getGroupObject(index);
    TEST_ASSERT_NOT_NULL(retrieved);
    TEST_ASSERT_EQUAL_UINT16(GroupAddress(1, 2, 3).raw, retrieved->getAddress().raw);
}

void test_GroupObjectTable_GetObjectInvalidIndex() {
    GroupObjectTableObject table;
    
    auto* obj = table.getGroupObject(GroupObjectIndex(0));
    TEST_ASSERT_NULL(obj);
    
    obj = table.getGroupObject(GroupObjectIndex(100));
    TEST_ASSERT_NULL(obj);
}

void test_GroupObjectTable_RemoveObject() {
    GroupObjectTableObject table;
    
    // Add 3 objects
    for (uint16_t i = 0; i < 3; ++i) {
        GroupObjectConfig config{};
        config.address = GroupAddress(1, 2, i);
        auto obj = std::make_unique<GroupObject>(config);
        table.addGroupObject(std::move(obj));
    }
    
    TEST_ASSERT_EQUAL_UINT16(3, table.objectCount());
    
    // Remove middle object
    TEST_ASSERT_TRUE(table.removeObject(GroupObjectIndex(1)).isOk());
    TEST_ASSERT_EQUAL_UINT16(2, table.objectCount());
}

void test_GroupObjectTable_RemoveInvalidIndex() {
    GroupObjectTableObject table;
    
    TEST_ASSERT_FALSE(table.removeObject(GroupObjectIndex(0)).isOk());
    
    TEST_ASSERT_FALSE(table.removeObject(GroupObjectIndex(100)).isOk());
}

void test_GroupObjectTable_ClearObjects() {
    GroupObjectTableObject table;
    
    // Add objects
    for (uint16_t i = 0; i < 5; ++i) {
        GroupObjectConfig config{};
        config.address = GroupAddress(1, 2, i);
        auto obj = std::make_unique<GroupObject>(config);
        table.addGroupObject(std::move(obj));
    }
    
    TEST_ASSERT_EQUAL_UINT16(5, table.objectCount());
    
    table.clear();
    TEST_ASSERT_EQUAL_UINT16(0, table.objectCount());
}

// === Address-Based Access Tests ===

void test_GroupObjectTable_FindAllByAddress() {
    GroupObjectTableObject table;
    
    GroupAddress target(1, 2, 3);
    
    // Add 3 objects with same address
    for (int i = 0; i < 3; ++i) {
        GroupObjectConfig config{};
        config.address = target;
        auto obj = std::make_unique<GroupObject>(config);
        table.addGroupObject(std::move(obj));
    }
    
    // Add 1 object with different address
    GroupObjectConfig config{};
    config.address = GroupAddress(5, 6, 7);
    auto obj = std::make_unique<GroupObject>(config);
    table.addGroupObject(std::move(obj));
    
    auto sizeRes = table.findAllByAddress(target, {});
    TEST_ASSERT_TRUE(sizeRes.isOk());
    TEST_ASSERT_EQUAL_UINT32(3, sizeRes.value());

    GroupObjectIndex tooSmall[2]{};
    auto smallRes = table.findAllByAddress(target, tooSmall);
    TEST_ASSERT_TRUE(smallRes.isError());
    TEST_ASSERT_EQUAL(static_cast<int>(util::ErrorCode::BufferTooSmall), static_cast<int>(smallRes.error()));

    GroupObjectIndex indices[3]{};
    auto indicesRes = table.findAllByAddress(target, indices);
    TEST_ASSERT_TRUE(indicesRes.isOk());
    TEST_ASSERT_EQUAL_UINT32(3, indicesRes.value());
    TEST_ASSERT_EQUAL_UINT16(0, indices[0].value());
    TEST_ASSERT_EQUAL_UINT16(1, indices[1].value());
    TEST_ASSERT_EQUAL_UINT16(2, indices[2].value());
}

// === Bulk Operations Tests ===

void test_GroupObjectTable_LoadTable() {
    GroupObjectTableObject table;
    
    std::vector<std::unique_ptr<GroupObject>> objects;
    for (uint16_t i = 0; i < 5; ++i) {
        GroupObjectConfig config{};
        config.address = GroupAddress(1, 2, i);
        objects.push_back(std::make_unique<GroupObject>(config));
    }
    
    TEST_ASSERT_TRUE(table.loadTable(std::move(objects)).isOk());
    TEST_ASSERT_EQUAL_UINT16(5, table.objectCount());
}

void test_GroupObjectTable_LoadTableTooMany() {
    GroupObjectTableObject table;
    
    std::vector<std::unique_ptr<GroupObject>> objects;
    for (uint16_t i = 0; i < 300; ++i) {
        GroupObjectConfig config{};
        config.address = GroupAddress(1, 2, i % 256);
        objects.push_back(std::make_unique<GroupObject>(config));
    }
    
    TEST_ASSERT_FALSE(table.loadTable(std::move(objects)).isOk());
}

void test_GroupObjectTable_Reserve() {
    GroupObjectTableObject table;
    
    // Should not crash
    table.reserve(100);
    table.reserve(256);
    table.reserve(300); // Over max, should be capped
    
    TEST_ASSERT_EQUAL_UINT16(0, table.objectCount());
}

// === Property Access Tests ===

void test_GroupObjectTable_PropertyAccess_ObjectType() {
    GroupObjectTableObject table;
    std::vector<uint8_t> value;
    
    TEST_ASSERT_TRUE(readGroupTableProperty(table,
                                            static_cast<application::PropertyID>(GroupObjectTableProperty::ObjectType),
                                            1,
                                            value)
                         .isOk());
    TEST_ASSERT_EQUAL_UINT16(2, value.size());
    TEST_ASSERT_EQUAL_UINT8(0x00, value[0]);
    TEST_ASSERT_EQUAL_UINT8(0x09, value[1]); // Interface Object Type 9
}

void test_GroupObjectTable_PropertyAccess_TableSize() {
    GroupObjectTableObject table;
    
    // Add 3 objects
    for (uint16_t i = 0; i < 3; ++i) {
        GroupObjectConfig config{};
        config.address = GroupAddress(1, 2, i);
        auto obj = std::make_unique<GroupObject>(config);
        table.addGroupObject(std::move(obj));
    }
    
    // Non-standard PID 8 (TableSize) was removed from the table objects; a
    // read of it must now fail cleanly instead of answering.
    std::vector<uint8_t> value;
    TEST_ASSERT_FALSE(readGroupTableProperty(table,
                                             static_cast<application::PropertyID>(8),
                                             1,
                                             value)
                          .isOk());
}

void test_GroupObjectTable_PropertyAccess_TableData() {
    GroupObjectTableObject table;

    // Two DPT 1 objects with distinguishable flag sets.
    GroupObjectConfig first{};
    first.address = GroupAddress(1, 2, 0);
    first.dpt = application::dpt::Bit::descriptor;
    first.flags.communication = true;
    first.flags.write = true;
    first.flags.priority = Priority::Low;
    table.addGroupObject(std::make_unique<GroupObject>(first));

    GroupObjectConfig second{};
    second.address = GroupAddress(1, 2, 1);
    second.dpt = application::dpt::Bit::descriptor;
    second.flags.communication = true;
    second.flags.read = true;
    second.flags.transmit = true;
    second.flags.readOnInit = true;
    second.flags.priority = Priority::Urgent;
    table.addGroupObject(std::make_unique<GroupObject>(second));

    // 03/05/01 §4.18.6.2.4, Table 86: PID_TABLE is PDT_GENERIC_02[]; element 0
    // is the length (the number of Group Objects) and element n is the 2-octet
    // Group Object Descriptor of Group Object n.
    const auto length = groupTableLength(table, static_cast<application::PropertyID>(GroupObjectTableProperty::TableData));
    TEST_ASSERT_TRUE(length.isOk());
    TEST_ASSERT_EQUAL_UINT16(2u, length.value());

    std::vector<uint8_t> value;
    TEST_ASSERT_TRUE(readGroupTableProperty(table,
                                            static_cast<application::PropertyID>(GroupObjectTableProperty::TableData),
                                            2,
                                            value)
                         .isOk());
    TEST_ASSERT_EQUAL(4u, value.size());

    // Table 87 bit layout: U(15) T(14) I(13) W(12) R(11) C(10) prio(9..8) type(7..0).
    // DPT 1 is 1 bit wide → Value Field Type code 0 (Table 53).
    const uint16_t d0 = static_cast<uint16_t>((value[0] << 8) | value[1]);
    TEST_ASSERT_EQUAL(0x1400u | (static_cast<uint16_t>(Priority::Low) << 8),
                      d0);  // C + W, priority Low, type 0

    const uint16_t d1 = static_cast<uint16_t>((value[2] << 8) | value[3]);
    TEST_ASSERT_EQUAL(0x6C00u | (static_cast<uint16_t>(Priority::Urgent) << 8),
                      d1);  // T + I + R + C, priority Urgent, type 0

    // Past the current length there is no descriptor to read.
    TEST_ASSERT_FALSE(readGroupTableProperty(table,
                                             static_cast<application::PropertyID>(GroupObjectTableProperty::TableData),
                                             3,
                                             value)
                          .isOk());
}

// 03/05/01 §4.18.6.2.4: PID_TABLE (23) is the Group Object Table property,
// PDT_GENERIC_02, writeable ("Writing shall only have effect in the load state
// Loading"), with a maximum length fixed in the device.
void test_GroupObjectTable_TableDescriptionMatchesSpec() {
    GroupObjectTableObject table;
    const auto binding = table.kernelBinding();

    application::PropertyID resolved{};
    application::PropertyDataType type{};
    uint16_t maxElements = 0;
    PropertyCapability capability = PropertyCapability::ReadOnly;
    TEST_ASSERT_TRUE(describeInto(binding.handlers,
                                  binding.handlerCount,
                                  application::PropertyID::Table,
                                  PropertyIndex(0),
                                  resolved,
                                  type,
                                  maxElements,
                                  capability)
                         .isOk());
    TEST_ASSERT_EQUAL_UINT8(23u, static_cast<uint8_t>(resolved));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(application::PropertyDataType::Generic02),
                            static_cast<uint8_t>(type));
    TEST_ASSERT_EQUAL_UINT16(GroupObjectTableDomain::kMaxObjects, maxElements);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PropertyCapability::ReadWrite),
                            static_cast<uint8_t>(capability));

    // PID 9 is PID_FIRMWARE_REVISION in the generic numbering; it is not a
    // table alias here.
    TEST_ASSERT_FALSE(describeInto(binding.handlers,
                                   binding.handlerCount,
                                   static_cast<application::PropertyID>(9),
                                   PropertyIndex(0),
                                   resolved,
                                   type,
                                   maxElements,
                                   capability)
                          .isOk());
}

void test_GroupObjectTable_DescriptorRoundTrip() {
    // encode/decode must be exact inverses, otherwise an ETS download would
    // silently rewrite flags it did not intend to change.
    application::GroupObjectFlags flags{};
    flags.communication = true;
    flags.read = true;
    flags.write = false;
    flags.transmit = true;
    flags.update = true;
    flags.readOnInit = true;
    flags.priority = Priority::Normal;

    const uint16_t descriptor = application::encodeGroupObjectDescriptor(flags, 8u);

    uint8_t valueFieldType = 0;
    const auto decoded = application::decodeGroupObjectDescriptor(descriptor, valueFieldType);

    TEST_ASSERT_EQUAL(8u, valueFieldType);
    TEST_ASSERT_EQUAL(flags.communication, decoded.communication);
    TEST_ASSERT_EQUAL(flags.read, decoded.read);
    TEST_ASSERT_EQUAL(flags.write, decoded.write);
    TEST_ASSERT_EQUAL(flags.transmit, decoded.transmit);
    TEST_ASSERT_EQUAL(flags.update, decoded.update);
    TEST_ASSERT_EQUAL(flags.readOnInit, decoded.readOnInit);
    TEST_ASSERT_EQUAL(static_cast<int>(flags.priority), static_cast<int>(decoded.priority));
}

void test_GroupObjectTable_ValueFieldTypeCoding() {
    // Table 53 spot checks, including the entries that are deliberately out of
    // sequence (5/7/9/11 octets) and the sequential tail.
    TEST_ASSERT_EQUAL(0u, application::valueFieldTypeForBits(1));
    TEST_ASSERT_EQUAL(1u, application::valueFieldTypeForBits(2));
    TEST_ASSERT_EQUAL(3u, application::valueFieldTypeForBits(4));
    TEST_ASSERT_EQUAL(6u, application::valueFieldTypeForBits(7));

    TEST_ASSERT_EQUAL(7u, application::valueFieldTypeForOctets(1));
    TEST_ASSERT_EQUAL(8u, application::valueFieldTypeForOctets(2));
    TEST_ASSERT_EQUAL(15u, application::valueFieldTypeForOctets(5));
    TEST_ASSERT_EQUAL(11u, application::valueFieldTypeForOctets(6));
    TEST_ASSERT_EQUAL(16u, application::valueFieldTypeForOctets(7));
    TEST_ASSERT_EQUAL(14u, application::valueFieldTypeForOctets(14));
    TEST_ASSERT_EQUAL(22u, application::valueFieldTypeForOctets(16));
    TEST_ASSERT_EQUAL(23u, application::valueFieldTypeForOctets(17));
    TEST_ASSERT_EQUAL(254u, application::valueFieldTypeForOctets(248));
    TEST_ASSERT_EQUAL(255u, application::valueFieldTypeForOctets(252));
}

void test_GroupObjectTable_PropertyAccess_TableDataWriteAppliesFlags() {
    GroupObjectTableObject table;

    GroupObjectConfig config{};
    config.address = GroupAddress(1, 2, 0);
    config.dpt = application::dpt::Bit::descriptor;
    config.flags.communication = true;
    config.flags.write = true;
    table.addGroupObject(std::make_unique<GroupObject>(config));

    // Element 1 is the descriptor of Group Object 1. Turn the object into a
    // read+transmit object with read-on-init.
    application::GroupObjectFlags desired{};
    desired.communication = true;
    desired.read = true;
    desired.transmit = true;
    desired.readOnInit = true;
    desired.priority = Priority::Normal;
    const uint16_t descriptor = application::encodeGroupObjectDescriptor(desired, 0u);

    std::vector<uint8_t> value = {
        static_cast<uint8_t>(descriptor >> 8),
        static_cast<uint8_t>(descriptor & 0xFF),
    };
    TEST_ASSERT_TRUE(writeGroupTableProperty(table,
                                             static_cast<application::PropertyID>(GroupObjectTableProperty::TableData),
                                             value)
                         .isOk());

    const auto* obj = table.getGroupObject(GroupObjectIndex(0));
    TEST_ASSERT_NOT_NULL(obj);
    TEST_ASSERT_TRUE(obj->readable());
    TEST_ASSERT_TRUE(obj->transmit());
    TEST_ASSERT_TRUE(obj->readOnInit());
    TEST_ASSERT_FALSE(obj->writable());
    TEST_ASSERT_EQUAL(static_cast<int>(Priority::Normal), static_cast<int>(obj->priority()));

    // The length belongs to the firmware, which defines the group objects: a
    // length write (ETS clearing the table) is accepted and not applied.
    const auto binding = table.kernelBinding();
    const auto countBefore = table.objectCount();
    TEST_ASSERT_TRUE(resizeProperty(binding.handlers, binding.handlerCount, binding.context,
                                    static_cast<application::PropertyID>(GroupObjectTableProperty::TableData),
                                    0)
                         .isOk());
    TEST_ASSERT_EQUAL(countBefore, table.objectCount());
}

void test_GroupObjectTable_PropertyAccess_UnsupportedRead() {
    GroupObjectTableObject table;
    std::vector<uint8_t> value;
    
    TEST_ASSERT_FALSE(readGroupTableProperty(table,
                                             static_cast<application::PropertyID>(GroupObjectTableProperty::ErrorCode),
                                             1,
                                             value)
                          .isOk());
}

void test_GroupObjectTable_PropertyAccess_MisalignedWriteRejected() {
    GroupObjectTableObject table;

    GroupObjectConfig config{};
    config.address = GroupAddress(1, 2, 0);
    config.dpt = application::dpt::Bit::descriptor;
    table.addGroupObject(std::make_unique<GroupObject>(config));

    // Three octets are one and a half descriptors. Applying half a
    // descriptor would corrupt a flag set, so it must be rejected rather than
    // partially applied.
    std::vector<uint8_t> value = {0x00, 0x02, 0x03};
    TEST_ASSERT_FALSE(writeGroupTableProperty(table,
                                              static_cast<application::PropertyID>(GroupObjectTableProperty::TableData),
                                              value)
                          .isOk());
}

// ETS discovers Group Object Diagnostics by reading the description of
// PID_GO_DIAGNOSTICS: 03/03/07 §3.4.8.3 requires a PDT_FUNCTION property to be
// described with type = PDT_FUNCTION and max_nr_of_elem = 1. The function
// itself is invoked through the Function Property services (implemented in the
// BAU), so the property must be describable without being value-readable.
#if KNX_FEATURE_GO_DIAGNOSTICS
void test_GroupObjectTable_PropertyAccess_GoDiagnosticsIsDescribedAsFunction() {
    GroupObjectTableObject table;
    const auto binding = table.kernelBinding();

    application::PropertyID resolved{};
    application::PropertyDataType type{};
    uint16_t maxElements = 0;
    PropertyCapability capability = PropertyCapability::ReadOnly;

    TEST_ASSERT_TRUE(describeInto(binding.handlers,
                                      binding.handlerCount,
                                      static_cast<application::PropertyID>(GroupObjectTableProperty::GoDiagnostics),
                                      PropertyIndex(0),
                                      resolved,
                                      type,
                                      maxElements,
                                      capability)
                         .isOk());

    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(GroupObjectTableProperty::GoDiagnostics),
                            static_cast<uint8_t>(resolved));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(application::PropertyDataType::Function),
                            static_cast<uint8_t>(type));
    TEST_ASSERT_EQUAL_UINT16(1u, maxElements);

    // A function property holds no value: an A_PropertyValue_Read of it is a
    // client error, not a property that happens to be empty.
    std::vector<uint8_t> value;
    TEST_ASSERT_FALSE(readGroupTableProperty(table,
                                             static_cast<application::PropertyID>(GroupObjectTableProperty::GoDiagnostics),
                                             1,
                                             value)
                          .isOk());
}
#endif

// === Runtime State Tests ===

void test_GroupObjectTable_GetAllAddresses() {
    GroupObjectTableObject table;
    
    // Add objects with various addresses
    std::vector<GroupAddress> expected;
    for (uint16_t i = 0; i < 5; ++i) {
        GroupAddress addr(1, 2, i);
        expected.push_back(addr);
        
        GroupObjectConfig config{};
        config.address = addr;
        auto obj = std::make_unique<GroupObject>(config);
        table.addGroupObject(std::move(obj));
    }
    
    auto neededRes = table.getAllAddresses(std::span<GroupAddress>{});
    TEST_ASSERT_TRUE(neededRes.isOk());
    const size_t needed = neededRes.value();
    std::vector<GroupAddress> addresses(needed);
    auto fillRes = table.getAllAddresses(std::span<GroupAddress>(addresses.data(), addresses.size()));
    TEST_ASSERT_TRUE(fillRes.isOk());
    TEST_ASSERT_EQUAL_UINT32(needed, fillRes.value());

    TEST_ASSERT_EQUAL_UINT16(5, addresses.size());
    for (size_t i = 0; i < addresses.size(); ++i) {
        TEST_ASSERT_EQUAL_UINT16(expected[i].raw, addresses[i].raw);
    }
}

void test_GroupObjectTable_GetAllAddresses_BufferTooSmall() {
    GroupObjectTableObject table;

    for (uint16_t i = 0; i < 3; ++i) {
        GroupObjectConfig config{};
        config.address = GroupAddress(1, 2, i);
        auto obj = std::make_unique<GroupObject>(config);
        table.addGroupObject(std::move(obj));
    }

    std::vector<GroupAddress> addresses(2);
    auto result = table.getAllAddresses(std::span<GroupAddress>(addresses.data(), addresses.size()));
    TEST_ASSERT_TRUE(result.isError());
    TEST_ASSERT_EQUAL(util::ErrorCode::BufferTooSmall, result.error());
}

void test_GroupObjectTable_IsValid() {
    GroupObjectTableObject table;
    
    // Empty table is valid
    TEST_ASSERT_TRUE(table.isValid());
    
    // Add object and set value to make it valid
    GroupObjectConfig config{};
    config.address = GroupAddress(1, 2, 3);
    config.dpt = application::dpt::Bit::descriptor;
    config.flags.write = true;
    auto obj = std::make_unique<GroupObject>(config);
    (void)obj->set<dpt::Bit>(true); // Make object valid
    table.addGroupObject(std::move(obj));
    
    TEST_ASSERT_TRUE(table.isValid());
}

void test_GroupObjectTable_GetStatistics() {
    GroupObjectTableObject table;
    
    // Add 3 objects with values to make them valid
    for (uint16_t i = 0; i < 3; ++i) {
        GroupObjectConfig config{};
        config.address = GroupAddress(1, 2, i);
        config.dpt = application::dpt::Bit::descriptor;
        config.flags.write = true;
        auto obj = std::make_unique<GroupObject>(config);
        (void)obj->set<dpt::Bit>(true); // Make valid and active
        table.addGroupObject(std::move(obj));
    }
    
    auto stats = table.getStatistics();
    
    TEST_ASSERT_EQUAL_UINT16(3, stats.totalObjects);
    TEST_ASSERT_EQUAL_UINT16(3, stats.validObjects);
    TEST_ASSERT_EQUAL_UINT16(3, stats.activeObjects); // All have data now
    TEST_ASSERT_EQUAL_UINT16(3, stats.uniqueAddresses);
}

void test_GroupObjectTable_GetStatisticsWithDuplicateAddresses() {
    GroupObjectTableObject table;
    
    GroupAddress sharedAddr(1, 2, 3);
    
    // Add 3 objects with same address
    for (int i = 0; i < 3; ++i) {
        GroupObjectConfig config{};
        config.address = sharedAddr;
        auto obj = std::make_unique<GroupObject>(config);
        table.addGroupObject(std::move(obj));
    }
    
    // Add 1 object with different address
    GroupObjectConfig config{};
    config.address = GroupAddress(5, 6, 7);
    auto obj = std::make_unique<GroupObject>(config);
    table.addGroupObject(std::move(obj));
    
    auto stats = table.getStatistics();
    
    TEST_ASSERT_EQUAL_UINT16(4, stats.totalObjects);
    TEST_ASSERT_EQUAL_UINT16(2, stats.uniqueAddresses); // Only 2 unique
}

// Duplicates that are not adjacent are still counted once: the count does not
// rely on the objects being sorted by address.
void test_GroupObjectTable_GetStatisticsWithInterleavedDuplicates() {
    GroupObjectTableObject table;
    TEST_ASSERT_EQUAL_UINT16(0, table.getStatistics().uniqueAddresses);

    const GroupAddress addresses[] = {GroupAddress(1, 0, 1), GroupAddress(1, 0, 2), GroupAddress(1, 0, 1),
                                      GroupAddress(1, 0, 3), GroupAddress(1, 0, 2), GroupAddress(1, 0, 1)};
    for (const auto& address : addresses) {
        GroupObjectConfig config{};
        config.address = address;
        table.addGroupObject(std::make_unique<GroupObject>(config));
    }

    const auto stats = table.getStatistics();
    TEST_ASSERT_EQUAL_UINT16(6, stats.totalObjects);
    TEST_ASSERT_EQUAL_UINT16(3, stats.uniqueAddresses);
}

void test_GroupObjectTable_GetStatisticsWithActiveObjects() {
    GroupObjectTableObject table;
    
    // Add objects and set values
    for (uint16_t i = 0; i < 3; ++i) {
        GroupObjectConfig config{};
        config.address = GroupAddress(1, 2, i);
        config.dpt = application::dpt::Bit::descriptor;
        config.flags.write = true; // Make writable so setValue works
        auto obj = std::make_unique<GroupObject>(config);
        
        if (i < 2) {
            (void)obj->set<dpt::Bit>(true); // Set value for first 2 objects
        }
        
        table.addGroupObject(std::move(obj));
    }
    
    auto stats = table.getStatistics();
    
    TEST_ASSERT_EQUAL_UINT16(3, stats.totalObjects);
    TEST_ASSERT_EQUAL_UINT16(2, stats.validObjects); // Only 2 have values
    TEST_ASSERT_EQUAL_UINT16(2, stats.activeObjects); // 2 with data
}

// === Integration Tests ===

void test_GroupObjectTable_FullWorkflow() {
    GroupObjectTableObject table;
    
    // 1. Add objects
    std::vector<GroupObjectIndex> indices;
    for (uint16_t i = 0; i < 5; ++i) {
        GroupObjectConfig config{};
        config.address = GroupAddress(1, 2, i);
        config.dpt = application::dpt::Bit::descriptor;
        auto obj = std::make_unique<GroupObject>(config);
        GroupObjectIndex idx = table.addGroupObject(std::move(obj));
        indices.push_back(idx);
    }
    
    // 2. Verify count
    TEST_ASSERT_EQUAL_UINT16(5, table.objectCount());
    
    // 3. Find by address
    GroupObjectIndex found[2]{};
    auto foundCount = table.findAllByAddress(GroupAddress(1, 2, 2), found);
    TEST_ASSERT_TRUE(foundCount.isOk());
    TEST_ASSERT_EQUAL_UINT32(1u, static_cast<uint32_t>(foundCount.value()));
    TEST_ASSERT_EQUAL_UINT16(2u, found[0].value());
    
    // 4. Get statistics
    auto stats = table.getStatistics();
    TEST_ASSERT_EQUAL_UINT16(5, stats.totalObjects);
    
    // 5. Remove one object
    TEST_ASSERT_TRUE(table.removeObject(GroupObjectIndex(2)).isOk());
    TEST_ASSERT_EQUAL_UINT16(4, table.objectCount());
    
    // 6. Clear all
    table.clear();
    TEST_ASSERT_EQUAL_UINT16(0, table.objectCount());
}

// The datapoint types of a product's objects come from its port table in
// flash. An object that does not match the table keeps its own type, and
// removing one of the table's objects moves every type into the store.
void test_GroupObjectTable_StaticDatapointTypes() {
    struct Port {
        uint16_t id;
        DptDescriptor dpt;
    };
    static const Port kPorts[] = {{1, dpt::Switch::descriptor}, {2, dpt::Scaling::descriptor}, {3, dpt::Switch::descriptor}};

    GroupObjectTableObject table;
    table.store().setStaticDpts(&kPorts[0].dpt, sizeof(Port), 3);
    table.reserve(4, 4);

    GroupObjectConfig config{};
    config.address = GroupAddress(1, 1, 1);
    config.dpt = dpt::Switch::descriptor;
    TEST_ASSERT_EQUAL_UINT16(0u, table.addGroupObject(config).value());
    config.dpt = dpt::Scaling::descriptor;
    TEST_ASSERT_EQUAL_UINT16(1u, table.addGroupObject(config).value());
    config.dpt = dpt::Scaling::descriptor;  // not the table's type for slot 2
    TEST_ASSERT_EQUAL_UINT16(2u, table.addGroupObject(config).value());
    config.dpt = dpt::Switch::descriptor;  // past the table
    TEST_ASSERT_EQUAL_UINT16(3u, table.addGroupObject(config).value());

    const DptDescriptor expected[] = {dpt::Switch::descriptor, dpt::Scaling::descriptor, dpt::Scaling::descriptor, dpt::Switch::descriptor};
    for (uint16_t i = 0; i < 4; ++i) {
        TEST_ASSERT_TRUE(table.getGroupObject(GroupObjectIndex(i))->dpt() == expected[i]);
    }
    TEST_ASSERT_TRUE(table.getGroupObject(GroupObjectIndex(1))->set<dpt::Scaling>(value::Scaling::fromRaw(128)).isOk());
    TEST_ASSERT_EQUAL_UINT32(1u, static_cast<uint32_t>(table.getGroupObject(GroupObjectIndex(1))->getRawValue().size()));

    TEST_ASSERT_TRUE(table.removeObject(GroupObjectIndex(0)).isOk());
    const DptDescriptor afterErase[] = {dpt::Scaling::descriptor, dpt::Scaling::descriptor, dpt::Switch::descriptor};
    for (uint16_t i = 0; i < 3; ++i) {
        TEST_ASSERT_TRUE(table.getGroupObject(GroupObjectIndex(i))->dpt() == afterErase[i]);
    }
    TEST_ASSERT_EQUAL_UINT8(128u, table.getGroupObject(GroupObjectIndex(0))->get<dpt::Scaling>().value().raw());

    // An object on its own keeps its type in its private store.
    config.dpt = dpt::Scaling::descriptor;
    GroupObject solo(config);
    TEST_ASSERT_TRUE(solo.dpt() == dpt::Scaling::descriptor);

    // The typed accessors want the object's main type and a value to read.
    TEST_ASSERT_TRUE(solo.get<dpt::Scaling>().error() == util::ErrorCode::NotInitialized);
    TEST_ASSERT_TRUE(solo.set<dpt::Switch>(true).error() == util::ErrorCode::InvalidParameter);
    TEST_ASSERT_TRUE(solo.set<dpt::Angle>(value::Angle::fromRaw(7)).error() == util::ErrorCode::InvalidParameter);
    TEST_ASSERT_TRUE(solo.set<dpt::Unsigned8>(7).isOk());  // the main type in general
    TEST_ASSERT_TRUE(solo.get<dpt::Switch>().error() == util::ErrorCode::InvalidParameter);
    TEST_ASSERT_EQUAL_UINT8(7u, solo.get<dpt::Scaling>().value().raw());
    const uint8_t tooLong[2] = {1, 2};
    TEST_ASSERT_TRUE(solo.setRawValue(tooLong).error() == util::ErrorCode::SizeMismatch);
}

// A product lends the memory for its objects. It is used as it is, cleared of
// what an earlier device left in it, and given up without losing a value when
// the device gets more objects than the product declared.
void test_GroupObjectTable_LentMemory() {
    GroupObjectStorage<2, 3> storage;
    std::array<uint8_t, 6> segment{};
    GroupObjectConfig config{};
    config.address = GroupAddress(1, 1, 1);
    const auto within = [](const auto* p, const auto& memory) {
        return p >= memory.data() && p < memory.data() + memory.size();
    };

    for (int device = 0; device < 2; ++device) {
        GroupObjectTableObject table;
        table.store().useStorage(storage.objects(), storage.values());
        table.useLoadSegment(segment);

        config.dpt = dpt::Scaling::descriptor;
        TEST_ASSERT_EQUAL_UINT16(0u, table.addGroupObject(config).value());
        config.dpt = dpt::Brightness::descriptor;
        TEST_ASSERT_EQUAL_UINT16(1u, table.addGroupObject(config).value());
        auto* percent = table.getGroupObject(GroupObjectIndex(0));
        auto* brightness = table.getGroupObject(GroupObjectIndex(1));
        TEST_ASSERT_TRUE(within(brightness, storage.objects()));
        TEST_ASSERT_FALSE(brightness->isValid());
        TEST_ASSERT_TRUE(std::all_of(storage.values().begin(), storage.values().end(), [](uint8_t b) { return b == 0u; }));

        // A policy's copy of the last value sent is not among the values.
        TEST_ASSERT_TRUE(percent->reserveTransmitPolicy().isOk());
        TEST_ASSERT_TRUE(percent->set<dpt::Scaling>(value::Scaling::fromRaw(128)).isOk());
        percent->noteTransmitted(1u);
        TEST_ASSERT_TRUE(brightness->set<dpt::Brightness>(300).isOk());
        TEST_ASSERT_TRUE(within(percent->getRawValue().data(), storage.values()));
        TEST_ASSERT_TRUE(within(brightness->getRawValue().data(), storage.values()));

        const auto load = table.loadSegment();
        TEST_ASSERT_TRUE(load.data() == segment.data());
        TEST_ASSERT_EQUAL_UINT32(segment.size(), load.size());
        TEST_ASSERT_TRUE(std::all_of(load.begin(), load.end(), [](uint8_t b) { return b == 0u; }));
        std::fill(load.begin(), load.end(), uint8_t{0xA5});

        // One more than was lent.
        config.dpt = dpt::Switch::descriptor;
        TEST_ASSERT_EQUAL_UINT16(2u, table.addGroupObject(config).value());
        TEST_ASSERT_FALSE(within(table.getGroupObject(GroupObjectIndex(0)), storage.objects()));
        TEST_ASSERT_EQUAL_UINT8(128u, table.getGroupObject(GroupObjectIndex(0))->get<dpt::Scaling>().value().raw());
        TEST_ASSERT_TRUE(table.getGroupObject(GroupObjectIndex(1))->isValid());
    }

    // Too small a segment for the objects there are when it is first used.
    GroupObjectTableObject table;
    table.useLoadSegment(std::span<uint8_t>(segment).first(4));
    table.addGroupObject(config);
    table.addGroupObject(config);
    TEST_ASSERT_EQUAL_UINT32(6u, table.loadSegment().size());
    TEST_ASSERT_FALSE(table.loadSegment().data() == segment.data());
}

// === Main Test Runner ===

// The descriptors of the load segment, as ETS6 writes them (value type 0):
// applied on request, on a restore, and to an object added after it.
void test_GroupObjectTable_LoadSegmentSetsFlagsAndPriority() {
    const auto makeConfig = [] {
        application::GroupObjectConfig config{};
        config.dpt = application::dpt::Bit::descriptor;
        config.flags.communication = true;
        config.flags.transmit = true;
        return config;
    };
    // Object 1: C W with priority high; object 2: nothing (not linked).
    const std::vector<uint8_t> record{0x00, 0x02, 0x15, 0x00, 0x00, 0x00};
    const auto check = [](const GroupObjectTableObject& table) {
        const auto first = table.getGroupObject(GroupObjectIndex(0))->flags();
        TEST_ASSERT_TRUE(first.communication && first.write);
        TEST_ASSERT_FALSE(first.transmit || first.read || first.update || first.readOnInit);
        TEST_ASSERT_TRUE(first.priority == Priority::Normal);
        TEST_ASSERT_FALSE(table.getGroupObject(GroupObjectIndex(1))->communicationEnabled());
        // The value type stays the firmware's: 1 bit.
        TEST_ASSERT_EQUAL_UINT8(0u, table.getGroupObject(GroupObjectIndex(0))->valueFieldType());
    };

    GroupObjectTableObject table;
    for (int i = 0; i < 3; ++i) {
        TEST_ASSERT_TRUE(table.addGroupObject(makeConfig()).isValid());
    }
    const auto segment = table.loadSegment();
    TEST_ASSERT_EQUAL_UINT16(0u, table.applyLoadSegment());  // nothing loaded: the firmware's flags
    TEST_ASSERT_TRUE(table.getGroupObject(GroupObjectIndex(0))->transmit());
    std::copy(record.begin(), record.end(), segment.begin());
    TEST_ASSERT_TRUE(table.getGroupObject(GroupObjectIndex(0))->transmit());  // not before LoadCompleted
    TEST_ASSERT_EQUAL_UINT16(2u, table.applyLoadSegment());
    check(table);
    TEST_ASSERT_TRUE(table.getGroupObject(GroupObjectIndex(2))->transmit());  // past the table: unchanged

    // Restored before the objects exist, and after.
    GroupObjectTableObject early;
    early.restoreLoadSegment(table.persistenceRecord());
    (void)early.addGroupObject(makeConfig());
    (void)early.addGroupObject(makeConfig());
    check(early);
    GroupObjectTableObject late;
    (void)late.addGroupObject(makeConfig());
    (void)late.addGroupObject(makeConfig());
    late.restoreLoadSegment(table.persistenceRecord());
    check(late);

    // A change through PID_TABLE reaches the segment, which is what is saved.
    late.getGroupObject(GroupObjectIndex(1))->setFlags(makeConfig().flags);
    late.updateLoadSegment();
    const auto saved = late.persistenceRecord();
    TEST_ASSERT_EQUAL_UINT32(6u, saved.size());
    TEST_ASSERT_EQUAL_HEX8(0x15, saved[2]);
    TEST_ASSERT_EQUAL_HEX8(0x47, saved[4]);  // T C, low priority
}

int main(int argc, char **argv) {
    UNITY_BEGIN();
    
    // Construction
    RUN_TEST(test_GroupObjectTable_DefaultConstruction);
    
    // Object management
    RUN_TEST(test_GroupObjectTable_AddObject);
    RUN_TEST(test_GroupObjectTable_AddNullObject);
    RUN_TEST(test_GroupObjectTable_AddMultipleObjects);
    RUN_TEST(test_GroupObjectTable_GetObject);
    RUN_TEST(test_GroupObjectTable_GetObjectInvalidIndex);
    RUN_TEST(test_GroupObjectTable_RemoveObject);
    RUN_TEST(test_GroupObjectTable_RemoveInvalidIndex);
    RUN_TEST(test_GroupObjectTable_ClearObjects);
    
    // Address-based access
    RUN_TEST(test_GroupObjectTable_FindAllByAddress);
    
    // Bulk operations
    RUN_TEST(test_GroupObjectTable_LoadTable);
    RUN_TEST(test_GroupObjectTable_LoadTableTooMany);
    RUN_TEST(test_GroupObjectTable_Reserve);
    
    // Property access
    RUN_TEST(test_GroupObjectTable_PropertyAccess_ObjectType);
    RUN_TEST(test_GroupObjectTable_PropertyAccess_TableSize);
    RUN_TEST(test_GroupObjectTable_PropertyAccess_TableData);
    RUN_TEST(test_GroupObjectTable_TableDescriptionMatchesSpec);
    RUN_TEST(test_GroupObjectTable_DescriptorRoundTrip);
    RUN_TEST(test_GroupObjectTable_ValueFieldTypeCoding);
    RUN_TEST(test_GroupObjectTable_PropertyAccess_TableDataWriteAppliesFlags);
    RUN_TEST(test_GroupObjectTable_PropertyAccess_UnsupportedRead);
    RUN_TEST(test_GroupObjectTable_PropertyAccess_MisalignedWriteRejected);
#if KNX_FEATURE_GO_DIAGNOSTICS
    RUN_TEST(test_GroupObjectTable_PropertyAccess_GoDiagnosticsIsDescribedAsFunction);
#endif
    
    // Runtime state
    RUN_TEST(test_GroupObjectTable_GetAllAddresses);
    RUN_TEST(test_GroupObjectTable_GetAllAddresses_BufferTooSmall);
    RUN_TEST(test_GroupObjectTable_IsValid);
    RUN_TEST(test_GroupObjectTable_GetStatistics);
    RUN_TEST(test_GroupObjectTable_GetStatisticsWithDuplicateAddresses);
    RUN_TEST(test_GroupObjectTable_GetStatisticsWithInterleavedDuplicates);
    RUN_TEST(test_GroupObjectTable_GetStatisticsWithActiveObjects);
    
    // Integration
    RUN_TEST(test_GroupObjectTable_FullWorkflow);
    RUN_TEST(test_GroupObjectTable_StaticDatapointTypes);
    RUN_TEST(test_GroupObjectTable_LentMemory);
    RUN_TEST(test_GroupObjectTable_LoadSegmentSetsFlagsAndPriority);
    
    return UNITY_END();
}
