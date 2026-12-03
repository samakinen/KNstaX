// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

#pragma once

/**
 * @file bitbang_event_pump.hpp
 * @brief Task-side message pump of the timer-ISR TP1 bit-bang driver
 *
 * The ISR core (BitBangDriverTimerIsr) queues raw messages; this turns them
 * into whole received telegrams for the RX callback and into the Tp1RxEvents
 * the MAC consumes (docs/reference/tp1_bitbang_isr.md §6). The target driver
 * and the host's virtual-bus driver both run this one implementation, so the
 * event contract cannot drift between them. Platform-specific logging is a
 * trace object passed to process(); NullBitBangPumpTrace does nothing.
 */

#include "knx/physical/bitbang_driver_interface.hpp"
#include "knx/physical/bitbang_driver_timer_isr.hpp"
#include "knx/physical/tp1_ack_utils.hpp"
#include "knx/physical/tp1_medium_backend.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace knx {
namespace physical {

/// Trace hooks for BitBangEventPump::process(). Every hook is optional in the
/// sense that an empty body is correct; they only observe.
struct NullBitBangPumpTrace {
    /// Called for every ISR message before the pump acts on it, so the active
    /// frame is still the one the message belongs to (End included).
    template<typename Pump>
    void onMessage(const BitBangDriverTimerIsr::Message&, const Pump&) {}
    /// A parity or framing error inside a telegram. flag: 0x01 parity, 0x02 framing.
    template<typename Pump>
    void onRxError(uint8_t, const Pump&) {}
};

template<size_t EventQueueCapacity>
class BitBangEventPump {
public:
    /// A full L_Data_Extended telegram.
    static constexpr size_t MAX_RX_TELEGRAM_SIZE = 263;
    static_assert(MAX_RX_TELEGRAM_SIZE >= config::MAX_TP1_FRAME_LENGTH,
                  "the receive buffer must hold the configured longest frame");

    using RxCallback = physical::RxCallback;

    /// Back to the state after construction, with the given driver state.
    void reset(DriverState state)
    {
        _state = state;
        _collisionDetected = false;
        _collisionEventCount = 0;
        _diagnostics = Tp1AckDiagnosticsSnapshot{};
        _activeFrameLength = 0;
        _activeFrameStarted = false;
        _activeFrameErrorFlags = 0;
        _activeFrameOverflowCount = 0;
        _eventHead = 0;
        _eventTail = 0;
        _eventCount = 0;
    }

    void setRxCallback(RxCallback callback, void* context)
    {
        _rxCallback = std::move(callback);
        _rxContext = context;
    }

    DriverState state() const { return _state; }

    /// Change the driver state; a change queues MediumStateChanged.
    void setState(DriverState newState)
    {
        if (_state == newState) {
            return;
        }
        _state = newState;
        (void)enqueueMediumStateChanged();
    }

    bool collisionDetected() const { return _collisionDetected; }
    void clearCollision() { _collisionDetected = false; }
    uint32_t collisionEventCount() const { return _collisionEventCount; }

    const Tp1AckDiagnosticsSnapshot& diagnostics() const { return _diagnostics; }

    /// Fold the core's dropped-message count into the diagnostics.
    void noteDroppedMessages(uint32_t droppedTotal)
    {
        if (droppedTotal >= _observedDroppedCount) {
            _diagnostics.overflowErrorCount += (droppedTotal - _observedDroppedCount);
        }
        _observedDroppedCount = droppedTotal;
    }
    void setObservedDroppedCount(uint32_t droppedTotal) { _observedDroppedCount = droppedTotal; }

    bool enqueueEvent(const Tp1RxEvent& event)
    {
        if (_eventCount >= EventQueueCapacity) {
            ++_diagnostics.overflowErrorCount;
            return false;
        }
        _eventQueue[_eventTail] = event;
        _eventTail = (_eventTail + 1u) % EventQueueCapacity;
        ++_eventCount;
        return true;
    }

