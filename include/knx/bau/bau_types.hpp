// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file bau_types.hpp
 * @brief The types the device (bau.hpp) and the parts it is made of share.
 *
 * A product meets them under the device's names, such as
 * BusAccessUnit::OwnerWorkHint and ManagementControl::FactoryResetCallback.
 */

#pragma once

#include "knx/config.hpp"
#include "knx/types.hpp"
#include "knx/util/inplace_function.hpp"
#include "knx/util/operation_progress.hpp"
#include "knx/util/result.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace knx {

#if KNX_FEATURE_COUPLER
namespace network {
class FilterTable;
class CouplerRoutingPolicy;
}
#endif

namespace bau {

/**
 * @brief Callback for a value from the bus for a specific communication object.
 *
 * Called when the bus updated the object: by an A_GroupValue_Write (flag W), or
 * by an A_GroupValue_Response (flag U), such as the answer to a read on init.
 *
 * This is the preferred callback for ETS-commissioned devices.  The
 * GroupObjectIndex identifies the communication object declared by the
 * firmware; the data is the raw APDU payload.
 */
using GroupObjectWriteCallback = util::InplaceFunction<void(GroupObjectIndex, std::span<const uint8_t>), ::knx::config::callbackBytes(64)>;

/**
 * @brief Callback for group value read routed to a specific communication object.
 */
using GroupObjectReadCallback = util::InplaceFunction<void(GroupObjectIndex), ::knx::config::callbackBytes(32)>;

struct OwnerWorkHint {
    size_t pendingLoopWorkItems{0};
    size_t pendingDeferredWorkItems{0};
    std::optional<uint32_t> maxSleepMs{};

    bool hasImmediateWork() const {
        return pendingLoopWorkItems > 0u || pendingDeferredWorkItems > 0u;
    }

    bool shouldCallLoop() const {
        return pendingLoopWorkItems > 0u;
    }
};

using WorkAvailableCallback = util::InplaceFunction<void(), ::knx::config::callbackBytes(32)>;

using TransmissionProgressState = util::OperationProgressState;

enum class MessageKind : uint8_t {
    Unknown = 0,
    GroupValueWrite,
    GroupValueRead,
    GroupValueResponse,
};

struct TransmissionOutcome {
    GroupAddress destination;
    MessageKind kind{MessageKind::Unknown};
    AddressType destinationType;
    util::ErrorCode result;
    uint8_t attempts{0};
};

struct TransmissionOptions {
    uint8_t maxAttempts{1};
    bool retryOnBusy{true};
    bool retryOnTimeout{true};
    bool retryOnTransmissionFailed{false};
};

enum class AutoResponseMode : uint8_t {
    Immediate = 0,
    Deferred,
};

/// The time in milliseconds, for transmit policies and rate limits.
using TimeSourceFn = util::InplaceFunction<uint32_t(), ::knx::config::callbackBytes(32)>;

/**
 * @brief A snapshot of what the lower stack has seen arrive
 *
 * Deliberately one struct spanning two layers. The question it answers —
 * "is anything reaching this device at all?" — cannot be answered from either
 * layer alone: the medium counts datagrams, the data link counts the frames it
 * recognised out of them, and a device that is being addressed but not answering
 * looks entirely different depending on which of the two has stopped moving.
 */
struct LinkDiagnostics {
    /// Data link: frames addressed to this device and delivered upward.
    uint32_t rxFrames{0};
    /// Data link: frames that arrived and were not for this device. Movement
    /// here with none in rxFrames means the bus is live and the address filter
    /// is not matching.
    uint32_t rxFilterDropped{0};
    /// Data link: frames lost for want of a receive buffer. Always 0 since the
    /// data link layer decodes into one receive frame (no pool to exhaust).
    uint32_t rxPoolDropped{0};
    /// Data link: frames that failed to decode.
    uint32_t rxDecodeFailed{0};

    /// Medium: datagrams read off the socket (KNXnet/IP ports only).
    uint64_t mediumDatagramsReceived{0};
    /// Medium: datagrams discarded because the inbound queue was full.
    uint64_t mediumDatagramsDropped{0};
    /// Medium: multicast group memberships re-issued after a long silence.
    uint64_t multicastRefreshes{0};
    /// Medium: milliseconds since the last datagram arrived. Grows without
    /// bound on a device the group is no longer being delivered to.
    uint32_t msSinceLastInbound{0};
};

/// See ManagementControl::setFactoryResetCallback().
using FactoryResetCallback = util::InplaceFunction<void(), ::knx::config::callbackBytes(16)>;

#if KNX_FEATURE_NETIP
// See the setters of these in ManagementControl.
using BackboneKeyCallback = util::InplaceFunction<void(std::span<const uint8_t> key), ::knx::config::callbackBytes(64)>;
using SecuredServiceFamilyCallback =
    util::InplaceFunction<bool(uint8_t serviceFamilyId, uint8_t securityVersion), ::knx::config::callbackBytes(64)>;
using RoutingMulticastAddressCallback = util::InplaceFunction<void(IpAddress address), ::knx::config::callbackBytes(32)>;
#endif

#if KNX_FEATURE_COUPLER
/**
 * @brief Declares this device a line/backbone coupler and publishes the
 *        Router Object (Interface Object Type 6).
 *
 * Opt-in on purpose. A plain end device that advertised a Router Object
 * would be telling ETS it performs routing it does not perform, and the
 * integrator would configure a filter table that nothing consults. Call
 * this only from a runtime that actually forwards frames between two
 * ports.
 *
 * The supplied filter table becomes the live target of
 * PID_ROUTETABLE_CONTROL, so an ETS filter-table download takes effect on
 * the same table the coupler consults. It must outlive the BAU.
 *
 * Call before init(); the object is registered and seeded during init().
 */
struct RouterRoleConfig {
    /// The coupler's own filter table. Required — without it the Router
    /// Object would be configurable but inert.
    network::FilterTable* filterTable{nullptr};

    /// PID_MEDIUM: the medium on the secondary (sub-line) side.
    /// 0 = TP1, 1 = PL110, 2 = RF, 5 = KNXnet/IP (03/05/01 §4.2.x).
    uint8_t subMedium{0};

    /// PID_MAX_APDU_LENGTH the coupler can forward.
    uint16_t maxRoutedApduLength{254};

    /// PID_HOP_COUNT applied to forwarded frames.
    uint8_t hopCount{6};

    /// PID_L2_COUPLER_TYPE bit 0: 1 = the coupler supports the "coupler
    /// mode" behaviour of PID_MAIN_LCCONFIG's PHYS_ROUT setting.
    uint8_t l2CouplerType{0x01};

    /// PID_FILTER_TABLE_USE: whether the filter table is consulted at all.
    bool filterTableInUse{true};

    /**
     * The live routing policy, if the coupler has one.
     *
     * When set, PID_MAIN_LCCONFIG / PID_SUB_LCCONFIG /
     * PID_MAIN_LCGRPCONFIG / PID_SUB_LCGRPCONFIG are seeded *from* the
     * policy rather than from fixed defaults, and a write to one of them
     * (ETS's download) is applied to it at once; 
     * ManagementControl::syncRouterRoutingConfig() does the same on demand. Without it those four properties are readable and writable
     * but change nothing, which is the state ETS cannot detect and the
     * integrator cannot debug.
     */
    network::CouplerRoutingPolicy* routingPolicy{nullptr};
};
#endif  // KNX_FEATURE_COUPLER

} // namespace bau
} // namespace knx
