// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file test_cemi_local_management.cpp
 * @brief cEMI local device management (03_06_03 §4.1.7) through the BAU, as
 *        KNXnet/IP Device Management delivers it.
 *
 * Each case is one message and its confirmation, byte for byte: the
 * confirmation repeats the request's header, and a refusal sets NoE to 0 and
 * carries one octet from the Error Code Set, chosen in the order of
 * §4.1.7.3.7.3.
 */

#include "unity.h"

#include "knx/bau/bau.hpp"
#include "knx/objects/object_persistence.hpp"
#include "knx/objects/security_interface_object.hpp"
#include "knx/platform/linux_platform.hpp"

#include "../mocks/mock_physical_layer.hpp"

#include <array>
#include <filesystem>
#include <memory>
#include <vector>

using namespace knx;

namespace {

constexpr IndividualAddress kOwnAddress(1, 1, 10);

struct Device {
    std::unique_ptr<platform::LinuxPlatform> platform = std::make_unique<platform::LinuxPlatform>();
    std::unique_ptr<bau::BusAccessUnit> bau;

    Device()
    {
        std::error_code ec;
        (void)std::filesystem::remove_all(objects::persistenceNamespaceDir("knx_objects"), ec);
        auto stackPort =
            test::createTp1TestStackPort(*platform, std::make_unique<test::MockPhysicalLayer>());
        bau = std::make_unique<bau::BusAccessUnit>(*platform, std::move(stackPort));
        TEST_ASSERT_TRUE(bau->init(kOwnAddress).isOk());
    }
    ~Device() { bau->close(); }

    std::vector<uint8_t> exchange(std::vector<uint8_t> request, bool managementUser = false)
    {
        std::array<uint8_t, 300> response{};
        const auto answered = bau->management().handleLocalManagement(request, response, managementUser);
        TEST_ASSERT_TRUE(answered.isOk());
        return {response.begin(), response.begin() + static_cast<std::ptrdiff_t>(answered.value())};
    }
};

void assertBytes(const std::vector<uint8_t>& expected, const std::vector<uint8_t>& actual)
{
    TEST_ASSERT_EQUAL_UINT32(expected.size(), actual.size());
    for (size_t i = 0; i < expected.size(); ++i) {
        TEST_ASSERT_EQUAL_HEX8(expected[i], actual[i]);
    }
}

} // namespace

void setUp(void) {}
void tearDown(void) {}

void test_read_returns_the_value_after_the_request_header(void)
{
    Device device;
    // Device Object, instance 1, PID_OBJECT_TYPE, one element from index 1.
    const auto response = device.exchange({0xFC, 0x00, 0x00, 0x01, 0x01, 0x10, 0x01});
    assertBytes({0xFB, 0x00, 0x00, 0x01, 0x01, 0x10, 0x01, 0x00, 0x00}, response);
}

void test_read_of_element_zero_returns_the_element_count(void)
{
    Device device;
    const auto response = device.exchange({0xFC, 0x00, 0x00, 0x01, 0x01, 0x10, 0x00});
    assertBytes({0xFB, 0x00, 0x00, 0x01, 0x01, 0x10, 0x00, 0x00, 0x01}, response);
}

void test_read_of_a_missing_property_is_void_dp(void)
{
    Device device;
    const auto response = device.exchange({0xFC, 0x00, 0x00, 0x01, 0xF0, 0x10, 0x01});
    assertBytes({0xFB, 0x00, 0x00, 0x01, 0xF0, 0x00, 0x01, 0x07}, response);
}

void test_read_of_a_missing_object_is_void_dp(void)
{
    Device device;
    const auto response = device.exchange({0xFC, 0x01, 0x23, 0x01, 0x01, 0x10, 0x01});
    assertBytes({0xFB, 0x01, 0x23, 0x01, 0x01, 0x00, 0x01, 0x07}, response);
}

