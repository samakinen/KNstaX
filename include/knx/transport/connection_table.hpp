// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file connection_table.hpp
 * @brief The transport connections a device holds open, and their state
 *
 * Each connection has its own sequence numbers, timeout and repetition state;
 * there is one per partner address. The entries are part of the table, so the
 * memory for every connection is reserved when the device is built and opening
 * or closing one allocates nothing.
 */

#pragma once

#include "knx/transport/connection_state.hpp"
#include "knx/constants.hpp"
#include "knx/config.hpp"
#include "knx/util/fixed_vector.hpp"
#include "knx/util/inplace_function.hpp"
#include "knx/util/log.hpp"
#include "knx/util/result.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace knx {
namespace transport {

/// One connection with its state.
struct ConnectionEntry {
    /// Whether this slot of the table holds a connection.
    bool open{false};

    ConnectionStateMachine stateMachine{};

    /// Which connection this is: see BasicConnectionTable::kIndexValues.
    ConnectionIndex index{ConnectionIndex::invalid()};

    /// Remote device address
    IndividualAddress remoteAddress{};

    /// Sequence number for this connection (TX)
    uint8_t sequenceNumber{0};

    /// Expected receive sequence number (RX)
    uint8_t expectedRxSeq{0};

    /// Sequence number of pending (un-ACKed) TX packet
    uint8_t pendingSeq{0};

    /// Maximum retransmission attempts for this connection
    uint8_t maxRetries{0};

    /// Last received sequence number (for duplicate detection)
    uint8_t lastReceivedSeq{0xFF};

    /// Time last activity occurred (for timeout detection)
    uint32_t lastActivityTimeMs{0};

    /// Pending retransmission flag
    bool pendingRetransmission{false};

    /// Data waiting for ACK
    util::FixedVector<uint8_t, config::MAX_APDU_LENGTH> pendingData;

    /// APCI for pending retransmission (raw 10-bit value)
    uint16_t pendingApciRaw{0};

    /// Telegram priority for this connection, mirrored from the remote's frames.
    /// All frames we send on the connection (T_ACK/T_NAK/T_Disconnect/data) use it.
    Priority priority{Priority::System};

    /// Priority the pending (un-ACKed) TX packet was originally sent with
    Priority pendingPriority{Priority::System};

    /// Retransmission count for current packet
    uint8_t retransmitCount{0};

    /// Time of last transmission (for retransmit timeout)
    uint32_t lastTxTimeMs{0};

    /// Acknowledge timeout in milliseconds. 03_03_04 §5 has one fixed
    /// acknowledge timeout (3 s) for every repetition; it does not back off.
    uint32_t retransmitTimeoutMs{constants::timing::ACK_TIMEOUT_MS};
};

/**
 * @brief A connection the table has closed on its own (A6 still to be sent)
 *
 * The table cannot transmit, so it hands back what the transport layer needs
 * to send the T_Disconnect that 03_03_04 action A6 requires.
 */
struct ClosedConnection {
    ConnectionIndex index;
    IndividualAddress remoteAddress;
    Priority priority;
};

/**
 * @brief Up to @p Capacity transport connections
 *
 * The device's own table is ConnectionTable, sized by KNX_TRANSPORT_CONNECTIONS.
 *
 * KNX 03/03/04: "This state machine is designed for only one connection at a
 * time. To use more than one connection at a time several state machines are
 * needed, one for each connection." An end device has one. Accepting a second
 * would let two management clients interleave downloads into the same device,
 * each believing it had exclusive access: a failure that corrupts commissioning
 * silently. Only a device that legitimately multiplexes raises the number.
 *
 * @thread_safety NOT thread-safe: used by the stack's owner task only.
 */
template <size_t Capacity>
class BasicConnectionTable {
public:
    /// Values a connection index takes, one after the other. More than the
    /// table holds: an index kept by an unfinished send must not name the
    /// connection that took the closed one's place.
    static constexpr uint8_t kIndexValues = 16;
    static_assert(Capacity >= 1 && Capacity <= kIndexValues, "between 1 and 16 connections");

