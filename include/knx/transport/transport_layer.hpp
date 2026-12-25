// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file transport_layer.hpp
 * @brief KNX transport layer (layer 4)
 * 
 * Handles connectionless transport services (T_Data_Individual, T_Data_Group).
 */

#pragma once

#include "knx/types.hpp"
#include "knx/config.hpp"
#include "knx/network/network_layer.hpp"
#include "knx/transport/connection_table.hpp"
#include "knx/protocol/tpci.hpp"
#include "knx/protocol/tpdu_codec.hpp"
#include "knx/util/inplace_function.hpp"
#include "knx/util/operation_progress.hpp"
#include "knx/util/fixed_vector.hpp"
#include "knx/util/result.hpp"
#include <atomic>
#include <array>
#include <utility>
#include <initializer_list>
#include <functional>
#include <span>
#include <vector>
#include <cstdint>

namespace knx {
namespace transport {

/**
 * @brief T_Data service types
 */
enum class TDataService {
    Individual,  // T_Data_Individual - point-to-point, connectionless
    Group,       // T_Data_Group - group communication
    Connected,   // T_Data_Connected - point-to-point on an open connection
};

/// What a T_Data frame is besides its TPDU.
struct TFrameInfo {
    // On RX: which transport service the frame arrived on. On TX: which one to
    // send it with — Connected is the only value that makes the transport layer
    // rewrite the TPCI to T_Data_Connected and put the frame on the connection.
    // 03/03/04 §5: connectionless services are mapped independently of the
    // connection state machine, so an answer to a T_Data_Individual request
    // must go back as T_Data_Individual even while a connection is open.
    TDataService service{TDataService::Group};
    IndividualAddress source{0};   // Source address
    GroupAddress destination;      // Destination (interpreted by destinationType)
    AddressType destinationType{AddressType::Group};

    // L_Data metadata (required for secure context derivation)
    bool standardFrame{true};      // True for standard, false for extended
    bool repeated{false};          // Repeat flag
    Priority priority{Priority::Low};
    bool ackRequested{true};       // Acknowledge requested
    bool confirmation{false};      // Confirmation (0=error, 1=success)
    uint8_t hopCount{6};           // Hop count
    
    uint8_t sequenceNumber{0};     // Sequence number (for connected mode)

    // The six TPCI bits the frame carries on the wire, as needed by KNX Data
    // Secure: the CCM block B0 binds TPCI/APCISec (03/03/07 Figure 101), so a
    // frame that goes out on a transport connection must be secured against the
    // TPCI it will actually carry. The transport layer resolves the connection's
    // sequence number into this field *before* the TX transform runs; on RX it
    // is filled from the received TPDU.
    uint8_t securityTpci6{0};

    // On RX: how the S-AL found the frame protected, filled in by the RX
    // transform when it unwraps an S-A_Data PDU. A frame that arrived in plain
    // keeps the all-false default, and so does every frame in a build without
    // KNX Secure. Unused on TX.
    RequestSecurity security{};
};

/// A T_Data frame to send.
struct TDataFrame : TFrameInfo {
    util::FixedVector<uint8_t, config::MAX_TPDU_LENGTH> tpdu;
};

/**
 * @brief A received T_Data frame.
 *
 * The TPDU is not copied on its way up: it stays in the data link layer's
 * receive buffer, which is the receiver's until its callback returns. The
 * layers above rewrite it where it is (decryption, the APCI's data bits), so
 * whoever wants to keep it copies it.
 */
struct TDataIndication : TFrameInfo {
    std::span<uint8_t> tpdu;

