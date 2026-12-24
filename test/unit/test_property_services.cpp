// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file test_property_services.cpp
 * @brief Unit tests for property services
 */

#include "knx/application/property.hpp"
#include "knx/application/property_services.hpp"
#include <unity.h>
#include <optional>
#include <span>
#include <vector>

using namespace knx::application;
using namespace knx;

void setUp(void) {}
void tearDown(void) {}

// ============================================================================
// Property Tests
// ============================================================================

void test_PropertyDataTypeSize(void) {
    TEST_ASSERT_EQUAL(1, propertyDataTypeSize(PropertyDataType::UnsignedChar));
    TEST_ASSERT_EQUAL(2, propertyDataTypeSize(PropertyDataType::UnsignedInt));
    TEST_ASSERT_EQUAL(4, propertyDataTypeSize(PropertyDataType::UnsignedLong));
    TEST_ASSERT_EQUAL(8, propertyDataTypeSize(PropertyDataType::Double));
    TEST_ASSERT_EQUAL(2, propertyDataTypeSize(PropertyDataType::Generic02));
}

// ============================================================================
// PropertyServices Tests
// ============================================================================

namespace {

/// One object at index 0 with one property, held in `value`.
struct OneProperty final : PropertyBackend {
    PropertyDescriptionInfo info{};
    std::vector<uint8_t> value;

    OneProperty(PropertyID pid, PropertyDataType type, PropertyWriteAccess writeAccess)
    {
        info.propertyId = pid;
        info.type = type;
        info.writeAccess = writeAccess;
    }

    std::optional<InterfaceObjectType> objectTypeAt(InterfaceObjectIndex index) const override
    {
        return index.value() == 0 ? std::optional(InterfaceObjectType::device()) : std::nullopt;
    }
    std::optional<InterfaceObjectIndex> findObject(InterfaceObjectType, uint16_t) const override
    {
        return InterfaceObjectIndex(0);
    }
    std::optional<PropertyDescriptionInfo> describe(InterfaceObjectIndex, PropertyID pid,
                                                    PropertyIndex) const override
    {
        return pid == info.propertyId ? std::optional(info) : std::nullopt;
    }
    util::Result<size_t> read(InterfaceObjectIndex, PropertyID, uint16_t, uint8_t, std::span<uint8_t> out) override
    {
        std::copy(value.begin(), value.end(), out.begin());
        return value.size();
    }
    util::Result<void> write(InterfaceObjectIndex, PropertyID, uint16_t, std::span<const uint8_t> data) override
    {
        value.assign(data.begin(), data.end());
        return util::Result<void>::ok();
    }
};

} // namespace

void test_PropertyServices_ValueRead(void) {
    OneProperty object(PropertyID::ManufacturerId, PropertyDataType::UnsignedInt, PropertyWriteAccess::Denied);
    object.value = {0x12, 0x34};
    PropertyGateway gateway;
    gateway.setBackend(&object);
    PropertyServices service{gateway};

    bool responseSent = false;
    PropertyValueResponse receivedResponse;
    service.setValueResponseCallback([&](const IndividualAddress&, const PropertyValueResponse& response) {
        responseSent = true;
        receivedResponse = response;
    });

    PropertyValueReadRequest request;
    request.objectIndex = InterfaceObjectIndex(0);
    request.propertyId = PropertyID::ManufacturerId;
    request.startIndex = 1;
    request.elementCount = 1;

    IndividualAddress source(1, 2, 3);
    TEST_ASSERT_TRUE(service.handleValueRead(source, request).isOk());
    TEST_ASSERT_TRUE(responseSent);
    TEST_ASSERT_EQUAL(0, receivedResponse.objectIndex.value());
    TEST_ASSERT_EQUAL(1, receivedResponse.elementCount);
    TEST_ASSERT_EQUAL(2, receivedResponse.data.size());
    TEST_ASSERT_EQUAL(0x1234, (receivedResponse.data[0] << 8) | receivedResponse.data[1]);
}

void test_PropertyServices_UnansweredReadIsNegative(void) {
    // Nothing behind the services: the answer is the negative response, never silence.
    PropertyGateway gateway;
    PropertyServices service{gateway};
    bool responseSent = false;
    PropertyValueResponse receivedResponse;
    service.setValueResponseCallback([&](const IndividualAddress&, const PropertyValueResponse& response) {
        responseSent = true;
        receivedResponse = response;
    });

    PropertyValueReadRequest request;
    request.objectIndex = InterfaceObjectIndex(0);
    request.propertyId = static_cast<PropertyID>(250);
    request.startIndex = 1;
    request.elementCount = 1;

    TEST_ASSERT_TRUE(service.handleValueRead(IndividualAddress(1, 2, 3), request).isError());
    TEST_ASSERT_TRUE(responseSent);
    TEST_ASSERT_EQUAL(0, receivedResponse.elementCount);
    TEST_ASSERT_EQUAL(0, receivedResponse.data.size());
}

