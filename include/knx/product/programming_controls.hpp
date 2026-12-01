// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file programming_controls.hpp
 * @brief The programming button and LED of a KNX device: one behaviour for every product
 *
 * Every KNX device has a programming button and a programming LED. ETS finds
 * an unaddressed device only while its programming mode is on, and the LED is
 * how the installer sees which device that is. ProgrammingControls is the
 * device-side behaviour around them, so that every product built on KNstaX
 * acts the same:
 *
 * | Gesture                                   | Effect                                   |
 * |-------------------------------------------|------------------------------------------|
 * | Press and release (before 10 s)           | Programming mode on, or off if it was on |
 * | Hold 10 s                                 | LED flashes fast: factory reset armed    |
 * | ... and release while it flashes (5 s)    | Factory reset                            |
 * | ... or keep holding past that             | Disarmed; releasing does nothing         |
 * | Programming mode on for 15 min            | Programming mode off, however it came on |
 *
 * The LED, by priority: the fast flash of an armed factory reset; a slow
 * blink while the product identifies itself; steady on in programming mode;
 * otherwise whatever the product's own indication asks for.
 *
 * The class is pure logic. It reads no pins and changes no state outside
 * itself: the firmware samples the button and passes the programming mode it
 * sees, acts on the event update() returns, and drives its LED from ledOn().
 * Programming mode is passed in rather than owned because ETS changes it too
 * (PID_PROG_MODE of the Device Object), and a device with more than one
 * protocol may hold it outside the KNX stack. For the same reason the events
 * name the state wanted (on, off), never a toggle: a toggle applied after ETS
 * has already turned the mode off would turn it on again.
 *
 * A button already pressed when the first update() runs is ignored until it
 * is released, so a stuck or shorted button cannot arm a factory reset at
 * every start.
 *
 * With a CommissionedProductRuntime `app`:
 *
 * @code
 *   switch (controls.update(buttonPressed(), app.isProgrammingModeActive(), nowMs)) {
 *       case ProgrammingControlsEvent::EnterProgrammingMode:    app.requestProgrammingMode(true); break;
 *       case ProgrammingControlsEvent::LeaveProgrammingMode:
 *       case ProgrammingControlsEvent::ProgrammingModeTimedOut: app.requestProgrammingMode(false); break;
 *       case ProgrammingControlsEvent::FactoryReset:            (void)app.factoryReset(); break;
 *       default: break;
 *   }
 *   setLed(controls.ledOn(nowMs));
 * @endcode
 *
 * The product's own state goes back to ex-factory in its onFactoryReset()
 * binding, which every factory reset reaches, from ETS as well as from here.
 *
 * @thread_safety NOT thread-safe: one task calls update() and ledOn().
 */

#pragma once

#include <cstdint>

namespace knx::product {

/// Timings of ProgrammingControls, in milliseconds. The defaults are the
/// behaviour every KNstaX product shares; a product changes them only for a
/// reason its documentation states.
struct ProgrammingControlsConfig {
    /// The button must read the same this long before a change counts.
    uint32_t debounceMs{50};
    /// Held this long, a factory reset is armed and the LED flashes fast.
    uint32_t factoryResetHoldMs{10'000};
    /// Released within this window after arming, the device is reset.
    uint32_t factoryResetWindowMs{5'000};
    /// Programming mode ends by itself after this long; 0 never ends it.
    uint32_t programmingModeTimeoutMs{15u * 60u * 1000u};
    /// Half period of the armed factory reset's flash (5 Hz by default).
    uint32_t factoryResetFlashHalfPeriodMs{100};
    /// Half period of the identify blink (1 Hz by default).
    uint32_t identifyBlinkHalfPeriodMs{500};
};

/// What ProgrammingControls::update() asks the firmware to do (or to log).
enum class ProgrammingControlsEvent : uint8_t {
    None,
    /// The button was pressed with programming mode off: turn it on.
    EnterProgrammingMode,
    /// The button was pressed with programming mode on: turn it off.
    LeaveProgrammingMode,
    /// Programming mode has been on for the timeout: turn it off.
    ProgrammingModeTimedOut,
    /// Held long enough: a release now resets. Nothing to do but log.
    FactoryResetArmed,
    /// Held past the window: a release now does nothing. Nothing to do but log.
    FactoryResetCancelled,
    /// Released while armed: reset the device to ex-factory.
    FactoryReset,
};

/// A short English name for logs ("enter programming mode", ...).
const char* programmingControlsEventName(ProgrammingControlsEvent event);

/// What the LED shows besides programming mode and the armed factory reset.
struct ProgrammingIndication {
    /// The product identifies itself (a service tool asked which unit it is
    /// talking to): the LED blinks slowly.
    bool identify{false};
    /// The product's own use of the LED, shown when nothing above applies.
    bool application{false};
};

class ProgrammingControls {
public:
    explicit ProgrammingControls(const ProgrammingControlsConfig& config = {}) : _config(config) {}

    /**
     * One sample of the button and of programming mode. Call it regularly,
     * every few milliseconds and at least once per debounce period; the
     * timings are only as fine as the calls.
     *
     * @param buttonPressed           The button's level now, true when pressed
     * @param programmingModeActive   Programming mode as the device holds it now
     * @param nowMs                   A monotonic millisecond clock; wraps safely
     * @return At most one event per call. The button's events come first; a
     *         timeout due in the same call is reported by the next one.
     */
    ProgrammingControlsEvent update(bool buttonPressed, bool programmingModeActive, uint32_t nowMs);

    /// The LED's level at @p nowMs, from the last update() and @p indication.
    bool ledOn(uint32_t nowMs, ProgrammingIndication indication = {}) const;

    /// True while a release would reset the device.
    bool factoryResetArmed() const { return _press == Press::Armed; }

    const ProgrammingControlsConfig& config() const { return _config; }

private:
    enum class Press : uint8_t {
        Ignored,    ///< pressed since before the first update(): wait for a release
        Released,
        Short,      ///< pressed, not yet held long enough to arm
        Armed,      ///< held long enough; a release now resets
        Cancelled,  ///< held past the window; a release now does nothing
    };

    ProgrammingControlsEvent followButton(bool stable, uint32_t nowMs);

    ProgrammingControlsConfig _config;
    bool _sampled{false};        ///< the first update() has run
    bool _raw{false};            ///< the last sample
    bool _stable{false};         ///< the debounced level
    uint32_t _rawSince{0};       ///< when the samples last changed
    Press _press{Press::Released};
    uint32_t _pressedAt{0};
    bool _programmingMode{false};
    uint32_t _programmingModeSince{0};
};

} // namespace knx::product
