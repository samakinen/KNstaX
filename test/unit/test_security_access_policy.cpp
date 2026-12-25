// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

#include "unity.h"

#include "knx/application/security_access_policy.hpp"

// ============================================================================
// KNX Access Policies (03/4/1 §6.2) for the services and Resources that can
// undo a device's security.
//
// The rule these tests exist for is 03/05/01 §6.3.5: PID_SECURITY_MODE "shall
// only be writeable using Secure Communication, regardless of its value. […]
// Even if Security Mode is disabled, it shall only be possible to enable it by
// using secure communication."  Everything else here follows the same reading
// applied to the rest of the Security Interface Object (00C/00C) and to the
// management services whose write policy is 00C or 0CC.
// ============================================================================

using namespace knx;
using namespace knx::application;

namespace {

/// PIDs of the Security Interface Object (03/05/01 Table 99).
constexpr uint16_t kPidObjectType = 1;
constexpr uint16_t kPidLoadStateControl = 5;
constexpr uint16_t kPidSecurityMode = 51;
constexpr uint16_t kPidP2PKeyTable = 52;
constexpr uint16_t kPidGroupKeyTable = 53;
constexpr uint16_t kPidSecurityIndividualAddressTable = 54;
constexpr uint16_t kPidToolKey = 56;
constexpr uint16_t kPidSecurityReportControl = 58;
constexpr uint16_t kPidSequenceNumberSending = 59;
constexpr uint16_t kPidZoneKeyTable = 60;
constexpr uint16_t kPidGoSecurityFlags = 61;

constexpr RequestSecurity kPlain{};
constexpr RequestSecurity kSecuredNoTool{true, false, true};
constexpr RequestSecurity kToolAuthOnly{true, true, false};
constexpr RequestSecurity kToolSecured{true, true, true};

constexpr bool kWrite = true;
constexpr bool kRead = false;
constexpr bool kModeOn = true;
constexpr bool kModeOff = false;

} // namespace

void setUp(void) {}
void tearDown(void) {}

// --- PID_SECURITY_MODE, the reported bug ------------------------------------

void test_security_mode_write_needs_secure_communication(void) {
    TEST_ASSERT_FALSE(securityObjectAccessPermitted(kPidSecurityMode, kWrite, kModeOn, kPlain));
    TEST_ASSERT_TRUE(securityObjectAccessPermitted(kPidSecurityMode, kWrite, kModeOn, kToolSecured));
}

// The Role matters, not merely the fact that something was encrypted: a device
// that has a P2P link with some other device must not let that device rewrite
// the security mode.
void test_security_mode_write_needs_the_tool_role(void) {
    TEST_ASSERT_FALSE(securityObjectAccessPermitted(kPidSecurityMode, kWrite, kModeOn, kSecuredNoTool));
}

// The "A" column of the policy is not the "A+C" column: authentication without
// confidentiality does not satisfy 15F/04C.
void test_security_mode_write_needs_confidentiality(void) {
    TEST_ASSERT_FALSE(securityObjectAccessPermitted(kPidSecurityMode, kWrite, kModeOn, kToolAuthOnly));
}