void test_write_confirms_with_the_request_header_and_takes_effect(void)
{
    Device device;
    TEST_ASSERT_FALSE(device.bau->management().commissioningModeEnabled());
    // PID_PROGMODE (54) of the Device Object.
    const auto response = device.exchange({0xF6, 0x00, 0x00, 0x01, 0x36, 0x10, 0x01, 0x01});
    assertBytes({0xF5, 0x00, 0x00, 0x01, 0x36, 0x10, 0x01}, response);
    TEST_ASSERT_TRUE(device.bau->management().commissioningModeEnabled());
}

void test_write_to_a_read_only_property_is_refused(void)
{
    Device device;
    const auto response = device.exchange({0xF6, 0x00, 0x00, 0x01, 0x01, 0x10, 0x01, 0x00, 0x09});
    assertBytes({0xF5, 0x00, 0x00, 0x01, 0x01, 0x00, 0x01, 0x05}, response);
}

void test_write_of_the_wrong_length_is_a_type_conflict(void)
{
    Device device;
    const auto response = device.exchange({0xF6, 0x00, 0x00, 0x01, 0x36, 0x10, 0x01, 0x01, 0x00});
    assertBytes({0xF5, 0x00, 0x00, 0x01, 0x36, 0x00, 0x01, 0x08}, response);
    TEST_ASSERT_FALSE(device.bau->management().commissioningModeEnabled());
}

void test_write_to_a_missing_property_is_void_dp(void)
{
    Device device;
    const auto response = device.exchange({0xF6, 0x00, 0x00, 0x01, 0xF0, 0x10, 0x01, 0x01});
    assertBytes({0xF5, 0x00, 0x00, 0x01, 0xF0, 0x00, 0x01, 0x07}, response);
}

void test_function_call_on_a_plain_property_has_no_return_code(void)
{
    Device device;
    // §4.1.7.4.5: not PDT_FUNCTION, so neither return code nor data.
    const auto response = device.exchange({0xF9, 0x00, 0x00, 0x01, 0x01, 0x00});
    assertBytes({0xFA, 0x00, 0x00, 0x01, 0x01}, response);
}

void test_transport_layer_requests_are_ignored(void)
{
    Device device;
    // T_Data_Connected.req (Device Management v2): no confirmation.
    TEST_ASSERT_EQUAL_UINT32(0, device.exchange({0x41, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x03, 0x00}).size());
}

#if KNX_SECURE_ENABLED
// Device Management v1 is anonymous (03/08/09 §2.2.1.4.3): in Security Mode
// the writes an unsecured bus request may not make are refused here too.
// Plain Device Management is always "anonymous" (03/08/09 §2.2.1.4.3), so in
// Security Mode it reads what the Access Policies leave readable in plain.
void test_security_mode_refuses_writes_and_protected_reads(void)
{
    Device device;
    device.bau->securityObject().setSecurityMode(objects::SecurityMode::Enabled);
    const auto write = device.exchange({0xF6, 0x00, 0x00, 0x01, 0x36, 0x10, 0x01, 0x01});
    assertBytes({0xF5, 0x00, 0x00, 0x01, 0x36, 0x00, 0x01, 0x05}, write);
    TEST_ASSERT_FALSE(device.bau->management().commissioningModeEnabled());

    // PID_OBJECT_TYPE (3FF/0CC), then PID_MAX_APDU_LENGTH (3FF/1FF).
    const auto refused = device.exchange({0xFC, 0x00, 0x00, 0x01, 0x01, 0x10, 0x01});
    TEST_ASSERT_EQUAL_UINT32(8, refused.size());
    TEST_ASSERT_EQUAL_HEX8(0x00, refused[5] & 0xF0);
    const auto open = device.exchange({0xFC, 0x00, 0x00, 0x01, 0x38, 0x10, 0x01});
    TEST_ASSERT_EQUAL_UINT32(9, open.size());
    TEST_ASSERT_EQUAL_HEX8(0x10, open[5]);

    // The management user reads everything but keys.
    const auto read = device.exchange({0xFC, 0x00, 0x00, 0x01, 0x01, 0x10, 0x01}, true);
    assertBytes({0xFB, 0x00, 0x00, 0x01, 0x01, 0x10, 0x01, 0x00, 0x00}, read);
}