    bool popEvent(Tp1RxEvent& outEvent)
    {
        if (_eventCount == 0) {
            return false;
        }
        outEvent = _eventQueue[_eventHead];
        _eventHead = (_eventHead + 1u) % EventQueueCapacity;
        --_eventCount;
        return true;
    }

    /// The telegram being received, as far as it has arrived.
    std::span<const uint8_t> activeFrame() const
    {
        return std::span<const uint8_t>(_activeFrame.data(), _activeFrameLength);
    }
    bool activeFrameStarted() const { return _activeFrameStarted; }
    uint8_t activeFrameErrorFlags() const { return _activeFrameErrorFlags; }
    uint32_t activeFrameOverflowCount() const { return _activeFrameOverflowCount; }

    /// Drain the core's message queue.
    template<typename Core, typename Trace = NullBitBangPumpTrace>
    void process(Core& core, Trace&& trace = Trace{})
    {
        typename Core::Message message{};
        while (core.popMessage(message)) {
            trace.onMessage(message, *this);
            handle(message, trace);
        }
        noteDroppedMessages(core.droppedMessageCount());
    }

private:
    template<typename Message, typename Trace>
    void handle(const Message& message, Trace& trace)
    {
        using MessageType = BitBangDriverTimerIsr::MessageType;
        switch (message.type) {
            case MessageType::Data:
                beginActiveFrameIfNeeded();
                if (_activeFrameLength < _activeFrame.size()) {
                    _activeFrame[_activeFrameLength++] = message.data;
                } else {
                    // Only possible if a peer sends a longer telegram than the
                    // medium defines; the trace reports the count.
                    ++_activeFrameOverflowCount;
                }
                // No per-octet event: nothing consumes one, and at up to 263
                // octets a telegram it was most of what filled the event queue.
                break;

            case MessageType::ParityError: {
                beginActiveFrameIfNeeded();
                _activeFrameErrorFlags |= 0x01u;
                Tp1RxEvent event;
                event.type = Tp1RxEventType::ReceiveError;
                event.errorFlags = 0x01u;
                (void)enqueueEvent(event);
                trace.onRxError(0x01u, *this);
                break;
            }

            case MessageType::FramingError: {
                if (_activeFrameLength == 0u) {
                    break;
                }
                if (_activeFrameLength == 1u && isTp1AckByte(_activeFrame[0])) {
                    // A lone acknowledge octet between two other devices: its
                    // stop bit is where the next character's start may fall.
                    Tp1RxEvent event;
                    event.type = Tp1RxEventType::RxAckObserved;
                    event.ackClass = tp1AckClassFromByte(_activeFrame[0]);
                    ++_diagnostics.rxAckObservedCount;
                    noteUnsupportedAckByte(_activeFrame[0]);
                    (void)enqueueEvent(event);
                } else {
                    _activeFrameErrorFlags |= 0x02u;
                    Tp1RxEvent event;
                    event.type = Tp1RxEventType::ReceiveError;
                    event.errorFlags = 0x02u;
                    (void)enqueueEvent(event);
                    trace.onRxError(0x02u, *this);
                }
                break;
            }

            case MessageType::End: {
                if (_state != DriverState::Transmitting) {
                    setState(DriverState::Idle);
                }

                const uint8_t rxErrorFlags = static_cast<uint8_t>(
                    message.data & ~BitBangDriverTimerIsr::END_FLAG_ANSWERED_BUSY);
                const bool answeredBusy =
                    (message.data & BitBangDriverTimerIsr::END_FLAG_ANSWERED_BUSY) != 0u;

                if (rxErrorFlags != 0u) {
                    Tp1RxEvent errorEvent;
                    errorEvent.type = Tp1RxEventType::ReceiveError;
                    errorEvent.errorFlags = rxErrorFlags;
                    (void)enqueueEvent(errorEvent);
                }

                Tp1RxEvent endEvent;
                endEvent.type = Tp1RxEventType::TelegramEnd;
                (void)enqueueEvent(endEvent);

                // A frame the ISR refused with BUSY is not delivered: the
                // sender repeats it once this device has room again, and that
                // repetition is the copy that counts (03_02_02 §2.4.2).
                if (_rxCallback && _activeFrameStarted && _activeFrameLength > 0u && !answeredBusy) {
                    _rxCallback(activeFrame(), _rxContext);
                }

                _activeFrameStarted = false;
                _activeFrameLength = 0;
                _activeFrameErrorFlags = 0;
                break;
            }

            case MessageType::TxComplete: {
                // Sent, and no ACK window follows (destination FFFFh). This is
                // the frame's outcome, reported like every other one so the
                // MAC never has to infer it from the medium state.
                Tp1RxEvent event;
                event.type = Tp1RxEventType::TxComplete;
                (void)enqueueEvent(event);
                setState(DriverState::Idle);
                break;
            }

            case MessageType::TxAckResponse: {
                Tp1RxEvent event;
                if (message.data == BitBangDriverTimerIsr::ACK_BYTE_NONE) {
                    event.type = Tp1RxEventType::TxAckDeadlineMiss;
                    ++_diagnostics.deadlineMissCount;
                } else {
                    event.type = Tp1RxEventType::TxAckResponse;
                    event.ackClass = tp1AckClassFromByte(message.data);
                    ++_diagnostics.responseEmittedCount;
                    noteUnsupportedAckByte(message.data);
                }
                (void)enqueueEvent(event);
                setState(DriverState::Idle);
                break;
            }

            case MessageType::TxArbitrationLost: {
                // Every try lost arbitration (the ISR restarts single losses
                // itself). Reported as an unusable acknowledgement, which the
                // MAC turns into TransmissionFailed: the frame did not get
                // through, and nothing the peer said was BUSY.
                Tp1RxEvent event;
                event.type = Tp1RxEventType::TxAckResponse;
                event.ackClass = Tp1AckClass::None;
                (void)enqueueEvent(event);
                setState(DriverState::Idle);
                break;
            }

            case MessageType::Collision:
                _collisionDetected = true;
                ++_collisionEventCount;
                (void)enqueueMediumStateChanged();
                break;

            default:
                // EarlyAckArmed, DlAckSuppressed, DlAckTxStart, DlAckDone and
                // TxFrameEnd are diagnostics; the trace sees them.
                break;
        }
    }

