// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file tp1_mac_physical.hpp
 * @brief The TP1 physical layer: frame-oriented MAC over an owned Tp1MediumBackend
 */

#pragma once

#include "knx/config.hpp"
#include "knx/physical/tp1_medium_backend.hpp"
#include "knx/physical/tp1_physical_layer.hpp"
#include "knx/platform/platform.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <memory>
#include "knx/platform/mutex.hpp"
#include <span>

namespace knx {

// Forward declaration: only a pointer to it crosses this interface, and the
// physical layer must not pull in the data link header.
namespace datalink {
struct LDataFrame;
} // namespace datalink

namespace physical {

using Tp1TxOutcomeState = TxOutcomeState;

/**
 * @brief The TP1 physical layer the data link layer drives (Tp1PhysicalLike).
 *
 * Owns one medium backend and turns its events into frame-oriented
 * behaviour: an RX queue with BUSY back-pressure, and TX outcomes built from
 * the backend's TX-ACK events.
 *
 * Note on acknowledgement: there is deliberately NO per-telegram ACK decision
 * here. The DL-ACK decision must be made within t_ack (15 bit-times,
 * ~1.56 ms at 9600 baud) of the frame end — a deadline only the medium's own
 * timing domain (bitbang ISR, TPUART silicon) can reliably meet. This class
 * forwards the decision INPUTS (own address, subscribed group addresses, busy
 * state) to the backend ahead of time and tracks TX-side ACK outcomes.
 */
class Tp1MacPhysical {
public:
    using ProgressState = util::OperationProgressState;
    using QueueNotifyCallback = Tp1MediumBackend::QueueNotifyCallback;

    /// KNX_TP1_RX_QUEUE_FRAMES.
    static constexpr size_t RX_QUEUE_CAPACITY = config::TP1_RX_QUEUE_FRAMES;
    /// Free slots kept back when the queue fills: once fewer remain, the ISR
    /// answers new frames with BUSY instead of ACK. They absorb frames that
    /// were acknowledged before the busy state reached the ISR. An eighth of
    /// the queue, at least one slot (4 of 32).
    static constexpr size_t RX_BUSY_RESERVE = (RX_QUEUE_CAPACITY / 8u) > 1u ? (RX_QUEUE_CAPACITY / 8u) : 1u;
    /// Longest frame a queue slot holds, FCS included: 263 for the full APDU
    /// length, 23 for standard frames only (config::MAX_TP1_FRAME_LENGTH).
    /// A longer frame is dropped and counted in rxOversizedDrops().
    static constexpr size_t MAX_RX_FRAME_SIZE = config::MAX_TP1_FRAME_LENGTH;
    static constexpr uint32_t DEFAULT_TX_OUTCOME_TIMEOUT_MS = 20u;

    explicit Tp1MacPhysical(std::unique_ptr<Tp1MediumBackend> backend);
    /// On a backend that stays the caller's and must outlive this object.
    explicit Tp1MacPhysical(Tp1MediumBackend& backend);
    ~Tp1MacPhysical();

    util::Result<void> init();
    void close();
    bool isOpen() const;

    util::Result<size_t> sendFrame(std::span<const uint8_t> frame);
    util::Result<uint32_t> beginTransmit(std::span<const uint8_t> frame);
    util::Result<ProgressState> pollTransmit(uint32_t initialSequence);
    util::Result<void> setOwnAddress(uint16_t addressRaw);
    /// Publish the subscribed group addresses the medium should L_ACK.
    /// Forwarded to the backend's timing domain (ISR/hardware), where the
    /// per-telegram ACK decision is made.
    void setAckGroupAddresses(std::span<const uint16_t> addresses);
    /// Hand the backend the list where it is kept; true when it reads it
    /// there (see Tp1MediumBackend::setAckGroupAddressView).
    bool setAckGroupAddressView(const util::SharedGroupAddressView& view)
    {
        return _backend->setAckGroupAddressView(view);
    }
    /// Publish the Individual Addresses the medium should L_ACK besides the
    /// own one (tunnel addresses of a KNXnet/IP interface).
    void setAckIndividualAddresses(std::span<const uint16_t> addresses);
#if KNX_FEATURE_COUPLER
    void setGroupAckFilter(const GroupAckFilter* filter);
#endif
    util::Result<std::vector<uint8_t>> receiveFrame(uint32_t timeoutMs);
    util::Result<void> beginReceive(uint32_t timeoutMs);
    util::Result<ProgressState> pollReceive();
    /// The frame the last Complete pollReceive() handed out. The span points
    /// into the receive queue and stays valid until the next beginReceive()
    /// or pollReceive(); call those from the same consumer task only.
    util::Result<std::span<const uint8_t>> receivedFrameView();

    /// Frames dropped because they were longer than MAX_RX_FRAME_SIZE.
    size_t rxOversizedDrops() const { return _rxOversizedDrops.load(std::memory_order_relaxed); }
    /// Acknowledged frames dropped because the receive queue was full.
    /// Take in the medium's queued events (frames into the receive queue, a TX
    /// outcome) without releasing the frame receivedFrameView() handed out.
    void pumpMedium() { (void)_backend->service(); }

    size_t rxQueueOverflowDrops() const { return _rxOverflowDropsTotal.load(std::memory_order_relaxed); }

    void setReceiveCallback(ReceiveCallback callback, void* context);
    /// @return see Tp1MediumBackend::setQueueNotifyCallback().
    bool setQueueNotifyCallback(QueueNotifyCallback callback, void* context);
    void setTimingPlatform(platform::TimingPlatform* timingPlatform);
    void setTxOutcomeTimeoutMs(uint32_t timeoutMs);
    uint32_t txOutcomeTimeoutMs() const;