    std::span<const uint8_t> payload() const {
        if (tpdu.size() < 2) return {};
        return tpdu.subspan(2);
    }
};

/**
 * @brief Transport layer callback
 */
using TDataCallback = util::InplaceFunction<void(const TDataIndication&), ::knx::config::callbackBytes(64)>;

/**
 * @brief Hooks between the transport layer and the medium (KNX Data Secure)
 *
 * They keep the transport layer free of what is above it. An error drops the
 * frame.
 *
 * The TX hook writes the TPDU to send into @p out and returns its length, or 0
 * to send @p tpdu as it is. The RX hook replaces the TPDU where it is.
 */
using TxTransform = util::InplaceFunction<util::Result<size_t>(const TFrameInfo& frame, std::span<const uint8_t> tpdu,
                                                               std::span<uint8_t> out),
                                          ::knx::config::callbackBytes(64)>;
using RxTransform = util::InplaceFunction<util::Result<void>(TDataIndication&), ::knx::config::callbackBytes(64)>;

/**
 * @brief Monotonic millisecond clock for the connection-oriented timers
 *
 * The connection state machine needs real time for the T_ACK timeout, the
 * retransmission backoff and the 6 s connection timeout. Injected rather than
 * taken as a constructor dependency so a unit test can keep driving
 * processRetransmissions() with a synthetic timestamp instead.
 */
using TClock = util::InplaceFunction<uint32_t(), ::knx::config::callbackBytes(32)>;

/**
 * @brief Transport layer (connectionless)
 * 
 * Handles connectionless and connection-oriented transport services.
 * 
 * @thread_safety Most methods are NOT thread-safe. sendFrame() and connection 
 * management methods should be called from the same thread that calls the network 
 * layer loop. Callbacks are invoked from the network layer context.
 */
class TransportLayer {
public:
    using ProgressState = util::OperationProgressState;
    using SendProgressState = util::OperationProgressState;
    using ControlSendProgressState = util::OperationProgressState;
    using ConnectedSendProgressState = util::OperationProgressState;

    explicit TransportLayer(network::NetworkLayer& network);
    virtual ~TransportLayer();
    
    /**
     * @brief Initialize transport layer
     */
    util::Result<void> init(const IndividualAddress& ownAddress);
    
    /**
     * @brief Update transport layer own address at runtime
     */
    util::Result<void> setOwnAddress(const IndividualAddress& ownAddress);

    /**
     * @brief Close transport layer
     */
    void close();
    
    /**
     * @brief Send T_Data.req
     * @thread_safety NOT thread-safe - should be called from single thread
     */
    util::Result<void> sendFrame(const TDataFrame& frame);
    util::Result<void> beginTransmit(const TDataFrame& frame);
    util::Result<ProgressState> pollTransmit();

    /**
     * @brief Run the connection timers, when a clock is installed
     * @thread_safety NOT thread-safe - call from the same maintenance context as other poll/process methods
     */
    void processBackgroundWork();
    
    /**
     * @brief Set receive callback
     *
     * Install it before the medium is opened: a frame that arrives without one
     * is dropped, and a numbered one has been acknowledged by then.
     * @thread_safety NOT thread-safe - should be called during initialization
     * @warning Callback is invoked from network layer context - avoid blocking operations
     */
    void setReceiveCallback(TDataCallback callback);

    /**
     * @brief Be told whenever a connection closes, by whatever path
     * @thread_safety NOT thread-safe - should be called during initialization
     */
    void setConnectionClosedCallback(ConnectionTable::ClosedObserver callback) {
        _connectionTable.setClosedObserver(std::move(callback));
    }

    /**
     * @brief Set optional TX transform (applied before sending)
     * @thread_safety NOT thread-safe - should be called during initialization
     * @note Transform is called while holding internal locks - avoid blocking operations
     */
    void setTxTransform(TxTransform transform);

    /**
     * @brief Set optional RX transform (applied before delivering to upper layer)
     * @thread_safety NOT thread-safe - should be called during initialization
     * @note Transform is called while holding internal locks - avoid blocking operations
     */
    void setRxTransform(RxTransform transform);
    
    // Connection-oriented services
    
    /**
     * @brief Connect to remote device (T_Connect.req)
     * @param remoteAddress Individual address of remote device
    * @return Connection index (0-15) on success, invalid on failure
     */
    util::Result<ConnectionIndex> connect(const IndividualAddress& remoteAddress);
    util::Result<ConnectionIndex> beginConnect(const IndividualAddress& remoteAddress);
    util::Result<ControlSendProgressState> pollConnect();
    
    /**
     * @brief Disconnect from remote device (T_Disconnect.req)
     * @param connectionIndex Connection index from connect()
     * @return true on success
     */
    util::Result<void> disconnect(ConnectionIndex connectionIndex);
    