    bool enqueueMediumStateChanged()
    {
        Tp1RxEvent event;
        event.type = Tp1RxEventType::MediumStateChanged;
        return enqueueEvent(event);
    }

    void noteUnsupportedAckByte(uint8_t ackByte)
    {
        if (!isTp1AckByte(ackByte)) {
            ++_diagnostics.unsupportedRawIngressCount;
        }
    }

    // The ISR marks only a telegram's end, so a receive-frame slot opens on
    // the first message that belongs to one.
    void beginActiveFrameIfNeeded()
    {
        if (_activeFrameStarted) {
            return;
        }
        _activeFrameStarted = true;
        _activeFrameLength = 0;
        _activeFrameErrorFlags = 0;

        if (_state != DriverState::Transmitting) {
            setState(DriverState::Receiving);
        }

        Tp1RxEvent event;
        event.type = Tp1RxEventType::TelegramStart;
        (void)enqueueEvent(event);
    }

    DriverState _state{DriverState::Uninitialized};
    bool _collisionDetected{false};
    uint32_t _collisionEventCount{0};
    uint32_t _observedDroppedCount{0};
    Tp1AckDiagnosticsSnapshot _diagnostics{};
    RxCallback _rxCallback{};
    void* _rxContext{nullptr};

    std::array<uint8_t, MAX_RX_TELEGRAM_SIZE> _activeFrame{};
    size_t _activeFrameLength{0};
    bool _activeFrameStarted{false};
    uint8_t _activeFrameErrorFlags{0};
    uint32_t _activeFrameOverflowCount{0};

    std::array<Tp1RxEvent, EventQueueCapacity> _eventQueue{};
    size_t _eventHead{0};
    size_t _eventTail{0};
    size_t _eventCount{0};
};

} // namespace physical
} // namespace knx
