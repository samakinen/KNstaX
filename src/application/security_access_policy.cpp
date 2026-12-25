// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file security_access_policy.cpp
 * @brief KNX Access Policies for management services (03/4/1 §6.2).
 */

#include "knx/application/security_access_policy.hpp"

namespace knx {
namespace application {

namespace {

/// PIDs of the Security Interface Object (03/05/01 Table 99).
enum : uint16_t {
    kPidObjectType = 1,
    kPidObjectName = 2,
    kPidLoadStateControl = 5,
    kPidSecurityMode = 51,
    kPidP2PKeyTable = 52,
    kPidGroupKeyTable = 53,
    kPidSecurityIndividualAddressTable = 54,
    kPidSecurityFailuresLog = 55,
    kPidToolKey = 56,
    kPidSecurityReport = 57,
    kPidSecurityReportControl = 58,
    kPidSequenceNumberSending = 59,
    kPidZoneKeyTable = 60,
    kPidGoSecurityFlags = 61,
};

}  // namespace

bool securityObjectAccessPermitted(uint16_t propertyId,
                                   bool write,
                                   bool securityModeEnabled,
                                   const RequestSecurity& security) noexcept
{
    // Role "Tool" with authentication and confidentiality: the single client
    // the 00C/00C and 04C policies of this object admit.
    if (security.toolSecured()) {
        return true;
    }

    // No unprotected write reaches any property of this object — not the key
    // tables, not the Tool Key, and above all not PID_SECURITY_MODE, whose
    // §6.3.5 wording holds "regardless of its value". With Security Mode off
    // authentication alone is enough for the ones below.
    if (write) {
        switch (propertyId) {
            case kPidLoadStateControl:  // 15F/04C
            case kPidSecurityMode:
                return !securityModeEnabled && security.secured && security.toolAccess;
            case kPidSecurityFailuresLog:  // 1FF/0CC
            case kPidSecurityReport:
                return security.confidential() || (!securityModeEnabled && security.secured);
            default:
                return false;
        }
    }

    switch (propertyId) {
        // 3FF/0CC: the object's identity is readable by anyone, and ETS reads
        // it while enumerating interface objects, before any secure link
        // exists.
        case kPidObjectType:
        case kPidObjectName:
        // Reading the load state and the security mode leaks no key material,
        // and ETS reads both in plain while it has nothing to secure with yet.
        // Once Security Mode is on, propertyReadPermitted() asks for A+C.
        case kPidLoadStateControl:
        case kPidSecurityMode:
        // The failure counters and the report bits exist to be observed; they
        // are diagnostics, not credentials.
        case kPidSecurityFailuresLog:
        case kPidSecurityReport:
            return true;

        // Everything else is key material or the state that protects it:
        // PID_P2P_KEY_TABLE, PID_GRP_KEY_TABLE, PID_ZONE_KEY_TABLE and
        // PID_TOOL_KEY hold keys outright; the Security Individual Address
        // Table and PID_SEQUENCE_NUMBER_SENDING hold the sequence numbers that
        // make replay detectable; PID_GO_SECURITY_FLAGS says which group
        // objects are protected at all.
        case kPidP2PKeyTable:
        case kPidGroupKeyTable:
        case kPidSecurityIndividualAddressTable:
        case kPidToolKey:
        case kPidSequenceNumberSending:
        case kPidZoneKeyTable:
        case kPidGoSecurityFlags:
        case kPidSecurityReportControl:
        default:
            // Default-deny: a property added to this object later is treated as
            // sensitive until someone decides otherwise.
            return false;
    }
}

bool propertyReadPermitted(uint16_t objectType,
                           uint16_t propertyId,
                           bool securityModeEnabled,
                           const RequestSecurity& security) noexcept
{
    if (!securityModeEnabled || security.toolSecured()) {
        return true;
    }

    constexpr uint16_t kDevice = 0;
    constexpr uint16_t kApplicationProgram = 3;
    constexpr uint16_t kRouter = 6;
    constexpr uint16_t kCemiServer = 8;
    switch (objectType) {
        case kDevice:
            switch (propertyId) {
                case 56:  // PID_MAX_APDU_LENGTH: needed to size a secured request
                    return true;
                case 57:  // PID_SUBNET_ADDR
                case 58:  // PID_DEVICE_ADDR
                case 70:  // PID_DOMAIN_ADDRESS
                case 82:  // PID_RF_DOMAIN_ADDRESS
                    return false;
                default:
                    break;
            }
            break;
        case kApplicationProgram:
            if (propertyId == 52) {  // PID_OPERATION_MODE
                return false;
            }
            break;
        case kRouter:
            switch (propertyId) {
                case 51:  // PID_MEDIUM_STATUS
                case 58:  // PID_MAX_APDU_LENGTH_ROUTING
                    return true;
                case 80:  // PID_SECURITY_ROUTING_CONTROL and the proxy key tables
                case 81:
                case 82:
                case 83:
                    return false;
                default:
                    break;
            }
            break;
        case kCemiServer:
            switch (propertyId) {
                case 51:  // PID_MEDIUM_TYPE
                case 52:  // PID_COMM_MODE
                case 53:  // PID_MEDIUM_AVAILABILITY
                case 57:  // PID_CEMI_SERVER_SNA
                case 58:  // PID_CEMI_SERVER_DEVICE_ADDRESS
                case 68:  // PID_MAX_INTERFACE_APDU_LENGTH
                    return true;
                default:
                    break;
            }
            break;
        default:
            break;
    }
    return security.confidential();
}

bool managementServicePermitted(APCIService service,
                                bool securityModeEnabled,
                                const RequestSecurity& security) noexcept
{
    if (!securityModeEnabled) {
        // Without this half of every policy a secure-capable device could
        // never be commissioned the first time.
        return true;
    }
    switch (service) {
        case APCIService::DeviceDescriptorRead:
        case APCIService::MemoryRead:
        case APCIService::MemoryExtendedRead:
            return security.confidential();

        case APCIService::ADCRead:
        case APCIService::PropertyValueWrite:
        case APCIService::PropertyExtValueWriteCon:
        case APCIService::PropertyExtValueWriteUnCon:
        case APCIService::FunctionPropertyCommand:
        case APCIService::FunctionPropertyExtCommand:
        case APCIService::MemoryWrite:
        case APCIService::MemoryExtendedWrite:
        case APCIService::IndividualAddressWrite:
        case APCIService::IndividualAddressSerialNumberWrite:
        case APCIService::DomainAddressSerialNumberWrite:
        case APCIService::NetworkParameterWrite:
        case APCIService::SystemNetworkParameterWrite:
        case APCIService::KeyWrite:
        case APCIService::Restart:
            // "Full management access to the device is possible even in device
            // security mode if KNX data security is used together with the tool
            // key", and only then.
            return security.toolSecured();

        default:
            return true;
    }
}

} // namespace application
} // namespace knx