    PhysicalLayerState getState() const;
    util::Result<void> setBusMonitorMode(Toggle mode);

    /// The medium repeats frames itself (Tp1CapabilityProfile::transceiverRepeats);
    /// the data link layer must not repeat on top.
    bool mediumRepeats() const { return _backend->getCapabilities().transceiverRepeats; }

    /**
     * @brief Current health of the medium underneath this physical
     *
     * LinkState::Unknown means the backend has no way to tell (no bus-health
     * signal wired, or a backend that does not implement the indication).
     */
    LinkState getLinkState() const;

    /**
     * @brief Observe debounced link transitions
     *
     * Invoked from whichever task drives the medium's event pump, so the
     * handler may log and take its time — it is not an interrupt callback.
     */
    void setLinkStateCallback(LinkStateCallback callback, void* context);

    /// What the stack does when bus power fails; see setBusPowerLostListener().
    using BusPowerLostListener = void (*)(void* context);

    /**
     * @brief The stack's own hook on a debounced loss of bus power
     *
     * Called on every debounced transition into LinkState::Down, before the
     * link state callback, from the same context. Separate from
     * setLinkStateCallback() so that the stack (the BAU, which saves the Data
     * Secure replay state) and the product can both follow the link.
     */
    void setBusPowerLostListener(BusPowerLostListener listener, void* context);

    /**
     * @brief Be told of a bus power failure from interrupt context, before the debounce
     *
     * Forwards to Tp1MediumBackend::setPowerFailIsrHandler(), whatever the
     * backend: the same hook serves STKNX KNX_OK and TP-UART SAVE. The handler
     * runs in interrupt context (LinkPowerFailIsrHandler); the debounced loss
     * follows through setLinkStateCallback().
     *
     * @thread_safety Main context; before or after init().
     */
    void setPowerFailIsrHandler(LinkPowerFailIsrHandler handler, void* context) {
        _backend->setPowerFailIsrHandler(handler, context);
    }

    /**
     * @brief Refuse transmission while the link is known Down (default on)
     *
     * With a known-dead bus, every frame would otherwise run its full CSMA and
     * retransmission budget before failing. Gating turns that into an immediate
     * ResourceUnavailable. LinkState::Unknown never gates, so backends without
     * a health signal are unaffected.
     */
    void setTxGatedByLinkDown(bool enabled);

private:
    struct BufferedFrame {
        std::array<uint8_t, MAX_RX_FRAME_SIZE> data{};
        size_t length{0};
    };

    static void onTp1Event(const Tp1RxEvent& event, void* context);
    void handleTp1Event(const Tp1RxEvent& event);
    void latchTxOutcome(const Tp1RxEvent& event);
    void handleLinkStateEvent(const LinkStatus& status);
    /// Free the slot receivedFrameView() points into, then re-evaluate busy.
    void releaseHeldFrameLocked();
    /// Tell the ISR to answer BUSY while the queue is nearly full.
    void updateLocalBusyLocked();

    static PhysicalLayerState mapState(Tp1MediumState state);
    /// @param decoded Optional out-parameter receiving the decoded frame, so
    ///                callers do not have to decode a second time.
    util::Result<void> validateOutgoingFrame(std::span<const uint8_t> frame,
                                             datalink::LDataFrame* decoded = nullptr) const;
    util::Result<void> waitForTxOutcome(uint32_t initialSequence);

    bool _initialized;
    bool _busMonitorMode;
    std::unique_ptr<Tp1MediumBackend> _ownedBackend;
    Tp1MediumBackend* const _backend;
    // TX outcome of the last frame, latched from the backend's TX-ACK events
    // before anything else looks at the event. The sequence advances once
    // per outcome, so a transmitter can tell "no answer yet" from "answered".
    // The medium is serviced by the sender (pollTransmit) and by the data link
    // layer's RX task; either may take in the outcome the sender waits for. The
    // sequence is written last (release) and read first (acquire).
    std::atomic<Tp1AckClass> _lastTxAckResponse{Tp1AckClass::None};
    std::atomic<bool> _lastTxAckDeadlineMiss{false};
    std::atomic<uint32_t> _txOutcomeSequence{0};
    Tp1MediumConfig _config;
    platform::TimingPlatform* _timingPlatform;
    ReceiveCallback _rxCallback;
    void* _rxCallbackContext;
    uint32_t _txOutcomeTimeoutMs;
    bool _txAwaitsOutcomeEvent{false};
    // Written by the medium's event pump, read by whichever task transmits.
    std::atomic<LinkState> _linkState{LinkState::Unknown};
    bool _gateTxOnLinkDown{true};
    LinkStateCallback _linkStateCallback{nullptr};
    void* _linkStateCallbackContext{nullptr};
    BusPowerLostListener _busPowerLostListener{nullptr};
    void* _busPowerLostContext{nullptr};
    platform::LocalMutex _rxMutex;
    std::array<BufferedFrame, RX_QUEUE_CAPACITY> _rxFrames;
    size_t _rxHead;
    size_t _rxCount;
    // The slot at _rxHead is lent out through receivedFrameView(); it is
    // still counted in _rxCount so the producer cannot overwrite it.
    bool _rxHeld{false};
    size_t _rxOverflowDrops{0};
    std::atomic<size_t> _rxOverflowDropsTotal{0};
    std::atomic<size_t> _rxOversizedDrops{0};
    bool _localBusyAsserted{false};
    bool _receiveActive{false};
    uint64_t _receiveDeadlineMs{0};
    size_t _lastReceivedFrameLength{0};
};

} // namespace physical
} // namespace knx