    /**
     * @brief Send data on established connection
     * @param connectionIndex Connection index
     * @param data Data to send
     * @return true on success
     */
    /**
     * @brief The six TPCI bits the next T_Data_Connected frame to @p peer will
     *        carry, or 0 when no connection to @p peer is open.
     *
     * KNX Data Secure binds the TPCI into the CCM block B0, so an APDU that is
     * secured before the transport assigns the sequence number has to ask for
     * it first (03/03/07 §5.1.3.2, NOTE 15).
     */
    uint8_t connectedTxTpci6(const IndividualAddress& peer) const;

    util::Result<void> sendConnectedData(ConnectionIndex connectionIndex, std::span<const uint8_t> data);
    util::Result<void> sendConnectedData(ConnectionIndex connectionIndex, std::initializer_list<uint8_t> data) {
        return sendConnectedData(connectionIndex, std::span<const uint8_t>(data));
    }
    util::Result<void> beginSendConnectedData(ConnectionIndex connectionIndex, std::span<const uint8_t> data);
    util::Result<void> beginSendConnectedData(ConnectionIndex connectionIndex, std::initializer_list<uint8_t> data) {
        return beginSendConnectedData(connectionIndex, std::span<const uint8_t>(data));
    }
    util::Result<ConnectedSendProgressState> pollConnectedDataSend();
    
    /**
     * @brief Check if connection is established
     * @param connectionIndex Connection index
     * @return true if connected
     */
    bool isConnected(ConnectionIndex connectionIndex) const;
    
    /**
     * @brief Process retransmissions and timeouts
     * 
     * Should be called periodically (e.g., every 100ms) to handle
     * automatic retransmission of acknowledged packets and connection
     * timeout detection.
     * 
     * @param currentTimeMs Current system time in milliseconds
     * @note This is typically called from a timer task
     */
    void processRetransmissions(uint32_t currentTimeMs);

    /**
     * @brief Supply the monotonic clock that drives the connection timers
     *
     * With a clock installed, processBackgroundWork() services the connection
     * timers on its own, so an owner loop that already pumps background work
     * gets retransmission and connection-timeout handling for free. Without
     * one the timers only advance when processRetransmissions() is called with
     * an explicit timestamp.
     */
    void setClock(TClock clock) { _clock = std::move(clock); }

    /// The clock of setClock(), or the time last given to
    /// processRetransmissions() without one. Monotonic, in ms, wrapping.
    uint32_t monotonicMs() const { return nowMs(); }

    util::Result<void> beginProcessRetransmissions(uint32_t currentTimeMs);
    util::Result<ControlSendProgressState> pollProcessRetransmissions();

    // For testing - make handleNetworkRx accessible
    void handleNetworkRx(const datalink::LDataFrame& frame) {
        datalink::LDataFrame copy = frame;
        receiveFrame(copy);
    }
    
    // For testing - TPCI extraction utilities
    static protocol::TPCI extractTPCI(protocol::TPCIField tpci) { return tpci.type(); }
    static uint8_t extractSeqNum(protocol::TPCIField tpci) { return tpci.seqNum(); }

private:
    /**
     * @brief A connection-oriented frame that has been built but not yet sent
     *
     * 03/03/04 advances SeqNoSend as part of transmitting the frame, so the
     * counter may only move once the send has actually succeeded — which
     * buildNetworkTxFrame() cannot know. It records what it stamped on the
     * frame here and the caller commits it afterwards.
     */
    struct ConnectedTxCommit {
        ConnectionIndex connection{ConnectionIndex::invalid()};
        uint8_t sequenceNumber{0};

        bool valid() const { return connection.isValid(); }
    };

    network::NetworkLayer& _network;
    IndividualAddress _ownAddress;
    std::atomic<const TDataCallback*> _rxCallback;
    TDataCallback _rxCallbackStorage;
    TxTransform _txTransform;
    RxTransform _rxTransform;
    bool _initialized;

    // Fallback timebase for the connected-mode timers (ms), used when no clock
    // has been installed. Advanced by runConnectionTimers().
    uint32_t _timebaseMs;

