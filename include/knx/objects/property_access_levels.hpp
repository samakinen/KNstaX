// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

#pragma once

/**
 * @file property_access_levels.hpp
 * @brief Read and write access levels of the interface object properties
 *
 * The levels a property description reports, and that the property services
 * enforce against the partner's current access level (A_Authorize, 03/03/07
 * §3.5.7: 0 is the most privileged level).
 *
 * Source: The KNX Standard v3.0.0, Volume 6 Profiles, Annex A (the mask 07B0h
 * column; 57B0h for the KNXnet/IP Parameter Object; the coupler column of mask
 * 0912h for the Router and LTE objects; "FEC General" for the E-Mode objects),
 * overridden by the KNX Data Security profile (§9.1.2.6), and the explicit
 * access-level lines of 03/05/01, 03/08/03 and 03/08/09. Annex A gives
 * recommended defaults on the four-level scale (0 system manufacturer, 1
 * product manufacturer, 2 configuration by ETS, 3 runtime).
 *
 * A property not listed here has no level in the standard ("any Property ...
 * not listed is optional", Volume 6 A.1.2.1) and gets the runtime level 3 for
 * reading and writing, which is also what nearly every listed property has:
 * the table holds only the exceptions. A property that cannot be written
 * reports write level 0, whatever the table says.
 */

#include "knx/application/property.hpp"
#include "knx/types.hpp"

#include <cstdint>

namespace knx {
namespace objects {

struct PropertyAccessLevels {
    uint8_t read{3};
    uint8_t write{3};
};

namespace detail {

/// pid 0 stands for every PID of the object not listed separately.
struct PropertyAccessLevelEntry {
    uint16_t objectType;
    uint8_t pid;
    uint8_t read;
    uint8_t write;
};

inline constexpr PropertyAccessLevelEntry kPropertyAccessLevels[] = {
    // Device Object (0). PID_PROGMODE 3/2 is the Data Security profile's
    // value (§9.1.2.6.2; A.2.3 has 3/3).
    {0, 54, 3, 2},   // PID_PROGMODE
    {0, 78, 3, 1},   // PID_HARDWARE_TYPE

    // Router Object (6), coupler column of A.3.3.
    {6, 5, 3, 0},    // PID_LOAD_STATE_CONTROL
    {6, 52, 3, 2},   // PID_MAIN_LCCONFIG
    {6, 53, 3, 2},   // PID_SUB_LCCONFIG
    {6, 54, 3, 2},   // PID_MAIN_LCGRPCONFIG
    {6, 55, 3, 2},   // PID_SUB_LCGRPCONFIG
    {6, 56, 3, 2},   // PID_ROUTETABLE_CONTROL
    {6, 57, 3, 0},   // PID_COUPL_SERV_CONTROL
    {6, 61, 3, 2},   // PID_HOP_COUNT
    {6, 67, 3, 2},   // PID_FILTER_TABLE_USE
    {6, 104, 3, 2},  // PID_PL110_SBC_CONTROL
    {6, 112, 3, 2},  // PID_RF_SBC_CONTROL
    {6, 120, 2, 2},  // PID_IP_SBC_CONTROL

    // LTE Address Routing Table Object (7), A.3.4.
    {7, 51, 3, 0},   // PID_LTE_ROUTESELECT
    {7, 52, 3, 0},   // PID_LTE_ROUTETABLE

    // cEMI Server Object (8), 03/05/01.
    {8, 58, 3, 2},   // PID_CEMI_SERVER_DEVICE_ADDRESS

    // KNXnet/IP Parameter Object (11), 57B0h column of A.2.9 and 03/08/09.
    {11, 56, 3, 1},  // PID_IP_CAPABILITIES
    {11, 78, 3, 1},  // PID_ROUTING_BUSY_WAIT_TIME
    {11, 91, 2, 2},  // PID_BACKBONE_KEY (not readable at all)
    {11, 94, 3, 2},  // PID_SECURED_SERVICE_FAMILIES
    {11, 95, 3, 2},  // PID_MULTICAST_LATENCY_TOLERANCE
    {11, 96, 3, 2},  // PID_SYNC_LATENCY_FRACTION
    {11, 97, 2, 2},  // PID_TUNNELLING_USERS

    // E-Mode Channel objects (14, 15) and the Text Catalogue (16): "FEC
    // General" of A.4. Their descriptions are written by the manufacturer.
    {14, 0, 3, 1},
    {14, 66, 3, 3},  // PID_GO_DIAGNOSTICS
    {15, 0, 3, 1},
    {15, 66, 3, 3},  // PID_GO_DIAGNOSTICS
    {16, 0, 3, 1},
    {16, 52, 3, 3},  // PID_LOCALE_SELECTION

    // Security Interface Object (17), Data Security profile §9.1.2.6.
    // Which of these may be read or written in plain at all is the Access
    // Policy's decision (security_access_policy), on top of the level.
    {17, 5, 2, 2},   // PID_LOAD_STATE_CONTROL
    {17, 51, 2, 2},  // PID_SECURITY_MODE
    {17, 52, 2, 2},  // PID_P2P_KEY_TABLE
    {17, 53, 2, 2},  // PID_GRP_KEY_TABLE
    {17, 54, 2, 2},  // PID_SECURITY_INDIVIDUAL_ADDRESS_TABLE
    {17, 55, 3, 2},  // PID_SECURITY_FAILURES_LOG
    {17, 56, 2, 2},  // PID_TOOL_KEY (not readable at all)
    {17, 57, 3, 2},  // PID_SECURITY_REPORT
    {17, 58, 2, 2},  // PID_SECURITY_REPORT_CONTROL
    {17, 59, 2, 2},  // PID_SEQUENCE_NUMBER_SENDING
    {17, 60, 2, 2},  // PID_ZONE_KEY_TABLE
    {17, 61, 2, 2},  // PID_GO_SECURITY_FLAGS
};

} // namespace detail

/// The levels of @p propertyId of @p objectType (see the file comment).
constexpr PropertyAccessLevels propertyAccessLevels(InterfaceObjectType objectType,
                                                    application::PropertyID propertyId,
                                                    bool writeable)
{
    const auto pid = static_cast<uint8_t>(propertyId);
    PropertyAccessLevels levels{};
    bool exact = false;
    for (const auto& entry : detail::kPropertyAccessLevels) {
        if (entry.objectType != objectType.value()) {
            continue;
        }
        if (entry.pid == pid) {
            levels = {entry.read, entry.write};
            exact = true;
        } else if (entry.pid == 0 && !exact) {
            levels = {entry.read, entry.write};
        }
    }
    if (!writeable) {
        levels.write = 0;
    }
    return levels;
}

} // namespace objects
} // namespace knx
