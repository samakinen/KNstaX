// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/// A bus driver of the product's own. The other end of the "transceiver" is a
/// Wire that the program reads and writes, where a real driver has a UART or a
/// radio chip.

#pragma once

#include "knx/physical/tp1_medium_backend.hpp"

#include <deque>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

/// The bus, from the side of the other devices on it. Frames are whole TP1
/// frames, check octet included.
class Wire {
public:
    using Frame = std::vector<uint8_t>;

    void put(Frame frame)  ///< another device sends
    {
        const std::lock_guard lock(_mutex);
        _toDevice.push_back(std::move(frame));
    }
    std::optional<Frame> take()  ///< what our device sent, oldest first
    {
        const std::lock_guard lock(_mutex);
        return pop(_fromDevice);
    }

private:
    friend class WireDriver;
    static std::optional<Frame> pop(std::deque<Frame>& queue)
    {
        if (queue.empty()) {
            return std::nullopt;
        }
        std::optional<Frame> frame(std::move(queue.front()));
        queue.pop_front();
        return frame;
    }

    std::mutex _mutex;
    std::deque<Frame> _toDevice;
    std::deque<Frame> _fromDevice;
};

class WireDriver final : public knx::physical::Tp1MediumBackend {
public:
    using Event = knx::physical::Tp1RxEvent;
    using EventType = knx::physical::Tp1RxEventType;
    using State = knx::physical::Tp1MediumState;

    explicit WireDriver(Wire& wire) : _wire(wire) {}

    knx::util::Result<void> init(const knx::physical::Tp1MediumConfig&) override
    {
        _state = State::Idle;
        return knx::util::Result<void>::ok();
    }
    void close() override { _state = State::Uninitialized; }

    knx::util::Result<size_t> sendFrame(std::span<const uint8_t> frame) override
    {
        const std::lock_guard lock(_wire._mutex);
        _wire._fromDevice.emplace_back(frame.begin(), frame.end());
        _outcomePending = true;
        return frame.size();
    }

    /// Called by the stack, often: it reports what happened since the last time.
    knx::util::Result<void> service() override
    {
        std::optional<Wire::Frame> received;
        bool sent = false;
        {
            const std::lock_guard lock(_wire._mutex);
            sent = std::exchange(_outcomePending, false);
            received = Wire::pop(_wire._toDevice);
        }
        if (sent) {  // somebody on this bus acknowledges everything
            Event event;
            event.type = EventType::TxAckResponse;
            event.ackClass = knx::physical::Tp1AckClass::Ack;
            _callback(event, _context);
        }
        if (received) {
            Event event;
            event.type = EventType::TelegramEnd;
            event.frame = *received;  // valid during the callback only
            _callback(event, _context);
        }
        return knx::util::Result<void>::ok();
    }

    void setEventCallback(knx::physical::Tp1EventCallback callback, void* context) override
    {
        _callback = std::move(callback);
        _context = context;
    }
    State getState() const override { return _state; }
    knx::physical::Tp1CapabilityProfile getCapabilities() const override
    {
        knx::physical::Tp1CapabilityProfile profile;
        profile.supportsHardwareAutoAck = true;
        profile.supportsDetailedTxConfirm = true;
        profile.reportsEveryTxOutcome = true;
        return profile;
    }
    knx::util::Result<void> setBusMonitorMode(bool) override { return knx::util::Result<void>::ok(); }

private:
    Wire& _wire;
    knx::physical::Tp1EventCallback _callback;
    void* _context{nullptr};
    State _state{State::Uninitialized};
    bool _outcomePending{false};
};