    // Monotonic clock for the connection timers; empty until setClock().
    TClock _clock{};

    struct SendOperationState {
        bool active{false};
        ConnectedTxCommit commit{};
    };
    SendOperationState _sendOperation{};

    struct ConnectedSendOperationState {
        bool active{false};
        ConnectionIndex connectionIndex{ConnectionIndex::invalid()};
        uint8_t sequenceNumber{0};  // the data is in the connection's pendingData
    };
    ConnectedSendOperationState _connectedSendOperation{};

    struct ConnectOperationState {
        bool active{false};
        bool createdConnection{false};
        ConnectionIndex connectionIndex{ConnectionIndex::invalid()};
        IndividualAddress remoteAddress{0};
    };
    ConnectOperationState _connectOperation{};

    struct RetransmissionOperationState {
        bool active{false};
        uint32_t currentTimeMs{0};
        std::array<ConnectionIndex, ConnectionTable::MAX_CONNECTIONS> pending{};
        size_t pendingCount{0};
        size_t nextIndex{0};
        bool sendingCurrent{false};
        ConnectionIndex currentConnection{ConnectionIndex::invalid()};
    };
    RetransmissionOperationState _retransmissionOperation{};

    // Connection-oriented support
    ConnectionTable _connectionTable;

    uint32_t nowMs() const { return _clock ? _clock() : _timebaseMs; }

    util::Result<void> buildNetworkTxFrame(const TDataFrame& frame,
                                           datalink::LDataFrame& nFrame,
                                           ConnectedTxCommit& commit);

    /// Advance SeqNoSend for a staged frame that reached the network layer.
    void commitConnectedSeqNoSend(const ConnectedTxCommit& commit);

    /// Retransmit unacknowledged data and reap timed-out connections.
    void runConnectionTimers(uint32_t currentTimeMs);

    /// Action A6 for connections the table has already removed: tell each
    /// partner with a T_Disconnect.
    void disconnectClosedConnections(
        const util::FixedVector<ClosedConnection, ConnectionTable::MAX_CONNECTIONS>& closed);

    /// Action A6 for a connection still in the table: send T_Disconnect and remove it.
    void closeConnectionWithDisconnect(ConnectionEntry& entry);
    
    /// A frame from the network layer, lent for the call.
    void receiveFrame(datalink::LDataFrame& frame);
    /// Undo the security, then hand the frame to the receive callback.
    void deliver(TDataIndication& frame);
    
    // Connection-oriented frame handlers. Handlers taking a Priority mirror the
    // received frame's priority into the connection so responses use the same one.
    void handleConnectRequest(const IndividualAddress& remoteAddress, Priority priority,
                              bool repeatedFrame = false);
    void handleConnectResponse(const IndividualAddress& remoteAddress);
    void handleDisconnectRequest(const IndividualAddress& remoteAddress);
    void handleDisconnectResponse(const IndividualAddress& remoteAddress);
    void handleNumberedData(const IndividualAddress& remoteAddress, uint8_t seqNum,
                            std::span<uint8_t> tpdu, Priority priority);
    void handleAck(const IndividualAddress& remoteAddress, uint8_t seqNum, bool repeatedFrame = false);
    void handleNak(const IndividualAddress& remoteAddress, uint8_t seqNum);

    // Send control frames
    util::Result<void> sendConnect(const IndividualAddress& remoteAddress);
    util::Result<void> sendDisconnect(const IndividualAddress& remoteAddress, Priority priority);
    util::Result<void> sendAck(const IndividualAddress& remoteAddress, uint8_t seqNum, Priority priority);
    util::Result<void> sendNak(const IndividualAddress& remoteAddress, uint8_t seqNum, Priority priority);
    /// A control TPDU of the connection-oriented mode: header only, no data.
    util::Result<void> sendControlFrame(protocol::TPCIField tpci, const IndividualAddress& destination,
                                        Priority priority);
    void finishConnectedSendOperation();
    void finishConnectOperation();
    void finishRetransmissionOperation();
    void finishSendOperation();
};

} // namespace transport
} // namespace knx
