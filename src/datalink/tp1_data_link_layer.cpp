// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

#include <span>

/**
 * @file tp1_data_link_layer.cpp
 * @brief TP1 data link layer implementation
 */

#include "knx/datalink/tp1_data_link_layer.hpp"
#include "knx/datalink/frame_codec.hpp"
#include "knx/util/log.hpp"
#include "knx/util/hex.hpp"
#include "knx/util/result.hpp"
#include "knx/platform/raii_resources.hpp"
#include "knx/datalink/tp1_dl_common.hpp"
#include "knx/physical/tp1_mac_physical.hpp"
#include <cstring>
#include <algorithm>
#include <cstdint>

#if defined(ESP_PLATFORM)
// physicalQueueNotifyCallback() runs in the bitbang driver's interrupt context
// with the flash cache potentially disabled — see the comment on its definition.
#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#define KNX_DL_ISR_ATTR IRAM_ATTR
#else
#define KNX_DL_ISR_ATTR
#endif

static const char* TAG = "KNX.DL.TP1";
static constexpr uint32_t kRxTaskPollTimeoutMs = 10000u;
// Physicals without a queue-notify callback only surface received frames when
// polled, so the RX task must wake on a short interval for them.
static constexpr uint32_t kRxTaskNoNotifyPollMs = 10u;

/// How long the RX task sleeps inside a medium that can wait for itself.
///
/// Not a polling interval — nothing is retried when it expires. It only bounds
/// how long close() waits for the task to notice it should stop, and how often
/// a medium with idle housekeeping of its own gets a turn.
static constexpr uint32_t kRxTaskMediumWaitMs = 100u;
static constexpr uint32_t kRxTaskIdleDelayMs = 1u;

