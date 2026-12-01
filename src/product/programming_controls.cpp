// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file programming_controls.cpp
 * @brief The programming button and LED behaviour (see programming_controls.hpp)
 */

#include "knx/product/programming_controls.hpp"

namespace knx::product {

const char* programmingControlsEventName(ProgrammingControlsEvent event)
{
    switch (event) {
        case ProgrammingControlsEvent::None: return "none";
        case ProgrammingControlsEvent::EnterProgrammingMode: return "enter programming mode";
        case ProgrammingControlsEvent::LeaveProgrammingMode: return "leave programming mode";
        case ProgrammingControlsEvent::ProgrammingModeTimedOut: return "programming mode timed out";
        case ProgrammingControlsEvent::FactoryResetArmed: return "factory reset armed: release the button";
        case ProgrammingControlsEvent::FactoryResetCancelled: return "factory reset cancelled: held too long";
        case ProgrammingControlsEvent::FactoryReset: return "factory reset";
    }
    return "?";
}

ProgrammingControlsEvent ProgrammingControls::update(bool buttonPressed, bool programmingModeActive, uint32_t nowMs)
{
    if (!_sampled) {
        _sampled = true;
        _raw = buttonPressed;
        _stable = buttonPressed;
        _rawSince = nowMs;
        _press = buttonPressed ? Press::Ignored : Press::Released;
    } else if (buttonPressed != _raw) {
        _raw = buttonPressed;
        _rawSince = nowMs;
    }
    if (_raw != _stable && nowMs - _rawSince >= _config.debounceMs) {
        _stable = _raw;
    }

    // The timeout runs from whenever programming mode came on, by any route.
    if (programmingModeActive && !_programmingMode) {
        _programmingModeSince = nowMs;
    }
    _programmingMode = programmingModeActive;

    if (const auto event = followButton(_stable, nowMs); event != ProgrammingControlsEvent::None) {
        return event;
    }
    if (_programmingMode && _config.programmingModeTimeoutMs != 0u
        && nowMs - _programmingModeSince >= _config.programmingModeTimeoutMs) {
        // Restarted, so a firmware that cannot leave programming mode yet is
        // reminded once per timeout rather than at every call.
        _programmingModeSince = nowMs;
        return ProgrammingControlsEvent::ProgrammingModeTimedOut;
    }
    return ProgrammingControlsEvent::None;
}

ProgrammingControlsEvent ProgrammingControls::followButton(bool stable, uint32_t nowMs)
{
    if (!stable) {
        const Press was = _press;
        _press = Press::Released;
        switch (was) {
            case Press::Short:
                return _programmingMode ? ProgrammingControlsEvent::LeaveProgrammingMode
                                        : ProgrammingControlsEvent::EnterProgrammingMode;
            case Press::Armed: return ProgrammingControlsEvent::FactoryReset;
            default: return ProgrammingControlsEvent::None;
        }
    }

    const uint32_t held = nowMs - _pressedAt;
    switch (_press) {
        case Press::Released:
            _press = Press::Short;
            _pressedAt = nowMs;
            return ProgrammingControlsEvent::None;
        case Press::Short:
            if (held >= _config.factoryResetHoldMs) {
                _press = Press::Armed;
                return ProgrammingControlsEvent::FactoryResetArmed;
            }
            return ProgrammingControlsEvent::None;
        case Press::Armed:
            if (held >= _config.factoryResetHoldMs + _config.factoryResetWindowMs) {
                _press = Press::Cancelled;
                return ProgrammingControlsEvent::FactoryResetCancelled;
            }
            return ProgrammingControlsEvent::None;
        case Press::Ignored:
        case Press::Cancelled:
            return ProgrammingControlsEvent::None;
    }
    return ProgrammingControlsEvent::None;
}

bool ProgrammingControls::ledOn(uint32_t nowMs, ProgrammingIndication indication) const
{
    if (_press == Press::Armed) {
        const uint32_t half = _config.factoryResetFlashHalfPeriodMs;
        return half == 0u || ((nowMs - _pressedAt) / half) % 2u == 0u;
    }
    if (indication.identify) {
        const uint32_t half = _config.identifyBlinkHalfPeriodMs;
        return half == 0u || (nowMs / half) % 2u == 0u;
    }
    if (_programmingMode) {
        return true;
    }
    return indication.application;
}

} // namespace knx::product
