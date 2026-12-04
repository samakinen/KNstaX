// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file group_ack_filter.hpp
 * @brief The coupler's layer-2 acknowledge rules, for group and for
 *        point-to-point frames, in a form a receive ISR can evaluate.
 *
 * A coupler acknowledges a group-addressed frame it is going to route — or,
 * with GROUP_IACK_ROUT = 0, every multicast frame (03/05/01 §4.5.5, bit 5) —
 * in addition to the frames its own group address table subscribes to; the
 * acknowledge conditions are OR-ed (03/03/03 §2.4.2.4.4). On TP1 the
 * acknowledge is sent about 15 bit times after the frame, from the receive
 * interrupt, so the routing condition has to be reduced to something that can
 * be decided there: one mode per address range and, for GROUP_ROUT, a look-up
 * in the Filter Table bit field.
 *
 * Point-to-point frames follow PHYS_IACK (03/05/01 §4.5.5, bits 6-7): in
 * normal mode the frames that will be routed are acknowledged, which for a
 * line or backbone coupler comes down to whether the destination lies inside
 * or outside the coupler's own subnetwork (03/03/03 §2.4.2.4.2, §2.4.2.4.3);
 * mode 2 acknowledges all of them and mode 3 refuses all of them with NACK,
 * the coupler's own address included ("the Coupler shall be protected").
 * Otherwise the coupler's own address is acknowledged by the backend's
 * own-address rule.
 *
 * The coupler owns the instances and re-derives them whenever its
 * configuration changes; the ISR only reads them. Every field is at most two
 * aligned octets or a pointer, so a concurrent update is never seen torn.
 */

#pragma once

#include <cstdint>

namespace knx {
namespace physical {

struct GroupAckFilter {
    enum class Mode : uint8_t {
        Never = 0,   ///< not routed (GROUP_LOCK, or the routing condition is false)
        Always = 1,  ///< routed without evaluation, or GROUP_IACK_ROUT = 0
        FilterTable = 2,  ///< routed iff the Filter Table bit is set
    };

    /// Filter Table Realisation Type 3 bit field (8 192 octets), or null.
    const uint8_t* filterTable{nullptr};
    /// Group addresses 0001h…6FFFh (GROUP_6FFF).
    Mode low{Mode::Never};
    /// Group addresses 7000h…FFFFh (GROUP_7000).
    Mode high{Mode::Never};

    enum class IndividualMode : uint8_t {
        Never = 0,              ///< not routed (PHYS_LOCK)
        Always = 1,             ///< PHYS_IACK = 2, or routed without evaluation
        Nack = 2,               ///< PHYS_IACK = 3: every point-to-point frame NACKed
        InsideSubnetwork = 3,   ///< routed when (destination & mask) == subnetwork
        OutsideSubnetwork = 4,  ///< routed when (destination & mask) != subnetwork
    };

    enum class Acknowledge : uint8_t { None, Ack, Nack };

    IndividualMode individual{IndividualMode::Never};
    /// FF00h for a line coupler (area + line), F000h for a backbone coupler.
    uint16_t subnetworkMask{0};
    /// The coupler's own address masked with subnetworkMask.
    uint16_t subnetwork{0};

    /// The acknowledge of a point-to-point frame to @p address on the
    /// coupler's behalf. The individual broadcast FFFFh is outside this rule.
    [[gnu::always_inline]] Acknowledge individualAcknowledge(uint16_t address) const noexcept
    {
        switch (individual) {
            case IndividualMode::Always:
                return Acknowledge::Ack;
            case IndividualMode::Nack:
                return Acknowledge::Nack;
            case IndividualMode::InsideSubnetwork:
                return (address & subnetworkMask) == subnetwork ? Acknowledge::Ack : Acknowledge::None;
            case IndividualMode::OutsideSubnetwork:
                return (address & subnetworkMask) != subnetwork ? Acknowledge::Ack : Acknowledge::None;
            case IndividualMode::Never:
                break;
        }
        return Acknowledge::None;
    }

    /// Whether a group frame to @p address is acknowledged on the coupler's
    /// behalf. Broadcast (0000h) is outside this rule.
    [[gnu::always_inline]] bool acknowledges(uint16_t address) const noexcept
    {
        const Mode mode = address <= 0x6FFFu ? low : high;
        if (mode == Mode::Always) {
            return true;
        }
        if (mode == Mode::FilterTable && filterTable != nullptr) {
            return ((filterTable[address >> 3] >> (address & 0x07u)) & 0x01u) != 0u;
        }
        return false;
    }
};

} // namespace physical
} // namespace knx