    static constexpr size_t kCapacity = Capacity;

    using ClosedConnections = util::FixedVector<ClosedConnection, Capacity>;
    using ConnectionIndices = util::FixedVector<ConnectionIndex, Capacity>;

    /// Called with the partner's address whenever a connection leaves the
    /// table, whichever path closed it: T_Disconnect from either side, the
    /// connection timeout, or repetitions used up. 03/03/07 §3.5.7: the access
    /// level a partner authorised for "shall be valid until the connection is
    /// released".
    using ClosedObserver = util::InplaceFunction<void(const IndividualAddress&), ::knx::config::callbackBytes(32)>;
    void setClosedObserver(ClosedObserver observer) { _closedObserver = std::move(observer); }

    /// Empty the table without reporting anything closed: a (re)start.
    void init() {
        for (ConnectionEntry& entry : _entries) {
            entry.open = false;
        }
        _nextIndex = 0;
    }

    /// Close every connection, reporting each to the observer.
    void clear() {
        for (ConnectionEntry& entry : _entries) {
            if (entry.open) {
                close(entry);
            }
        }
    }

    size_t activeConnectionCount() const {
        size_t count = 0;
        for (const ConnectionEntry& entry : _entries) {
            count += entry.open ? 1u : 0u;
        }
        return count;
    }

    /// ResourceUnavailable when the table is full, OperationFailed when the
    /// partner already has a connection.
    util::Result<void> canCreateConnection(const IndividualAddress& remoteAddress) const {
        if (activeConnectionCount() >= Capacity) {
            return util::ErrorCode::ResourceUnavailable;
        }
        if (findConnection(remoteAddress) != nullptr) {
            return util::ErrorCode::OperationFailed;
        }
        return util::Result<void>::ok();
    }

    /// A new connection, its state machine initialised. An invalid index when
    /// the address is not valid, the partner already has a connection, or the
    /// table is full.
    ConnectionIndex createConnection(const IndividualAddress& remoteAddress, const ConnectionParams& params) {
        if (!remoteAddress.isValid()) {
            KNX_LOGE(TAG, "Invalid remote address 0x%04X", remoteAddress.raw);
            return ConnectionIndex::invalid();
        }
        ConnectionEntry* entry = nullptr;
        for (ConnectionEntry& slot : _entries) {
            if (!slot.open) {
                entry = &slot;
                break;
            }
        }
        if (entry == nullptr) {
            KNX_LOGE(TAG, "Connection table full (%u)", static_cast<unsigned>(Capacity));
            return ConnectionIndex::invalid();
        }
        if (findConnection(remoteAddress) != nullptr) {
            KNX_LOGW(TAG, "Connection already exists for address 0x%04X", remoteAddress.raw);
            return ConnectionIndex::invalid();
        }

        ConnectionParams adjustedParams = params;
        adjustedParams.remoteAddress = remoteAddress;
        if (entry->stateMachine.init(adjustedParams).isError()) {
            KNX_LOGE(TAG, "Failed to initialize state machine for 0x%04X", remoteAddress.raw);
            return ConnectionIndex::invalid();
        }

        // Every field: the slot may have held another connection.
        entry->index = ConnectionIndex(_nextIndex);
        entry->remoteAddress = remoteAddress;
        entry->sequenceNumber = params.initialSequence & 0x0F;
        entry->expectedRxSeq = params.initialSequence & 0x0F;
        entry->pendingSeq = 0;
        entry->maxRetries = params.maxRetries;
        entry->lastReceivedSeq = 0xFF;  // no sequence number: the first packet is not a duplicate
        entry->lastActivityTimeMs = 0;
        entry->pendingRetransmission = false;
        entry->pendingData.clear();
        entry->pendingApciRaw = 0;
        // Connection-oriented traffic defaults to System priority (matches certified
        // devices during commissioning); overwritten by the remote's actual priority
        // as soon as a frame is received on the connection.
        entry->priority = Priority::System;
        entry->pendingPriority = Priority::System;
        entry->retransmitCount = 0;
        entry->lastTxTimeMs = 0;
        entry->retransmitTimeoutMs = constants::timing::ACK_TIMEOUT_MS;
        entry->open = true;

        _nextIndex = static_cast<uint8_t>((_nextIndex + 1u) % kIndexValues);
        KNX_LOGD(TAG, "Created connection %d to address 0x%04X", entry->index.value(), remoteAddress.raw);
        return entry->index;
    }