void test_PropertyServices_ValueWrite(void) {
    OneProperty object(PropertyID::ProgMode, PropertyDataType::Bitset8, PropertyWriteAccess::Allowed);
    PropertyGateway gateway;
    gateway.setBackend(&object);
    PropertyServices service{gateway};

    PropertyValueResponse receivedResponse;
    service.setValueResponseCallback([&](const IndividualAddress&, const PropertyValueResponse& response) {
        receivedResponse = response;
    });

    PropertyValueWriteRequest request;
    request.objectIndex = InterfaceObjectIndex(0);
    request.propertyId = PropertyID::ProgMode;
    request.startIndex = 1;
    request.elementCount = 1;
    request.data = {1};

    TEST_ASSERT_TRUE(service.handleValueWrite(IndividualAddress(1, 2, 3), request).isOk());
    TEST_ASSERT_EQUAL(1, object.value.at(0));
    // The confirmation carries the value read back, not an echo.
    TEST_ASSERT_EQUAL(1, receivedResponse.elementCount);
    TEST_ASSERT_EQUAL(1, receivedResponse.data.size());
    TEST_ASSERT_EQUAL(1, receivedResponse.data[0]);
}

void test_PropertyServices_WriteLevelComesFromDescription(void) {
    OneProperty object(PropertyID::ProgMode, PropertyDataType::Bitset8, PropertyWriteAccess::Allowed);
    PropertyGateway gateway;
    gateway.setBackend(&object);
    PropertyServices service{gateway};
    gateway.setAccessLevelQuery([](const IndividualAddress&) { return uint8_t{2}; });

    PropertyValueResponse receivedResponse;
    service.setValueResponseCallback([&](const IndividualAddress&, const PropertyValueResponse& response) {
        receivedResponse = response;
    });

    PropertyValueWriteRequest request;
    request.objectIndex = InterfaceObjectIndex(0);
    request.propertyId = PropertyID::ProgMode;
    request.startIndex = 1;
    request.elementCount = 1;
    request.data = {1};

    // Level 2 is numerically above the described write level 0: refused.
    TEST_ASSERT_TRUE(service.handleValueWrite(IndividualAddress(1, 2, 3), request).isError());
    TEST_ASSERT_TRUE(object.value.empty());
    TEST_ASSERT_EQUAL(0, receivedResponse.elementCount);

    // Described write level 2: the same partner may write.
    object.info.writeLevel = 2;
    TEST_ASSERT_TRUE(service.handleValueWrite(IndividualAddress(1, 2, 3), request).isOk());
    TEST_ASSERT_FALSE(object.value.empty());
}

void test_PropertyServices_DescriptionNotFoundIsAnswered(void) {
    OneProperty object(PropertyID::ProgMode, PropertyDataType::Bitset8, PropertyWriteAccess::Allowed);
    PropertyGateway gateway;
    gateway.setBackend(&object);
    PropertyServices service{gateway};

    bool answered = false;
    PropertyID answeredPid{};
    uint16_t answeredMax = 1;
    service.setDescriptionResponseCallback([&](const IndividualAddress&, InterfaceObjectIndex, PropertyID pid,
                                               PropertyIndex, PropertyWriteAccess, PropertyDataType,
                                               uint16_t maxElements, uint8_t, uint8_t) {
        answered = true;
        answeredPid = pid;
        answeredMax = maxElements;
    });

    TEST_ASSERT_TRUE(service.handleDescriptionRead(IndividualAddress(1, 2, 3), InterfaceObjectIndex(7),
                                                   static_cast<PropertyID>(250), PropertyIndex(0)).isOk());
    TEST_ASSERT_TRUE(answered);
    TEST_ASSERT_EQUAL(250, static_cast<int>(answeredPid));
    TEST_ASSERT_EQUAL(0, answeredMax);  // "property does not exist"
}

// ============================================================================
// Test Runner
// ============================================================================

int main(int argc, char **argv) {
    UNITY_BEGIN();

    // Property Tests
    RUN_TEST(test_PropertyDataTypeSize);

    // PropertyServices Tests
    RUN_TEST(test_PropertyServices_ValueRead);
    RUN_TEST(test_PropertyServices_UnansweredReadIsNegative);
    RUN_TEST(test_PropertyServices_ValueWrite);
    RUN_TEST(test_PropertyServices_WriteLevelComesFromDescription);
    RUN_TEST(test_PropertyServices_DescriptionNotFoundIsAnswered);

    return UNITY_END();
}
