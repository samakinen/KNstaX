// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

#pragma once

/**
 * @file sending_gate.hpp
 * @brief When a device may send telegrams of its own after a start
 *
 * A device sends nothing of its own until it is Operational, and nothing
 * until a delay after the start has passed. The delay keeps a bus-wide
 * power-up from making every device transmit at once: a fixed one is usually
 * an ETS parameter ("delay after bus voltage recovery"), a random one spreads
 * devices with the same setting. While it lasts, the product's state keeps
 * changing; what is due goes out when sending starts.
 *
 * The gate decides; the product acts. Call update() from the loop that
 * publishes, before publishing, with the lifecycle as it stands. Every
 * transition is then seen by the update after it, whatever caused it (ETS, the
 * programming button, a download):
 *
 *  - becameOperational: the device has just become Operational, which includes
 *    the first update of a device that starts commissioned. The association
 *    table is now the project's (CommissionedProductRuntime::
 *    forEachUnlinkedTransmitObject).
 *  - holdStarted: Operational, but the start delay is not over. Once per start.
 *  - startedSending: sending starts or resumes (after programming mode, say).
 *  - firstSinceStart: sending starts for the first time since the start: the
 *    product's one-off sends after a start (values to send after a start, an
 *    "in operation" telegram) go now.
 *
 * Programming mode and a lost individual address stop sending; leaving them
 * resumes it without repeating the one-off sends or the delay.
 *
 * Platform-free and allocation-free. Time is any monotonic 32-bit count
 * (milliseconds, RTOS ticks) that wraps; the delay is in the same unit.
 */

#include <cstdint>

namespace knx {
namespace product {

class SendingGate {
public:
    /// What changed on this update.
    struct Step {
        bool becameOperational{false};
        bool holdStarted{false};
        bool startedSending{false};
        bool firstSinceStart{false};
    };

    SendingGate() = default;

    /// The device starts at @p now; it sends from @p delay later.
    constexpr SendingGate(uint32_t now, uint32_t delay) { start(now, delay); }

    /// Restart the gate: no sending, the delay counted from @p now.
    constexpr void start(uint32_t now, uint32_t delay)
    {
        _startedAt = now;
        _delay = delay;
        _wasOperational = false;
        _sending = false;
        _sentSinceStart = false;
        _holdReported = false;
    }

    /// Follow the device at @p now; @p operational: its lifecycle is Operational.
    constexpr Step update(uint32_t now, bool operational)
    {
        Step step{};
        step.becameOperational = operational && !_wasOperational;
        _wasOperational = operational;
        if (!operational) {
            _sending = false;
            return step;
        }
        if (_sending) {
            return step;
        }
        if (!delayOver(now)) {
            if (!_holdReported) {
                _holdReported = true;
                step.holdStarted = true;
            }
            return step;
        }
        _sending = true;
        step.startedSending = true;
        step.firstSinceStart = !_sentSinceStart;
        _sentSinceStart = true;
        return step;
    }

    /// True while the device may send: Operational and the delay over, as of the last update().
    constexpr bool sending() const { return _sending; }

    /// The start delay, as given to start().
    constexpr uint32_t delay() const { return _delay; }

    /// True once @p now is @p delay or more after the start, across wrap-around.
    constexpr bool delayOver(uint32_t now) const { return now - _startedAt >= _delay; }

private:
    uint32_t _startedAt{0};
    uint32_t _delay{0};
    bool _wasOperational{false};
    bool _sending{false};
    bool _sentSinceStart{false};
    bool _holdReported{false};
};

}  // namespace product
}  // namespace knx