namespace knx {
namespace datalink {

Tp1DataLinkLayer::~Tp1DataLinkLayer() {
    close();
}

util::Result<void> Tp1DataLinkLayer::init(const IndividualAddress& ownAddress) {
    if (_initialized) {
        KNX_LOGW(TAG, "Already initialized");
        return util::Result<void>::ok();
    }
    
    _ownAddress = ownAddress;
    
    // Initialize physical layer
    auto physResult = _physicalPort.init(_physicalPort.context);
    if (physResult.isError()) {
        KNX_LOGE(TAG, "Failed to initialize physical layer: %s",
                 util::errorCodeToString(physResult.error()));
        return physResult.error();
    }

    // Set physical layer callback
    _physicalPort.setReceiveCallback(_physicalPort.context, physicalRxCallback, this);

    if (!_txMutex.handle()) {
        KNX_LOGE(TAG, "Failed to create TX mutex");
        _physicalPort.close(_physicalPort.context);
        return util::ErrorCode::ResourceUnavailable;
    }

    _rxTaskStopRequested.store(false);
    setRxTask(nullptr);
    _handover = {};
    _handoverReady.store(false);

    if (_config.enableRxTask) {
        platform::TaskConfig rxTaskConfig{};
        rxTaskConfig.name = "knx_tp1_rx";
        rxTaskConfig.function = [this]() { rxTaskFunc(this); };
        rxTaskConfig.stackSize = _config.rxTaskStackSize;
        rxTaskConfig.priority = _config.rxTaskPriority;
        rxTaskConfig.parameter = this;
        setRxTask(_platform.createTask(rxTaskConfig));

        if (!rxTask()) {
            KNX_LOGE(TAG, "Failed to create RX task");
            _physicalPort.close(_physicalPort.context);
            return util::ErrorCode::ResourceUnavailable;
        }

        if (_physicalPort.setQueueNotifyCallback) {
            _mediumNotifies.store(_physicalPort.setQueueNotifyCallback(_physicalPort.context,
                                                                       physicalQueueNotifyCallback, this));
        }
    }
    
    _initialized = true;
    KNX_LOGD(TAG, "TP1 data link layer initialized, own address: %d.%d.%d",
             _ownAddress.area(), _ownAddress.line(), _ownAddress.device());
    
    return util::Result<void>::ok();
}

void Tp1DataLinkLayer::setOwnAddress(const IndividualAddress& ownAddress) {
    _ownAddress = ownAddress;
    if (_physicalPort.setOwnAddress) {
        (void)_physicalPort.setOwnAddress(_physicalPort.context, ownAddress.raw);
    }
}

void Tp1DataLinkLayer::close() {
    if (_initialized) {
        // Disconnect the physical layer's wake-ups FIRST. The queue-notify
        // callback runs in the bit-bang interrupt and notifies _rxTask; with
        // the task deleted first, an edge arriving in between handed a freed
        // TCB to vTaskNotifyGiveFromISR. The physical installs the cleared
        // callback under its interrupt lock, so once this returns no
        // interrupt can still reach this object.
        if (_physicalPort.setQueueNotifyCallback) {
            (void)_physicalPort.setQueueNotifyCallback(_physicalPort.context,
                physical::Tp1MediumBackend::QueueNotifyCallback(), nullptr);
        }

        _rxTaskStopRequested.store(true);
        if (const platform::TaskHandle task = rxTask()) {
            // Wake the RX worker out of its notify wait so it observes the stop
            // request immediately — on host platforms deleteTask() joins the
            // thread, which otherwise blocks for the full poll timeout.
            (void)_platform.taskNotifyGive(task);
            _platform.deleteTask(task);
            setRxTask(nullptr);
            // A frame not yet taken goes with the medium that holds it.
            _handoverReady.store(false);
            _handover = {};
        }

        // Only now: the RX task calls it while it takes frames in, so clearing
        // it with the task still running would pull it from under a call.
        _physicalPort.setReceiveCallback(_physicalPort.context, physical::ReceiveCallback(), nullptr);

        // Ensure no further upper-layer callbacks will be invoked while tearing down.
        _rxCallback.store(nullptr, std::memory_order_release);

        _physicalPort.close(_physicalPort.context);
        _initialized = false;
    }
}

bool Tp1DataLinkLayer::isOpen() const {
    return _initialized && _physicalPort.isOpen(_physicalPort.context);
}

void Tp1DataLinkLayer::finishTxOperation() {
    // Cleared while the TX mutex is still held. Releasing it first let a task
    // waiting in beginTransmit() take the mutex and set up its own frame before
    // this reset ran, which then wiped that frame: the waiter's pollTransmit()
    // found no operation, and the mutex it held was never released, so every
    // later transmit on the line timed out.
    const bool ownsMutex = _txOperation.active;
    _txOperation = TxOperationState{};
    _txBusy.store(false, std::memory_order_release);
    if (ownsMutex && _txMutex.handle()) {
        _platform.unlockMutex(_txMutex.handle());
    }
    // The owner may have been woken for a frame it had to leave (see
    // processRxAvailable()).
    if (kOwnerDeliveryBuilt && _receiveReadyListener != nullptr && receiveReady()) {
        _receiveReadyListener(_receiveReadyContext);
    }
}

void Tp1DataLinkLayer::finishRxOperation() {
    // Latch the delivered count only while the operation is live: this method
    // may run twice on a completion path (from pollReceive and again from the
    // caller), and the second run must not clobber the count with the reset 0.
    if (_rxOperation.active) {
        _lastRxProgressDeliveredCount = _rxOperation.deliveredCount;
    }
    _rxOperation = RxOperationState{};
    _rxProcessing.store(false);
}

util::Result<void> Tp1DataLinkLayer::beginTransmit(const LDataFrame& frame) {
    if (!_initialized) {
        KNX_LOGE(TAG, "Not initialized");
        return util::ErrorCode::NotInitialized;
    }

    if (_txBusy.load(std::memory_order_acquire)) {
        KNX_LOGW(TAG, "TX operation already active");
        return util::ErrorCode::Busy;
    }

    auto txLockResult = _platform.lockMutex(_txMutex.handle(), _config.txMutexTimeout);
    if (txLockResult.isError()) {
        KNX_LOGW(TAG, "Failed to acquire TX mutex");
        return util::ErrorCode::Timeout;
    }

    auto result = FrameCodec::encodeFrame(
        frame,
        _txOperation.availableSpan());
    if (!result.isOk()) {
        KNX_LOGE(TAG, "Failed to encode frame: %s", util::errorCodeToString(result.error()));
        _platform.unlockMutex(_txMutex.handle());
        return result.error();
    }

    _txOperation.active = true;
    _txBusy.store(true, std::memory_order_release);
    _txOperation.waitingPhysicalOutcome = false;
    _txOperation.usingPhysicalProgression = false;
    _txOperation.busyAttempt = 0u;
    _txOperation.repeatAttempt = 0u;
    _txOperation.retryNotBeforeMs = 0u;
    _txOperation.length = result.value();
    return util::Result<void>::ok();
}

bool Tp1DataLinkLayer::txFrameIsGroupAddressed() const {
    // Standard frame: address type in the length octet. Extended: in CTRLE
    // (03_02_02 §2.2.5.3). Only the individual/group decision is needed, so
    // the frame is not decoded again.
    if (_txOperation.length <= LENGTH_POS) {
        return false;
    }
    const bool standardFrame = (_txOperation.buffer[CTRL_FIELD_POS] & CTRL_FRAME_TYPE) != 0u;
    const size_t addressTypePos = standardFrame ? LENGTH_POS : size_t{1};
    return (_txOperation.buffer[addressTypePos] & DEST_ADDR_TYPE) != 0u;
}

// Clear the "not repeated" flag on the buffered TX frame and fix up the FCS.
// The control octet is covered by the checksum, so flipping the bit without
// recomputing it would put a frame on the wire that every receiver discards.
void Tp1DataLinkLayer::markTxFrameAsRepeated() {
    if (_txOperation.length < 2u) {
        return;
    }
    _txOperation.buffer[CTRL_FIELD_POS] &= static_cast<uint8_t>(~CTRL_REPEAT);
    const auto body = std::span<const uint8_t>(_txOperation.buffer.data(), _txOperation.length - 1u);
    _txOperation.buffer[_txOperation.length - 1u] = FrameCodec::calculateChecksum(body);
}

util::Result<Tp1DataLinkLayer::TxProgressState> Tp1DataLinkLayer::pollTransmit() {
    static constexpr uint8_t MAX_BUSY_RETRIES = 3;
    // 03/02/02: at most three repetitions of a frame the peer did not
    // acknowledge.  Shares the attempt counter with the BUSY path on purpose —
    // the budget is per frame, not per failure kind.
    static constexpr uint8_t MAX_ACK_RETRIES = 3;

    if (!_initialized) {
        return util::ErrorCode::NotInitialized;
    }
    if (!_txOperation.active) {
        return util::ErrorCode::OperationNotReady;
    }

    const uint64_t nowMs = _timingPlatform ? _timingPlatform->millis() : 0u;
    if (_timingPlatform && _txOperation.retryNotBeforeMs != 0u && nowMs < _txOperation.retryNotBeforeMs) {
        return TxProgressState::Pending;
    }

    if (_txOperation.waitingPhysicalOutcome) {
        auto outcome = _physicalPort.pollTransmit(_physicalPort.context, _txOperation.physicalOutcomeSequence);
        if (outcome.isError()) {
            finishTxOperation();
            return outcome.error();
        }

        // A transceiver that repeats by itself (TP-UART) has already spent the
        // 03/02/02 budget when it confirms: its outcome is final. A negative
        // confirmation does not say whether the peer answered NACK, BUSY or
        // nothing; for a group frame it is taken as "nobody listening", which
        // the repeating path below also treats as sent. A Timeout here means
        // the transceiver itself did not answer, and fails every frame.
        if (outcome.value() != physical::TxOutcomeState::Pending && _physicalPort.mediumRepeats != nullptr &&
            _physicalPort.mediumRepeats(_physicalPort.context)) {
            const auto finalOutcome = outcome.value();
            const bool groupUnconfirmed = (finalOutcome == physical::TxOutcomeState::TransmissionFailed ||
                                           finalOutcome == physical::TxOutcomeState::Busy) &&
                                          txFrameIsGroupAddressed();
            finishTxOperation();
            if (finalOutcome == physical::TxOutcomeState::Success || groupUnconfirmed) {
                _stats.txFrames.fetch_add(1, std::memory_order_relaxed);
                return TxProgressState::Success;
            }
            switch (finalOutcome) {
                case physical::TxOutcomeState::Busy:
                    return TxProgressState::Busy;
                case physical::TxOutcomeState::Timeout:
                    return TxProgressState::Timeout;
                default:
                    return TxProgressState::TransmissionFailed;
            }
        }

        switch (outcome.value()) {
            case physical::TxOutcomeState::Pending:
                return TxProgressState::Pending;
            case physical::TxOutcomeState::Success:
                _stats.txFrames.fetch_add(1, std::memory_order_relaxed);
                finishTxOperation();
                return TxProgressState::Success;
            case physical::TxOutcomeState::Busy:
                _txOperation.waitingPhysicalOutcome = false;
                if (_txOperation.busyAttempt < MAX_BUSY_RETRIES) {
                    ++_txOperation.busyAttempt;
                    // The 150-bit-time wait 03_02_02 A.8 requires after BUSY
                    // is enforced by the medium, which owns the bus timeline
                    // (the bit-bang ISR holds the repetition back); this
                    // layer has no clock on the production path. The frame
                    // goes out again as a repetition (A.8, p_class
                    // "repetition"): receivers that did accept the first copy
                    // (a group frame has several) must be able to tell.
                    _txOperation.retryNotBeforeMs = _timingPlatform ? (nowMs + 4u) : 0u;
                    markTxFrameAsRepeated();
                    KNX_LOGD(TAG, "TX busy, retry %u/%u", _txOperation.busyAttempt, MAX_BUSY_RETRIES);
                    return TxProgressState::Pending;
                }
                KNX_LOGE(TAG, "Physical send failed: %s", util::errorCodeToString(util::ErrorCode::Busy));
                finishTxOperation();
                return TxProgressState::Busy;
            case physical::TxOutcomeState::TransmissionFailed:
            case physical::TxOutcomeState::Timeout: {
                // A NAK or a missing L_ACK on an individually addressed frame:
                // 03/02/02 has the sender repeat the frame rather than drop it,
                // with the repeat flag cleared so the peer can recognise the
                // repetition and suppress a duplicate indication.  Without this
                // a single corrupted frame silently ended the exchange, which a
                // management client only sees as "the device did not respond".
                const bool timedOut = outcome.value() == physical::TxOutcomeState::Timeout;
                _txOperation.waitingPhysicalOutcome = false;
                if (_txOperation.repeatAttempt < MAX_ACK_RETRIES) {
                    ++_txOperation.repeatAttempt;
                    _txOperation.retryNotBeforeMs = _timingPlatform ? (nowMs + 4u) : 0u;
                    markTxFrameAsRepeated();
                    _stats.txRepetitions.fetch_add(1, std::memory_order_relaxed);
                    KNX_LOGD(TAG, "TX %s, repeat %u/%u",
                             timedOut ? "no L_ACK" : "NAK",
                             _txOperation.repeatAttempt, MAX_ACK_RETRIES);
                    return TxProgressState::Pending;
                }
                if (timedOut && txFrameIsGroupAddressed()) {
                    // Nobody acknowledged a group frame even after the
                    // repetitions. 03_02_02 §2.4.2 would confirm this with
                    // l_status = not_ok, but a group address without a
                    // listener on this line is a legitimate configuration
                    // (an unlinked datapoint, a receiver behind a coupler
                    // that filters it), and failing every such send would
                    // turn routine traffic into errors. A NAK is different:
                    // somebody is there and could not read it, so that still
                    // fails below.
                    KNX_LOGD(TAG, "TX group frame unacknowledged after %u repetitions, treated as sent",
                             _txOperation.repeatAttempt);
                    _stats.txFrames.fetch_add(1, std::memory_order_relaxed);
                    finishTxOperation();
                    return TxProgressState::Success;
                }
                KNX_LOGE(TAG, "Physical send failed after %u repetitions: %s",
                         _txOperation.repeatAttempt,
                         util::errorCodeToString(timedOut ? util::ErrorCode::Timeout
                                                          : util::ErrorCode::TransmissionFailed));
                finishTxOperation();
                return timedOut ? TxProgressState::Timeout : TxProgressState::TransmissionFailed;
            }
        }
    }

    auto txFrame = _txOperation.filledSpan();
    auto beginResult = _physicalPort.beginTransmit(_physicalPort.context, txFrame);
    if (beginResult.isOk()) {
        _txOperation.waitingPhysicalOutcome = true;
        _txOperation.usingPhysicalProgression = true;
        _txOperation.physicalOutcomeSequence = beginResult.value();
        _txOperation.retryNotBeforeMs = 0u;
        return pollTransmit();
    }

    if (beginResult.error() == util::ErrorCode::Busy && _txOperation.busyAttempt < MAX_BUSY_RETRIES) {
        ++_txOperation.busyAttempt;
        _txOperation.retryNotBeforeMs = _timingPlatform ? (nowMs + 4u) : 0u;
        KNX_LOGD(TAG, "TX busy, retry %u/%u", _txOperation.busyAttempt, MAX_BUSY_RETRIES);
        return TxProgressState::Pending;
    }

    const auto error = beginResult.error();
    KNX_LOGE(TAG, "Physical send failed: %s", util::errorCodeToString(error));
    finishTxOperation();
    if (error == util::ErrorCode::Busy) {
        return TxProgressState::Busy;
    }
    if (error == util::ErrorCode::Timeout) {
        return TxProgressState::Timeout;
    }
    return TxProgressState::TransmissionFailed;
}

util::Result<void> Tp1DataLinkLayer::sendFrame(const LDataFrame& frame) {
    auto beginResult = beginTransmit(frame);
    if (beginResult.isError()) {
        return beginResult.error();
    }

    for (;;) {
        auto progress = pollTransmit();
        if (progress.isError()) {
            return progress.error();
        }

        switch (progress.value()) {
            case TxProgressState::Pending:
                _platform.taskDelay(1u);
                continue;
            case TxProgressState::Success:
                return util::Result<void>::ok();
            case TxProgressState::Busy:
                return util::ErrorCode::Busy;
            case TxProgressState::TransmissionFailed:
                return util::ErrorCode::TransmissionFailed;
            case TxProgressState::Timeout:
                return util::ErrorCode::Timeout;
        }
    }
}

util::Result<void> Tp1DataLinkLayer::beginReceive(uint32_t firstReadTimeoutMs) {
    bool expected = false;
    if (!_rxProcessing.compare_exchange_strong(expected, true)) {
        return util::ErrorCode::Busy;
    }

    if (!_rxOperation.active) {
        _lastRxProgressDeliveredCount = 0u;
        _rxOperation = RxOperationState{};
        _rxOperation.active = true;
        _rxOperation.firstReadTimeoutMs = firstReadTimeoutMs;
    }
    return util::Result<void>::ok();
}

util::Result<Tp1DataLinkLayer::RxProgressState> Tp1DataLinkLayer::pollReceive() {
    if (!_rxOperation.active) {
        return util::ErrorCode::OperationNotReady;
    }
    // Called from inside the receive callback: the pass that called it still
    // has its frame in _rxFrame and goes on with the queue once the callback
    // returns, so nothing is read here.
    if (_rxFrameLent) {
        return util::ErrorCode::Busy;
    }

    // Note on acknowledgment: the TP1 short acknowledge (single ACK/NAK/BUSY
    // character, 15 bit times after the frame — 03_02_02 §2.2.7) is generated
    // by the MAC/ISR level of the physical backend, which is the only place
    // that can meet the t_ack deadline. The data link layer never sends
    // acknowledgment traffic of its own.
    while (_rxOperation.active) {
        std::span<const uint8_t> buffer;
        if (!_rxOperation.waitingPhysicalReceive) {
            auto beginReceive = _physicalPort.beginReceive(
                _physicalPort.context,
                (_rxOperation.readIndex == 0u) ? _rxOperation.firstReadTimeoutMs : 0u);
            if (beginReceive.isOk()) {
                _rxOperation.waitingPhysicalReceive = true;
            } else {
                finishRxOperation();
                return RxProgressState::Complete;
            }
        }

        if (_rxOperation.waitingPhysicalReceive) {
            auto receiveProgress = _physicalPort.pollReceive(_physicalPort.context);
            if (receiveProgress.isError()) {
                finishRxOperation();
                return RxProgressState::Complete;
            } else {
                if (receiveProgress.value() == ProgressState::Pending) {
                    return RxProgressState::Pending;
                }

                if (receiveProgress.value() == ProgressState::Success) {
                    auto receivedView = _physicalPort.receivedFrameView(_physicalPort.context);
                    if (receivedView.isError()) {
                        KNX_LOGW(TAG, "Received frame view unavailable, ending RX operation");
                        finishRxOperation();
                        return RxProgressState::Complete;
                    }
                    buffer = receivedView.value();
                    _rxOperation.waitingPhysicalReceive = false;
                } else {
                    finishRxOperation();
                    return RxProgressState::Complete;
                }
            }
        }

        if (deliverReceived(buffer)) {
            ++_rxOperation.deliveredCount;
        }
        ++_rxOperation.readIndex;
    }

    finishRxOperation();
    return RxProgressState::Complete;
}

bool Tp1DataLinkLayer::deliverReceived(std::span<const uint8_t> buffer) {
    LDataFrame* const frame = &_rxFrame;
    frame->tpdu.clear();

    auto decodeResult = FrameCodec::decodeFrame(buffer, *frame);
    if (decodeResult.isOk()) {
        // L2 duplication prevention: suppress the repetition of the
        // directly preceding correctly received frame (03_02_02 §2.3).
        // Without this, a repeated broadcast (e.g. an unacked
        // IndividualAddress_Read) is answered once per repetition — ETS
        // then reports "more than one device in programming mode".
        //
        // BUT this only applies to broadcast/group traffic. A frame repeated
        // to our OWN individual address is the connection-oriented peer
        // telling us our previous response was lost: the transport layer
        // MUST see it to retransmit the pending response (it owns duplicate
        // detection by sequence number and never re-indicates the payload
        // to the application). Dropping it here strands the connection until
        // ETS times out — "Device does not respond" mid-download. The L2
        // short-ack for the repetition was already sent at ISR level, so the
        // peer's L2 is satisfied either way.
        const bool toOwnIndividual =
            frame->destinationType == AddressType::Individual
            && !isIndividualBroadcastAddress(IndividualAddress(frame->destination.raw))
            && IndividualAddress(frame->destination.raw) == _ownAddress;
        if (!toOwnIndividual && isRepetitionOfLastRxFrame(*frame)) {
            KNX_LOGD(TAG, "RX repetition of previous frame suppressed (src=0x%04X dst=0x%04X)",
                     frame->source.raw, frame->destination.raw);
            _stats.duplicatesDropped.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        rememberRxFrame(*frame);

        const bool addressed = isAddressMatch(frame->destination, frame->destinationType);
        KNX_LOGD(TAG,
                 "RX %s 0x%04X→0x%04X %s tpdu=%s%s",
                 frame->standardFrame ? "std" : "ext",
                 frame->source.raw,
                 frame->destination.raw,
                 frame->destinationType == AddressType::Group ? "Group" : "Individual",
                 util::formatHexBytes(frame->tpdu).c_str(),
                 addressed ? "" : " (filtered)");

        if (addressed) {
            const auto* cb = _rxCallback.load(std::memory_order_acquire);
            if (cb) {
                _rxFrameLent = true;
                (*cb)(*frame);
                _rxFrameLent = false;
            }

            _stats.rxFrames.fetch_add(1, std::memory_order_relaxed);
            return true;
        } else {
            _stats.filterDropped.fetch_add(1, std::memory_order_relaxed);
        }
    } else {
        if (decodeResult.error() == util::ErrorCode::InvalidFrameSize) {
            // A short buffer here is a physical-layer artifact (a lone
            // ACK byte, a collision fragment) rather than a malformed
            // telegram — frames that short never reached the wire as
            // L_Data. Silent by design to avoid one WARN per bus ACK.
        } else {
            KNX_LOGW(TAG, "RX raw len=%zu bytes=%s decode failed: %s",
                     buffer.size(),
                     util::formatHexBytes(buffer).c_str(),
                     util::errorCodeToString(decodeResult.error()));
        }
        _stats.decodeFailed.fetch_add(1, std::memory_order_relaxed);
    }

    return false;
}

void Tp1DataLinkLayer::setReceiveCallback(LDataCallback callback) {
    if (callback) {
        _rxCallbackStorage = std::move(callback);
        _rxCallback.store(&_rxCallbackStorage, std::memory_order_release);
        KNX_LOGD(TAG, "DataLink receive callback set, context=%p", static_cast<const void*>(this));
    } else {
        _rxCallback.store(nullptr, std::memory_order_release);
        KNX_LOGD(TAG, "DataLink receive callback cleared");
    }
}

size_t Tp1DataLinkLayer::processRxAvailable(uint32_t firstReadTimeoutMs) {
    // Half duplex above this layer: a frame delivered while one of ours is on
    // its way could not be answered (beginTransmit() is Busy, so its T_ACK and
    // its response were lost), and a peer's T_ACK would come before the send
    // it acknowledges was recorded. The medium's queue keeps it meanwhile, and
    // answers BUSY when it fills up.
    if (_txBusy.load(std::memory_order_acquire)) {
        return 0u;
    }
    if (rxTask()) {
        return (kOwnerDeliveryBuilt && _config.deliverOnOwner) ? takeHandedOverFrames() : 0u;
    }

    return processRxAvailableInternal(firstReadTimeoutMs);
}

void Tp1DataLinkLayer::setGroupAddressView(std::span<const GroupAddress> addresses, bool sorted,
                                           const util::SharedGroupAddressView& shared) {
    _groupView = addresses.size() > MAX_GROUP_ADDRESSES ? addresses.first(MAX_GROUP_ADDRESSES) : addresses;
    _groupViewSorted = sorted;
    _groupShared = shared;
    _viewIsOwned = false;
    KNX_LOGD(TAG, "Group address filter: %u addresses%s", static_cast<unsigned>(_groupView.size()),
             sorted ? " (sorted)" : "");
    publishAckGroupAddresses();
}

util::FixedVector<GroupAddress, Tp1DataLinkLayer::MAX_GROUP_ADDRESSES>& Tp1DataLinkLayer::ownedGroupAddresses() {
    if (!_ownedGroupAddresses) {
        _ownedGroupAddresses =
            std::make_unique<util::FixedVector<GroupAddress, MAX_GROUP_ADDRESSES>>();
    }
    if (!_viewIsOwned) {
        // Another component's list: this layer's copy starts as what it filters on now.
        _ownedShared.beginChange();
        (void)_ownedGroupAddresses->assign(_groupView);
        _ownedShared.endChange(_ownedGroupAddresses->size());
        _viewIsOwned = true;
    }
    return *_ownedGroupAddresses;
}

void Tp1DataLinkLayer::refreshOwnedView() {
    _groupView = std::span<const GroupAddress>(_ownedGroupAddresses->data(), _ownedGroupAddresses->size());
    _groupViewSorted = false;
    _groupShared = _ownedShared.view(_ownedGroupAddresses->data(), static_cast<uint16_t>(MAX_GROUP_ADDRESSES));
}

util::Result<void> Tp1DataLinkLayer::addGroupAddress(const GroupAddress& address) {
    auto& list = ownedGroupAddresses();
    // Check if already in list
    auto it = std::find(list.begin(), list.end(), address);
    if (it != list.end()) {
        return util::Result<void>::ok();  // Already present
    }

    _ownedShared.beginChange();
    const bool added = list.push_back(address);
    _ownedShared.endChange(list.size());
    if (!added) {
        return util::ErrorCode::BufferTooSmall;
    }
    refreshOwnedView();
    KNX_LOGD(TAG, "Added group address: %d/%d/%d",
             address.main(), address.middle(), address.sub());
    publishAckGroupAddresses();

    return util::Result<void>::ok();
}

util::Result<void> Tp1DataLinkLayer::removeGroupAddress(const GroupAddress& address) {
    auto& list = ownedGroupAddresses();
    auto it = std::find(list.begin(), list.end(), address);
    if (it != list.end()) {
        _ownedShared.beginChange();
        list.erase(static_cast<size_t>(std::distance(list.begin(), it)));
        _ownedShared.endChange(list.size());
        refreshOwnedView();
        KNX_LOGD(TAG, "Removed group address: %d/%d/%d",
                 address.main(), address.middle(), address.sub());
        publishAckGroupAddresses();
        return util::Result<void>::ok();
    }
    return util::ErrorCode::OperationFailed;
}

void Tp1DataLinkLayer::clearGroupAddresses() {
    auto& list = ownedGroupAddresses();
    _ownedShared.beginChange();
    list.clear();
    _ownedShared.endChange(0u);
    refreshOwnedView();
    KNX_LOGD(TAG, "Cleared all group addresses");
    publishAckGroupAddresses();
}

void Tp1DataLinkLayer::publishAckGroupAddresses() {
    // A matcher that reads the list where it is (the TP-UART backend) takes
    // the shared view and keeps no copy.
    if (_groupShared.isValid() && _physicalPort.setAckGroupAddressView != nullptr &&
        _physicalPort.setAckGroupAddressView(_physicalPort.context, _groupShared)) {
        return;
    }
    if (!_physicalPort.setAckGroupAddresses) {
        return;
    }

    // Otherwise snapshot the raw group addresses for the physical layer's
    // ISR-side L_ACK matcher, which holds the whole table (the bit-bang ISR
    // sizes it to MAX_GROUP_ADDRESSES and sorts it for a binary search). The
    // snapshot is transient (on this stack) and the matcher replaces its own
    // copy under its lock. An entry of 0 is no group address (a table slot
    // that was never written) and is not offered.
    std::array<uint16_t, MAX_GROUP_ADDRESSES> raw{};
    size_t count = 0;
    for (const auto& ga : _groupView) {
        if (ga.raw != 0u) {
            raw[count++] = ga.raw;
        }
    }
    _physicalPort.setAckGroupAddresses(_physicalPort.context,
                                       std::span<const uint16_t>(raw.data(), count));
}

util::Result<void> Tp1DataLinkLayer::setAdditionalIndividualAddresses(std::span<const IndividualAddress> addresses) {
    if (addresses.size() > MAX_ADDITIONAL_INDIVIDUAL_ADDRESSES) {
        return util::ErrorCode::BufferTooSmall;
    }
    _additionalAddresses.clear();
    for (const auto& address : addresses) {
        (void)_additionalAddresses.push_back(address.raw);
    }
    if (_physicalPort.setAckIndividualAddresses) {
        _physicalPort.setAckIndividualAddresses(
            _physicalPort.context,
            std::span<const uint16_t>(_additionalAddresses.data(), _additionalAddresses.size()));
    }
    return util::Result<void>::ok();
}

void Tp1DataLinkLayer::setPromiscuousMode(PromiscuousMode mode) {
    _promiscuousMode = (mode == PromiscuousMode::Enable);
    KNX_LOGI(TAG, "Promiscuous mode: %s", _promiscuousMode ? "enabled" : "disabled");
}

// Duplication prevention (03_02_02 §2.3): a frame whose wire r-bit marks it
// as repeated and whose content matches the directly preceding correctly
// received frame must not be indicated to the DL user again. The short-ack
// for the repetition is still sent (ISR level) so the sender stops repeating.
bool Tp1DataLinkLayer::isRepetitionOfLastRxFrame(const LDataFrame& frame) const {
    if (!frame.repeated || !_lastRxFrame.valid) {
        return false;
    }

    if (frame.source.raw != _lastRxFrame.source ||
        frame.destination.raw != _lastRxFrame.destination ||
        frame.destinationType != _lastRxFrame.destinationType ||
        frame.priority != _lastRxFrame.priority ||
        frame.hopCount != _lastRxFrame.hopCount ||
        frame.tpdu.size() != _lastRxFrame.tpdu.size()) {
        return false;
    }

    return std::equal(frame.tpdu.begin(), frame.tpdu.end(), _lastRxFrame.tpdu.begin());
}

void Tp1DataLinkLayer::rememberRxFrame(const LDataFrame& frame) {
    _lastRxFrame.valid = true;
    _lastRxFrame.source = frame.source.raw;
    _lastRxFrame.destination = frame.destination.raw;
    _lastRxFrame.destinationType = frame.destinationType;
    _lastRxFrame.priority = frame.priority;
    _lastRxFrame.hopCount = frame.hopCount;
    _lastRxFrame.tpdu.assign(std::span<const uint8_t>(frame.tpdu.data(), frame.tpdu.size()));
}

// Address filtering
bool Tp1DataLinkLayer::isAddressMatch(const GroupAddress& address, AddressType addressType) const {
    if (_promiscuousMode) {
        return true;
    }
    
    if (addressType == AddressType::Group) {
        if (isGroupBroadcastAddress(address)) {
            return true;
        }

        // Check group address table
        GroupAddress groupAddr(address.raw);
        if (_groupViewSorted) {
            return std::binary_search(_groupView.begin(), _groupView.end(), groupAddr,
                                      [](const GroupAddress& a, const GroupAddress& b) { return a.raw < b.raw; });
        }
        return std::find(_groupView.begin(), _groupView.end(), groupAddr) != _groupView.end();
    } else {
        // Check individual address
        IndividualAddress indAddr(address.raw);
        if (isIndividualBroadcastAddress(indAddr)) {
            return true;
        }
        return indAddr == _ownAddress
            || std::find(_additionalAddresses.begin(), _additionalAddresses.end(), indAddr.raw)
                   != _additionalAddresses.end();
    }
}

// Physical layer RX callback
void Tp1DataLinkLayer::physicalRxCallback(void* context) {
    Tp1DataLinkLayer* self = static_cast<Tp1DataLinkLayer*>(context);
    if (!self) {
        return;
    }

    // Closing: the task is going away, and nobody else may take its frames.
    if (self->_rxTaskStopRequested.load()) {
        return;
    }

    // Disabled per-callback logging for performance

    if (const platform::TaskHandle task = self->rxTask()) {
        auto notifyResult = self->_platform.taskNotifyGive(task);
        // On the owner's side nothing is lost: the task looks again when its
        // wait times out, and only it may read the medium.
        if (notifyResult.isError() && !self->_config.deliverOnOwner) {
            KNX_LOGW(TAG, "Failed to notify RX task, processing receive queue directly (error=%d)",
                     static_cast<int>(notifyResult.error()));
            if (!self->_rxProcessing.load()) {
                (void)self->processRxAvailableInternal(0);
            }
        }
        return;
    }

    // The frame stays queued: for the pass that is running, or for the next
    // one after our own transmission (see processRxAvailable()).
    if (self->_rxProcessing.load() || self->_txBusy.load(std::memory_order_acquire)) {
        return;
    }

    KNX_LOGD(TAG, "Physical RX callback processing receive queue directly");
    (void)self->processRxAvailableInternal(0);
}

// Physical layer queue notification callback for ISR contexts.
//
// The bitbang driver calls this from queueMessage() — i.e. from the bit-timing
// alarm and the RX edge interrupt, for every byte, error and telegram boundary.
// Those interrupts are allocated with ESP_INTR_FLAG_IRAM so they keep running
// while the flash cache is off (NVS commits during ETS commissioning), which
// means everything reachable from here must be IRAM/DRAM resident.
//
// Two consequences, both deliberate:
//   - KNX_DL_ISR_ATTR puts this function in IRAM. Without it, it linked into
//     flash (.flash.text) and every ISR message dereferenced a cached address.
//   - The FreeRTOS call is made directly instead of through
//     Platform::taskNotifyGiveFromISR(). That method is virtual, and the vtable
//     lives in .rodata — also flash. A virtual dispatch here would fault with
//     the cache disabled no matter where the target function sits.
//     vTaskNotifyGiveFromISR() itself is IRAM-resident via CONFIG_FREERTOS_IN_IRAM.
// Non-ESP platforms have no cache to disable, so they keep the portable path.
void KNX_DL_ISR_ATTR Tp1DataLinkLayer::physicalQueueNotifyCallback(void* context) {
    Tp1DataLinkLayer* self = static_cast<Tp1DataLinkLayer*>(context);
    if (!self) {
        return;
    }
    const platform::TaskHandle task = self->rxTask();
    if (!task) {
        return;
    }

#if defined(ESP_PLATFORM)
    BaseType_t higherPriorityTaskWoken = pdFALSE;
    vTaskNotifyGiveFromISR(static_cast<TaskHandle_t>(task), &higherPriorityTaskWoken);
    if (higherPriorityTaskWoken == pdTRUE) {
        portYIELD_FROM_ISR(higherPriorityTaskWoken);
    }
#else
    (void)self->_platform.taskNotifyGiveFromISR(task);
#endif
}

// RX task
void Tp1DataLinkLayer::rxTaskFunc(void* param) {
    Tp1DataLinkLayer* self = static_cast<Tp1DataLinkLayer*>(param);
    if (!self) {
        return;
    }
    
    // A port that waits for the medium itself is the best case: the task sleeps
    // inside the read and wakes on the frame, so there is no interval to tune,
    // no wakeup while the bus is quiet, and no fraction of an interval added to
    // every telegram. The read is still bounded, because the only other thing
    // this task has to notice is close().
    if (self->_physicalPort.receiveWaitsForMedium) {
        while (!self->_rxTaskStopRequested.load()) {
            if (kOwnerDeliveryBuilt && self->_config.deliverOnOwner) {
                self->receiveForOwner(kRxTaskMediumWaitMs);
            } else {
                (void)self->processRxAvailableInternal(kRxTaskMediumWaitMs);
            }
        }
        return;
    }

    // Otherwise the medium hands frames over asynchronously (a TP1 ISR filling
    // a queue) or not at all, and the task waits on the notification instead —
    // with a long timeout when there is a notifier to wake it, and a short one
    // when the only way to find out is to look.
    // Asked every time: the notifier is registered once this task exists.
    while (!self->_rxTaskStopRequested.load()) {
        const uint32_t pollTimeoutMs =
            self->_mediumNotifies.load() ? kRxTaskPollTimeoutMs : kRxTaskNoNotifyPollMs;
        (void)self->_platform.taskNotifyTake(platform::TaskNotifyClearMode::Clear,
                                             pollTimeoutMs);
        if (self->_rxTaskStopRequested.load()) {
            break;
        }
        if (kOwnerDeliveryBuilt && self->_config.deliverOnOwner) {
            self->receiveForOwner(0u);
        } else {
            (void)self->processRxAvailableInternal(0);
        }
    }
}

// RX task, deliverOnOwner: take every frame the medium has and hand each to
// the owner. Returns when the medium has nothing left. Touches nothing but the
// physical layer and the handover slot; everything else is the owner's.
void Tp1DataLinkLayer::receiveForOwner(uint32_t waitMs) {
    while (!_rxTaskStopRequested.load()) {
        if (_physicalPort.beginReceive(_physicalPort.context, waitMs).isError()) {
            if (waitMs != 0u) {
                _platform.taskDelay(kRxTaskIdleDelayMs);  // the caller loops at once
            }
            return;
        }
        waitMs = 0u;
        const auto progress = _physicalPort.pollReceive(_physicalPort.context);
        if (progress.isError() || progress.value() != ProgressState::Success) {
            return;
        }
        const auto view = _physicalPort.receivedFrameView(_physicalPort.context);
        if (view.isError()) {
            return;
        }

        _handover = view.value();
        _handoverReady.store(true, std::memory_order_release);
        if (_receiveReadyListener != nullptr) {
            _receiveReadyListener(_receiveReadyContext);
        }

        // Until the owner is done with the frame the medium's own queue takes
        // what arrives (and answers BUSY when it fills up), so it is kept
        // moving here: the owner may be busy for a whole flash save.
        const uint32_t pumpMs = _mediumNotifies.load() ? kRxTaskMediumWaitMs : kRxTaskNoNotifyPollMs;
        while (_handoverReady.load(std::memory_order_acquire) && !_rxTaskStopRequested.load()) {
            (void)_platform.taskNotifyTake(platform::TaskNotifyClearMode::Clear, pumpMs);
            if (_physicalPort.pumpMedium != nullptr) {
                _physicalPort.pumpMedium(_physicalPort.context);
            }
        }
    }
}

// Owner, deliverOnOwner: the frame handed over, if any. The RX task fetches
// the next one once it runs, and wakes the owner for it.
size_t Tp1DataLinkLayer::takeHandedOverFrames() {
    // Called from inside the receive callback: the frame is still lent.
    if (_rxFrameLent || !_handoverReady.load(std::memory_order_acquire)) {
        return 0u;
    }
    const bool delivered = deliverReceived(_handover);
    // The callback may have closed the layer, which emptied the slot.
    if (const platform::TaskHandle task = rxTask()) {
        _handoverReady.store(false, std::memory_order_release);
        (void)_platform.taskNotifyGive(task);
    }
    return delivered ? 1u : 0u;
}

size_t Tp1DataLinkLayer::processRxAvailableInternal(uint32_t firstReadTimeoutMs) {
    // Disabled per-poll logging for performance (ISR timing critical)
    auto beginResult = beginReceive(firstReadTimeoutMs);
    if (beginResult.isError()) {
        KNX_LOGW(TAG, "beginReceive failed: %s", util::errorCodeToString(beginResult.error()));
        return 0u;
    }

    // One call is the whole pass. pollReceive() runs its own loop over the
    // physical layer and only comes back once the medium has nothing left, so
    // every frame waiting on the socket is delivered here — the outcome only
    // says why it stopped, and none of the reasons are worth polling again for.
    // This used to be written as a loop whose every branch returned, which read
    // as though the drain lived at this level. It does not.
    auto progress = pollReceive();
    if (progress.isError()) {
        KNX_LOGW(TAG, "pollReceive failed: %s", util::errorCodeToString(progress.error()));
    } else if (progress.value() == RxProgressState::Pending) {
        KNX_LOGD(TAG, "RX poll pending, no new frames available");
    }

    finishRxOperation();
    return _lastRxProgressDeliveredCount;
}

} // namespace datalink
} // namespace knx