    /// The connection with @p index, or nullptr. Valid until it is closed.
    ConnectionEntry* getConnection(ConnectionIndex index) {
        for (ConnectionEntry& entry : _entries) {
            if (entry.open && entry.index == index) {
                return &entry;
            }
        }
        return nullptr;
    }
    const ConnectionEntry* getConnection(ConnectionIndex index) const {
        return const_cast<BasicConnectionTable*>(this)->getConnection(index);
    }

    /// The connection to @p remoteAddress, or nullptr. Valid until it is closed.
    ConnectionEntry* findConnection(const IndividualAddress& remoteAddress) {
        for (ConnectionEntry& entry : _entries) {
            if (entry.open && entry.remoteAddress.raw == remoteAddress.raw) {
                return &entry;
            }
        }
        return nullptr;
    }
    const ConnectionEntry* findConnection(const IndividualAddress& remoteAddress) const {
        return const_cast<BasicConnectionTable*>(this)->findConnection(remoteAddress);
    }

    /// OperationFailed when there is no such connection.
    util::Result<void> removeConnection(ConnectionIndex index) { return remove(getConnection(index)); }
    util::Result<void> removeConnectionByAddress(const IndividualAddress& remoteAddress) {
        return remove(findConnection(remoteAddress));
    }

    /**
     * @brief Check acknowledge timeouts; call periodically
     *
     * @return The connections whose frame is to be repeated (E17 → A9)
     * @param closed Receives the connections whose repetitions are used up
     *        (E18), which are removed from the table: the caller sends the
     *        T_Disconnect that action A6 requires. May be null.
     */
    ConnectionIndices processRetransmissions(uint32_t currentTimeMs, ClosedConnections* closed = nullptr) {
        ConnectionIndices needsRetransmit;
        for (ConnectionEntry& entry : _entries) {
            // The acknowledge timeout is fixed (03_03_04 §5, A7/A9 "start the
            // acknowledge timeout timer"); each repetition waits the same 3 s.
            if (!entry.open || !entry.pendingRetransmission
                || currentTimeMs - entry.lastTxTimeMs < entry.retransmitTimeoutMs) {
                continue;
            }
            if (entry.retransmitCount < entry.maxRetries) {
                // E17 → A9: repeat the stored frame.
                (void)needsRetransmit.push_back(entry.index);
                continue;
            }
            // E18 (acknowledge timeout with rep_count >= max_rep_count) → A6:
            // CLOSED, with a T_Disconnect to the partner. Clearing the pending
            // frame but keeping the connection, as this used to do, left OPEN_IDLE
            // with a sequence number the partner never saw acknowledged, so every
            // later frame on the connection was out of step.
            KNX_LOGW(TAG, "Connection %d to 0x%04X: no T_ACK after %u repetitions, closing",
                     entry.index.value(), entry.remoteAddress.raw,
                     static_cast<unsigned>(entry.retransmitCount));
            if (closed != nullptr) {
                (void)closed->push_back(ClosedConnection{entry.index, entry.remoteAddress, entry.priority});
            }
            close(entry);
        }
        return needsRetransmit;
    }

