// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file network_layer.hpp
 * @brief KNX network layer (layer 3)
 * 
 * Handles hop count management and local delivery. Group filtering is a
 * coupler function (TwoPortCoupler and its Filter Table), not an end device's.
 */

#pragma once

#include "knx/config.hpp"
#include "knx/types.hpp"
#include "knx/datalink/tp1_data_link_layer.hpp"
#include "knx/util/inplace_function.hpp"
#include "knx/util/operation_progress.hpp"
#include <atomic>
#include <functional>
#include <vector>

namespace knx {
namespace network {

/**
 * @brief N_Data.ind: a received frame for this device, as the data link layer
 *        delivered it. Valid during the call only.
 */
using NDataCallback = util::InplaceFunction<void(datalink::LDataFrame&), ::knx::config::callbackBytes(64)>;

/**
 * @brief Network layer
 * 
 * Handles hop count management and local delivery. Group filtering is a
 * coupler function (TwoPortCoupler and its Filter Table), not an end device's.
 * 
 * @thread_safety Most methods are NOT thread-safe. sendFrame() should be called from 
 * the same thread that processes the data link layer. Configuration methods
 * should be called during initialization or with external 
 * synchronization. Read-only methods (isOnSameArea) are safe to call 
 * concurrently.
 */
class NetworkLayer {
public:
    using ProgressState = util::OperationProgressState;
    using TxProgressState = util::OperationProgressState;

    explicit NetworkLayer(datalink::Tp1DataLinkLayer& datalink);
    virtual ~NetworkLayer();
    
    /**
     * @brief Initialize network layer
     */
    util::Result<void> init(const IndividualAddress& ownAddress);

    /**
     * @brief Update network layer own address at runtime
     */
    void setOwnAddress(const IndividualAddress& ownAddress);
    
    /**
     * @brief Close network layer
     */
    void close();
    
    /**
     * @brief The hop count of the frames this device sends (0...7), the
     *        Network Layer parameter of 03/03/03 §2.3
     *
     * PID_ROUTING_COUNT of the Device Object. A coupler's routed frames do not
     * pass through here and keep their own (03/05/01 §4.3.2).
     */
    void setRoutingCount(uint8_t count) { _routingCount = count & 0x07u; }

    /**
     * @brief Send N_Data.req
     *
     * Sets the frame's hop count: 7 stays 7, anything else becomes the
     * device's routing count (hop_count_type, 03/03/03 §2.2).
     * @thread_safety NOT thread-safe - should be called from single thread
     */
    util::Result<void> sendFrame(datalink::LDataFrame& frame);
    util::Result<void> beginTransmit(datalink::LDataFrame& frame);
    util::Result<ProgressState> pollTransmit();
    
    /**
     * @brief Set receive callback
     * @thread_safety NOT thread-safe - should be called during initialization
     * @warning Callback is invoked from data link layer context - avoid blocking operations
     */
    void setReceiveCallback(NDataCallback callback);

    /**
     * @brief Deliver a frame to this network layer as if it had arrived on its
     *        own data link layer.
     *
     * Exists for couplers. A coupler owns both data link layers and takes over
     * their receive callbacks to make routing decisions, which displaces the
     * callback this class installs in init(). The coupler hands back the frames
     * this device should process — its own management traffic and any group
     * telegram — through here, so a coupler can still be a device.
     *
     * Address filtering is unchanged: this runs the same path a directly
     * received frame would, so the coupler does not have to know which group
     * addresses the device subscribes to.
     */
    void deliverLocalFrame(const datalink::LDataFrame& frame) {
        // The layers above work in the frame they get, and a coupler goes on
        // to forward this one.
        datalink::LDataFrame copy = frame;
        handleDlRx(copy);
    }

    /**
     * @brief Check if this device is on the same area
     */
    bool isOnSameArea(const IndividualAddress& addr) const;
    
    /**
     * @brief Check if this device is on the same line
     */
    bool isOnSameLine(const IndividualAddress& addr) const;
    
private:
    datalink::Tp1DataLinkLayer& _datalink;
    IndividualAddress _ownAddress;
    std::atomic<const NDataCallback*> _rxCallback;
    NDataCallback _rxCallbackStorage;
    bool _initialized;
    uint8_t _routingCount{6};
    
    struct TxOperationState {
        bool active{false};
        /// Why the data link layer did not take the frame, for pollTransmit().
        util::ErrorCode refusal{util::ErrorCode::Success};
    };
    TxOperationState _txOperation{};

    void applyHopCount(datalink::LDataFrame& frame) const;
    void finishTxOperation();
    
    // Data link callback handler
    void handleDlRx(datalink::LDataFrame& frame);
    
};

} // namespace network
} // namespace knx
