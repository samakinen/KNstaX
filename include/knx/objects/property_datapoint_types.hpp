// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

#pragma once

/**
 * @file property_datapoint_types.hpp
 * @brief Datapoint Types of the interface object properties
 *
 * What A_PropertyExtDescription_Response reports in its DPT fields (03/03/07
 * §3.4.3.2). Source: the "Datapoint Type" line of each property in The KNX
 * Standard v3.0.0, 03/05/01 Resources. Only properties for which 03/05/01
 * names a Datapoint Type are listed; any other gets 0.0, as the standard
 * asks: "If no DPT is available, both DPT fields shall be set to zero."
 *
 * Where 03/05/01 gives a name and an identifier that disagree
 * (PID_DOWNLOAD_COUNTER: "DPT_Value_2_Ucount (DPT_ID = 7.010)"), the name
 * wins: DPT_Value_2_Ucount is 7.001 in 03/07/02.
 */

#include "knx/application/property.hpp"
#include "knx/config.hpp"
#include "knx/types.hpp"

#include <cstdint>

namespace knx {
namespace objects {

struct PropertyDatapointType {
    uint16_t main{0};
    uint16_t sub{0};
};

namespace detail {

inline constexpr uint8_t kAnyObjectType = 0xFF;
/// A sub number of 1000 or above is stored as 1000 + the low seven bits.
inline constexpr uint8_t kSubFrom1000 = 0x80;

/// Four octets an entry. The general properties (03/05/01 §4.2) hold for
/// every object type.
struct PropertyDatapointTypeEntry {
    uint8_t objectType;
    uint8_t pid;
    uint8_t main;
    uint8_t sub;

    constexpr PropertyDatapointTypeEntry(uint8_t type, uint8_t id, uint8_t mainNumber, uint16_t subNumber)
        : objectType(type), pid(id), main(mainNumber),
          sub(subNumber >= 1000 ? static_cast<uint8_t>(kSubFrom1000 | (subNumber - 1000))
                                : static_cast<uint8_t>(subNumber)) {}
};

inline constexpr PropertyDatapointTypeEntry kPropertyDatapointTypes[] = {
    // General properties, 03/05/01 §4.2.
    {kAnyObjectType, 1, 7, 10},     // PID_OBJECT_TYPE: DPT_PropDataType
    {kAnyObjectType, 2, 28, 1},     // PID_OBJECT_NAME: DPT_UTF-8
    {kAnyObjectType, 11, 221, 1},   // PID_SERIAL_NUMBER: DPT_SerNum
    {kAnyObjectType, 14, 21, 2},    // PID_DEVICE_CONTROL: DPT_Device_Control
    {kAnyObjectType, 21, 28, 1},    // PID_DESCRIPTION: DPT_UTF-8
    {kAnyObjectType, 25, 217, 1},   // PID_VERSION: DPT_Version
    {kAnyObjectType, 28, 20, 11},   // PID_ERROR_CODE: DPT_ErrorClass_System
    {kAnyObjectType, 30, 7, 1},     // PID_DOWNLOAD_COUNTER: DPT_Value_2_Ucount

    // Device Object (0), 03/05/01 §4.3.
    {0, 67, 7, 12},                 // PID_PSU_TYPE: DPT_UElCurrentmA
    {0, 68, 1, 1},                  // PID_PSU_STATUS: DPT_Switch
    {0, 69, 20, 8},                 // PID_PSU_ENABLE: DPT_PSUMode
    {0, 71, 7, 1},                  // PID_IO_LIST: DPT_Value_2_Ucount

#if KNX_FEATURE_COUPLER
    // Router Object (6), 03/05/01 §4.5.
    {6, 63, 20, 1004},              // PID_MEDIUM: DPT_Medium
    {6, 67, 1, 2},                  // PID_FILTER_TABLE_USE: DPT_Bool
#endif

#if KNX_FEATURE_NETIP
    // cEMI Server Object (8), 03/05/01 §4.7.
    {8, 52, 20, 1000},              // PID_COMM_MODE: DPT_CommMode
    {8, 53, 22, 1000},              // PID_MEDIUM_AVAILABILITY: DPT_Media
    {8, 54, 20, 1001},              // PID_ADD_INFO_TYPES: DPT_AddInfoTypes
    {8, 55, 7, 1},                  // PID_TIME_BASE: DPT_Value_2_Ucount
#endif
};

} // namespace detail

/// The Datapoint Type of @p propertyId of @p objectType, 0.0 when 03/05/01
/// names none (see the file comment).
constexpr PropertyDatapointType propertyDatapointType(InterfaceObjectType objectType,
                                                      application::PropertyID propertyId)
{
    const auto pid = static_cast<uint16_t>(propertyId);
    for (const auto& entry : detail::kPropertyDatapointTypes) {
        if (entry.pid != pid
            || (entry.objectType != detail::kAnyObjectType && entry.objectType != objectType.value())) {
            continue;
        }
        const uint16_t sub = (entry.sub & detail::kSubFrom1000) != 0
            ? static_cast<uint16_t>(1000 + (entry.sub & 0x7Fu))
            : entry.sub;
        return {entry.main, sub};
    }
    return {};
}

} // namespace objects
} // namespace knx