    /**
     * @brief Close the connections that have been idle too long (E16)
     *
     * @return Those closed: the caller sends the T_Disconnect of action A6 for each
     */
    ClosedConnections processTimeouts(uint32_t currentTimeMs,
                                      uint32_t timeoutMs = constants::timing::CONNECTION_TIMEOUT_MS) {
        ClosedConnections timedOut;
        for (ConnectionEntry& entry : _entries) {
            const uint32_t idleTime = currentTimeMs - entry.lastActivityTimeMs;
            if (!entry.open || idleTime < timeoutMs) {
                continue;
            }
            KNX_LOGW(TAG, "Connection %d timed out after %lums idle",
                     entry.index.value(), static_cast<unsigned long>(idleTime));
            (void)timedOut.push_back(ClosedConnection{entry.index, entry.remoteAddress, entry.priority});
            close(entry);
        }
        return timedOut;
    }

    /// Data was sent or received on the connection at @p timeMs.
    void updateActivityTime(ConnectionIndex index, uint32_t timeMs) {
        if (ConnectionEntry* entry = getConnection(index)) {
            entry->lastActivityTimeMs = timeMs;
        }
    }

    /// The pending frame went out once more.
    util::Result<void> markDataSent(ConnectionIndex index) {
        ConnectionEntry* entry = getConnection(index);
        if (entry == nullptr) {
            return util::ErrorCode::InvalidParameter;
        }
        entry->retransmitCount++;
        entry->lastTxTimeMs = 0;  // Will be set by transport layer timer
        return util::Result<void>::ok();
    }

    /// The pending frame was acknowledged.
    util::Result<void> resetRetransmitState(ConnectionIndex index) {
        ConnectionEntry* entry = getConnection(index);
        if (entry == nullptr) {
            return util::ErrorCode::InvalidParameter;
        }
        entry->pendingRetransmission = false;
        entry->retransmitCount = 0;
        entry->lastTxTimeMs = 0;
        entry->retransmitTimeoutMs = constants::timing::ACK_TIMEOUT_MS;
        entry->pendingData.clear();
        return util::Result<void>::ok();
    }

    /// 0 when there is no such connection.
    uint8_t getRetransmitCount(ConnectionIndex index) const {
        const ConnectionEntry* entry = getConnection(index);
        return entry != nullptr ? entry->retransmitCount : uint8_t{0};
    }

    /// Whether @p seqNum repeats the last one received; a new one is recorded.
    util::Result<bool> isDuplicate(ConnectionIndex index, uint8_t seqNum) {
        ConnectionEntry* entry = getConnection(index);
        if (entry == nullptr) {
            KNX_LOGW(TAG, "isDuplicate: Connection %d not found", index.value());
            return util::ErrorCode::InvalidParameter;
        }
        seqNum &= 0x0F;
        if (entry->lastReceivedSeq == seqNum) {
            return true;
        }
        entry->lastReceivedSeq = seqNum;
        return false;
    }

private:
    [[maybe_unused]] static constexpr const char* TAG = "KNX.Transport.ConnTable";

    util::Result<void> remove(ConnectionEntry* entry) {
        if (entry == nullptr) {
            return util::ErrorCode::OperationFailed;
        }
        KNX_LOGD(TAG, "Removed connection %d (address 0x%04X)", entry->index.value(), entry->remoteAddress.raw);
        close(*entry);
        return util::Result<void>::ok();
    }

    /// Out of the table first, then reported: the observer finds it closed.
    void close(ConnectionEntry& entry) {
        entry.open = false;
        const IndividualAddress remote = entry.remoteAddress;  // the observer may open another in its place
        if (_closedObserver) {
            _closedObserver(remote);
        }
    }

    std::array<ConnectionEntry, Capacity> _entries{};
    ClosedObserver _closedObserver;
    uint8_t _nextIndex{0};
};

/// The connections a device accepts at once (KNX_TRANSPORT_CONNECTIONS).
using ConnectionTable = BasicConnectionTable<config::TRANSPORT_CONNECTIONS>;

} // namespace transport
} // namespace knx