// 15F/04C: with Security Mode off authentication alone is enough, for the Tool
// only; the failures log and the report (1FF/0CC) take any secured partner.
// Plain never is, and the key material (00C/00C) stays A+C.
void test_authentication_alone_opens_what_the_mode_off_policies_say(void) {
    for (const uint16_t pid : {kPidLoadStateControl, kPidSecurityMode}) {
        TEST_ASSERT_TRUE(securityObjectAccessPermitted(pid, kWrite, kModeOff, kToolAuthOnly));
        TEST_ASSERT_FALSE(securityObjectAccessPermitted(pid, kWrite, kModeOff, kSecuredNoTool));
        TEST_ASSERT_FALSE(securityObjectAccessPermitted(pid, kWrite, kModeOff, kPlain));
    }
    for (const uint16_t pid : {uint16_t{55}, uint16_t{57}}) {
        TEST_ASSERT_TRUE(securityObjectAccessPermitted(pid, kWrite, kModeOff, kToolAuthOnly));
        TEST_ASSERT_TRUE(securityObjectAccessPermitted(pid, kWrite, kModeOff, kSecuredNoTool));
        TEST_ASSERT_FALSE(securityObjectAccessPermitted(pid, kWrite, kModeOff, kPlain));
        TEST_ASSERT_FALSE(securityObjectAccessPermitted(pid, kWrite, kModeOn, kToolAuthOnly));
        TEST_ASSERT_TRUE(securityObjectAccessPermitted(pid, kRead, kModeOff, kPlain));
    }
    for (const uint16_t pid : {kPidToolKey, kPidGroupKeyTable, kPidSecurityReportControl}) {
        TEST_ASSERT_FALSE(securityObjectAccessPermitted(pid, kWrite, kModeOff, kToolAuthOnly));
        TEST_ASSERT_FALSE(securityObjectAccessPermitted(pid, kRead, kModeOff, kToolAuthOnly));
    }
}

// ETS reads the mode before it has any secure link to read it over — that is
// how it finds out whether the device is already commissioned securely.
void test_security_mode_read_stays_open(void) {
    TEST_ASSERT_TRUE(securityObjectAccessPermitted(kPidSecurityMode, kRead, kModeOn, kPlain));
}

// --- Key material -----------------------------------------------------------

// 03/05/01 §1.3: "Devices must protect critical security information like keys,
// permission tables etc. from any access." A plain A_PropertyValue_Read of
// PID_TOOL_KEY handed the caller the device's tool credentials outright.
void test_key_material_is_not_readable_in_plain(void) {
    const uint16_t secrets[] = {
        kPidToolKey,
        kPidP2PKeyTable,
        kPidGroupKeyTable,
        kPidZoneKeyTable,
        kPidSecurityIndividualAddressTable,
        kPidSequenceNumberSending,
        kPidSecurityReportControl,
        kPidGoSecurityFlags,
    };
    for (uint16_t pid : secrets) {
        TEST_ASSERT_FALSE(securityObjectAccessPermitted(pid, kRead, kModeOn, kPlain));
        TEST_ASSERT_FALSE(securityObjectAccessPermitted(pid, kWrite, kModeOn, kPlain));
        TEST_ASSERT_FALSE(securityObjectAccessPermitted(pid, kRead, kModeOn, kSecuredNoTool));
        TEST_ASSERT_TRUE(securityObjectAccessPermitted(pid, kRead, kModeOn, kToolSecured));
        TEST_ASSERT_TRUE(securityObjectAccessPermitted(pid, kWrite, kModeOn, kToolSecured));
    }
}

// A property nobody has classified yet must not become a hole the moment it is
// added to this object.
void test_unknown_security_property_defaults_to_denied(void) {
    constexpr uint16_t kNotYetSpecified = 200;
    TEST_ASSERT_FALSE(securityObjectAccessPermitted(kNotYetSpecified, kRead, kModeOn, kPlain));
    TEST_ASSERT_TRUE(securityObjectAccessPermitted(kNotYetSpecified, kRead, kModeOn, kToolSecured));
}

// --- Object identity and load state -----------------------------------------

// 3FF/0CC: ETS enumerates interface objects before any secure link exists, so
// the object's own type must stay readable.
void test_object_identity_stays_readable(void) {
    TEST_ASSERT_TRUE(securityObjectAccessPermitted(kPidObjectType, kRead, kModeOn, kPlain));
    TEST_ASSERT_FALSE(securityObjectAccessPermitted(kPidObjectType, kWrite, kModeOn, kPlain));
}

// §6.3.4: the Load Control gates the key tables, so only the Role "Tool" drives
// it — but reading the resulting state leaks nothing.
void test_load_state_readable_but_not_drivable_in_plain(void) {
    TEST_ASSERT_TRUE(securityObjectAccessPermitted(kPidLoadStateControl, kRead, kModeOn, kPlain));
    TEST_ASSERT_FALSE(securityObjectAccessPermitted(kPidLoadStateControl, kWrite, kModeOn, kPlain));
    TEST_ASSERT_TRUE(securityObjectAccessPermitted(kPidLoadStateControl, kWrite, kModeOn, kToolSecured));
}