void test_key_material_is_not_readable(void)
{
    Device device;
    // Security Interface Object (17), PID_TOOL_KEY (56).
    const auto response = device.exchange({0xFC, 0x00, 0x11, 0x01, 0x38, 0x10, 0x01});
    TEST_ASSERT_EQUAL_UINT32(8, response.size());
    TEST_ASSERT_EQUAL_HEX8(0x00, response[5] & 0xF0);  // NoE 0: refused
}

// In a KNXnet/IP Secure session authenticated as the management user the
// Tool's rights apply (03/08/09 §2.2.1.4).
void test_management_user_writes_in_security_mode(void)
{
    Device device;
    device.bau->securityObject().setSecurityMode(objects::SecurityMode::Enabled);
    const auto write = device.exchange({0xF6, 0x00, 0x00, 0x01, 0x36, 0x10, 0x01, 0x01}, true);
    assertBytes({0xF5, 0x00, 0x00, 0x01, 0x36, 0x10, 0x01}, write);
    TEST_ASSERT_TRUE(device.bau->management().commissioningModeEnabled());
}

#if KNX_FEATURE_NETIP
// KNXnet/IP Parameter Object (11): PID_BACKBONE_KEY (91), PID_DEVICE_
// AUTHENTICATION_CODE (92), PID_PASSWORD_HASHES (93), Access Policy 008/008:
// never readable, written only with the Tool Key (03/08/09 §2.3.1).
void test_ip_secure_keys_are_never_read_and_written_only_by_the_management_user(void)
{
    Device device;
    std::vector<uint8_t> write{0xF6, 0x00, 0x0B, 0x01, 0x5C, 0x10, 0x01};
    write.insert(write.end(), 16, 0x5A);
    // Plain: refused, Security Mode or not.
    const auto plain = device.exchange(write);
    TEST_ASSERT_EQUAL_UINT32(8, plain.size());
    TEST_ASSERT_EQUAL_HEX8(0x05, plain[7]);  // Read Only
    // The management user writes it ...
    const auto secured = device.exchange(write, true);
    assertBytes({0xF5, 0x00, 0x0B, 0x01, 0x5C, 0x10, 0x01}, secured);
    const auto stored = device.bau->management().referenceObjectPropertyValue(
        InterfaceObjectType::knxNetIpParameter(), static_cast<application::PropertyID>(92));
    TEST_ASSERT_EQUAL_UINT32(16, stored.size());
    TEST_ASSERT_EQUAL_HEX8(0x5A, stored[0]);
    // ... and nobody reads it, the management user included.
    for (const uint8_t pid : {uint8_t{91}, uint8_t{92}, uint8_t{93}}) {
        for (const bool managementUser : {false, true}) {
            const auto read = device.exchange({0xFC, 0x00, 0x0B, 0x01, pid, 0x10, 0x01}, managementUser);
            TEST_ASSERT_EQUAL_UINT32(8, read.size());
            TEST_ASSERT_EQUAL_HEX8(0x00, read[5] & 0xF0);
        }
    }
}
#endif
#endif

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_read_returns_the_value_after_the_request_header);
    RUN_TEST(test_read_of_element_zero_returns_the_element_count);
    RUN_TEST(test_read_of_a_missing_property_is_void_dp);
    RUN_TEST(test_read_of_a_missing_object_is_void_dp);
    RUN_TEST(test_write_confirms_with_the_request_header_and_takes_effect);
    RUN_TEST(test_write_to_a_read_only_property_is_refused);
    RUN_TEST(test_write_of_the_wrong_length_is_a_type_conflict);
    RUN_TEST(test_write_to_a_missing_property_is_void_dp);
    RUN_TEST(test_function_call_on_a_plain_property_has_no_return_code);
    RUN_TEST(test_transport_layer_requests_are_ignored);
#if KNX_SECURE_ENABLED
    RUN_TEST(test_security_mode_refuses_writes_and_protected_reads);
    RUN_TEST(test_key_material_is_not_readable);
    RUN_TEST(test_management_user_writes_in_security_mode);
#if KNX_FEATURE_NETIP
    RUN_TEST(test_ip_secure_keys_are_never_read_and_written_only_by_the_management_user);
#endif
#endif
    return UNITY_END();
}