// --- Management services at large --------------------------------------------

// With Security Mode off the device is an ordinary plain device: this is the
// state it is commissioned from, and refusing plain management here would make
// it impossible to ever secure.
void test_management_writes_stay_open_while_security_mode_is_off(void) {
    TEST_ASSERT_TRUE(managementServicePermitted(APCIService::PropertyValueWrite, false, kPlain));
    TEST_ASSERT_TRUE(managementServicePermitted(APCIService::MemoryWrite, false, kPlain));
    TEST_ASSERT_TRUE(managementServicePermitted(APCIService::Restart, false, kPlain));
    TEST_ASSERT_TRUE(managementServicePermitted(APCIService::IndividualAddressWrite, false, kPlain));
    // The one that stalled a real ETS6 download: ETS sends A_Authorize_Request
    // in the clear to a device its project does not treat as secure, and a
    // device that refuses it drops the APDU with no answer, so ETS waits out
    // its timeout and disconnects mid-commissioning.
    TEST_ASSERT_TRUE(managementServicePermitted(APCIService::AuthorizeRequest, false, kPlain));
    TEST_ASSERT_TRUE(managementServicePermitted(APCIService::KeyWrite, false, kPlain));
}

// "Full management access to the device is possible even in device security
// mode if KNX data security is used together with the tool key" — so without
// it, none.
void test_management_writes_need_the_tool_key_once_security_mode_is_on(void) {
    const APCIService services[] = {
        APCIService::PropertyValueWrite,
        APCIService::PropertyExtValueWriteCon,
        APCIService::PropertyExtValueWriteUnCon,
        APCIService::FunctionPropertyCommand,
        APCIService::FunctionPropertyExtCommand,
        APCIService::MemoryWrite,
        APCIService::MemoryExtendedWrite,
        APCIService::IndividualAddressWrite,
        APCIService::IndividualAddressSerialNumberWrite,
        APCIService::NetworkParameterWrite,
        APCIService::SystemNetworkParameterWrite,
        APCIService::KeyWrite,
        APCIService::Restart,
    };
    for (APCIService service : services) {
        TEST_ASSERT_FALSE(managementServicePermitted(service, true, kPlain));
        TEST_ASSERT_FALSE(managementServicePermitted(service, true, kSecuredNoTool));
        TEST_ASSERT_TRUE(managementServicePermitted(service, true, kToolSecured));
    }
}

// 3FF/3FF: answered however it arrives (conformance test 3.7.2.7).
void test_authorize_request_is_open_in_security_mode(void) {
    TEST_ASSERT_TRUE(managementServicePermitted(APCIService::AuthorizeRequest, true, kPlain));
    TEST_ASSERT_TRUE(managementServicePermitted(APCIService::AuthorizeRequest, true, kSecuredNoTool));
}

// Group communication is protected by the Group Object Security Flags and the
// group keys, not by this policy: gating it here would silence a secured
// installation's runtime traffic.
void test_group_communication_is_not_gated_as_management(void) {
    TEST_ASSERT_TRUE(managementServicePermitted(APCIService::GroupValueWrite, true, kPlain));
    TEST_ASSERT_TRUE(managementServicePermitted(APCIService::GroupValueRead, true, kPlain));
    TEST_ASSERT_TRUE(managementServicePermitted(APCIService::GroupValueResponse, true, kPlain));
}

// 3FF/0CC at data level; finding a device stays open (3FF/3FF).
void test_reads_need_confidentiality_once_security_mode_is_on(void) {
    for (const APCIService service :
         {APCIService::MemoryRead, APCIService::MemoryExtendedRead, APCIService::DeviceDescriptorRead}) {
        TEST_ASSERT_TRUE(managementServicePermitted(service, false, kPlain));
        TEST_ASSERT_FALSE(managementServicePermitted(service, true, kPlain));
        TEST_ASSERT_FALSE(managementServicePermitted(service, true, kToolAuthOnly));
        TEST_ASSERT_TRUE(managementServicePermitted(service, true, kSecuredNoTool));
        TEST_ASSERT_TRUE(managementServicePermitted(service, true, kToolSecured));
    }
    TEST_ASSERT_FALSE(managementServicePermitted(APCIService::ADCRead, true, kSecuredNoTool));
    for (const APCIService service :
         {APCIService::IndividualAddressRead, APCIService::IndividualAddressSerialNumberRead,
          APCIService::NetworkParameterRead, APCIService::SystemNetworkParameterRead,
          // Decided for each property, not here.
          APCIService::PropertyValueRead, APCIService::PropertyExtValueRead}) {
        TEST_ASSERT_TRUE(managementServicePermitted(service, true, kPlain));
    }
}

// AN193 §2.2.4.6 and 03/05/01.
void test_property_reads_follow_their_policy_in_security_mode(void) {
    struct Case {
        uint16_t objectType;
        uint16_t propertyId;
        bool plain;         // 1FF
        bool pointToPoint;  // 0CC, not 00C
    };
    const Case cases[] = {
        {0, 1, false, true},      // PID_OBJECT_TYPE
        {0, 11, false, true},     // PID_SERIAL_NUMBER
        {0, 56, true, true},      // PID_MAX_APDU_LENGTH
        {0, 57, false, false},    // PID_SUBNET_ADDR
        {0, 58, false, false},    // PID_DEVICE_ADDR
        {3, 5, false, true},      // PID_LOAD_STATE_CONTROL
        {3, 52, false, false},    // PID_OPERATION_MODE
        {6, 51, true, true},      // PID_MEDIUM_STATUS
        {6, 56, false, true},     // PID_ROUTETABLE_CONTROL
        {6, 81, false, false},    // PID_SECURITY_PROXY_GRP_KEY_TABLE
        {8, 68, true, true},      // PID_MAX_INTERFACE_APDU_LENGTH
        {8, 69, false, true},     // PID_MAX_LOCAL_APDU_LENGTH
        {11, 56, false, true},    // the numbers mean nothing on another object
        {17, 51, false, true},    // PID_SECURITY_MODE
        {50001, 56, false, true}, // a product's own object
    };
    for (const Case& c : cases) {
        TEST_ASSERT_TRUE(propertyReadPermitted(c.objectType, c.propertyId, false, kPlain));
        TEST_ASSERT_EQUAL_INT(c.plain, propertyReadPermitted(c.objectType, c.propertyId, true, kPlain));
        TEST_ASSERT_EQUAL_INT(c.plain, propertyReadPermitted(c.objectType, c.propertyId, true, kToolAuthOnly));
        TEST_ASSERT_EQUAL_INT(c.pointToPoint,
                              propertyReadPermitted(c.objectType, c.propertyId, true, kSecuredNoTool));
        TEST_ASSERT_TRUE(propertyReadPermitted(c.objectType, c.propertyId, true, kToolSecured));
    }
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_security_mode_write_needs_secure_communication);
    RUN_TEST(test_security_mode_write_needs_the_tool_role);
    RUN_TEST(test_security_mode_write_needs_confidentiality);
    RUN_TEST(test_authentication_alone_opens_what_the_mode_off_policies_say);
    RUN_TEST(test_security_mode_read_stays_open);
    RUN_TEST(test_key_material_is_not_readable_in_plain);
    RUN_TEST(test_unknown_security_property_defaults_to_denied);
    RUN_TEST(test_object_identity_stays_readable);
    RUN_TEST(test_load_state_readable_but_not_drivable_in_plain);
    RUN_TEST(test_management_writes_stay_open_while_security_mode_is_off);
    RUN_TEST(test_management_writes_need_the_tool_key_once_security_mode_is_on);
    RUN_TEST(test_authorize_request_is_open_in_security_mode);
    RUN_TEST(test_group_communication_is_not_gated_as_management);
    RUN_TEST(test_reads_need_confidentiality_once_security_mode_is_on);
    RUN_TEST(test_property_reads_follow_their_policy_in_security_mode);

    return UNITY_END();
}
