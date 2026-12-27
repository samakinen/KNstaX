// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * TP1 Thermostat example.
 *
 * Demonstrates the commissioned-product guide lane:
 *   - business-port endpoint definition instead of manual communication-object registration
 *   - typed parameter access lives next to typed command/state bindings
 *   - commissioned product startup owns runtime assembly and KNX-state persistence wiring
 *   - outgoing process traffic stays suppressed until commissioning assigns an operational IA
 *   - the programming button and LED through ProgrammingControls (simulated: a
 *     host has no button)
 */

#include "knx/product/commissioned_product.hpp"
#include "knx/physical/null_tp1_medium_backend.hpp"
#include "knx/platform/linux_platform.hpp"
#include "knx/product/programming_controls.hpp"
#include "knx/util/log.hpp"

#include <cmath>
#include <memory>

using namespace knx::application;
using namespace knx;
using namespace knx::product;

namespace {

enum class ThermostatPort : uint16_t {
    Setpoint = 0,
    MeasuredTemperature = 1,
    HvacMode = 2,
};

enum class ThermostatParameter : uint16_t {
    DefaultSetpoint = 0,
};

// One ETS parameter. A DPT 9 value, the KNX float that ETS and third-party
// tools handle best.
inline constexpr auto kThermostatParameters =
    params::parameterLayout(params::parameterBlock<ThermostatParameter>(
        {.key = "thermostat", .name = "Thermostat"},
        params::param<ThermostatParameter::DefaultSetpoint, Dpt9Float>(
            {.name = "Default setpoint", .def = 22.0f, .min = 5, .max = 35, .unit = "°C", .key = "default_setpoint"})));

constexpr auto kThermostatProduct =
    makeCommissionedProduct<kThermostatParameters>(
        makeEndpointDefinition<ThermostatPort,
                               semantics::TemperatureStateInOut<ThermostatPort::Setpoint,
                                                                "setpoint_temperature",
                                                                "Setpoint Temperature">,
                               semantics::TemperatureState<ThermostatPort::MeasuredTemperature,
                                                           "measured_temperature",
                                                           "Measured Temperature",
                                                           false>,
                               semantics::HvacModeStateInOut<ThermostatPort::HvacMode,
                                                             "hvac_mode",
                                                             "HVAC Mode">>(
            ProductIdentity{
                .productKey = "tp1_thermostat",
                .productDisplayName = "TP1 Thermostat",
                .manufacturerId = ManufacturerId(0x00FA),
                .medium = endpoint::Medium::TP1,
                .applicationNumber = 2,
                .applicationVersion = 1,
                .firmwareRevision = 1,
                .maxApduLength = 254,
            },
            PersistencePolicy{
                .namespacePrefix = "tp1_thermostat",
                .schemaVersion = 1,
                .persistKnxState = true,
            }));

} // namespace

int main() {
    platform::LinuxPlatform platform;

    // Application state — in real firmware these come from sensors/actuators.
    float     roomTemp  = 21.0f;
    float     setpoint  = 0.0f;
    value::HVACMode hvacMode = value::HVACMode::Comfort;

    auto appResult = startCommissionedProduct(
        platform,
        kThermostatProduct,
        makeCommissionedBindings(kThermostatProduct)
            .onStateWrite<ThermostatPort::Setpoint>([&](float value) {
                setpoint = value;
                KNX_LOGI("Example.Thermostat", "Setpoint: %.1f C", setpoint);
            })
            .provideState<ThermostatPort::Setpoint>([&]() {
                return setpoint;
            })
            .provideState<ThermostatPort::MeasuredTemperature>([&]() {
                return roomTemp;
            })
            .onStateWrite<ThermostatPort::HvacMode>([&](value::HVACMode mode) {
                hvacMode = mode;
                KNX_LOGI("Example.Thermostat", "HVAC mode: %d", static_cast<int>(hvacMode));
            })
            .provideState<ThermostatPort::HvacMode>([&]() {
                return hvacMode;
            })
            .onParametersChanged([&](params::ViewFor<kThermostatParameters> parameters) {
                setpoint = parameters.block<ThermostatParameter>().get<ThermostatParameter::DefaultSetpoint>();
                KNX_LOGI("Example.Thermostat", "Default setpoint parameter: %.1f C", setpoint);
            })
            .onProgrammingModeChanged([](bool enabled) {
                KNX_LOGI("Example.Thermostat", "Programming mode: %s", enabled ? "ON" : "OFF");
            })
            .onLifecycleChanged([](product::DeviceLifecycleState state) {
                KNX_LOGI("Example.Thermostat", "Lifecycle: %s",
                         state == product::DeviceLifecycleState::Operational   ? "Operational" :
                         state == product::DeviceLifecycleState::Commissioning ? "Commissioning" :
                                                                                  "Uncommissioned");
            }),
        std::unique_ptr<physical::Tp1MediumBackend>(new physical::NullTp1MediumBackend()));

    if (appResult.isError()) {
        KNX_LOGE("Example.Thermostat", "Start failed: %d", static_cast<int>(appResult.error()));
        return 1;
    }

    auto app = std::move(appResult.value());
    setpoint = app->parameters().block<ThermostatParameter>().get<ThermostatParameter::DefaultSetpoint>();

    float lastPublishedRoomTemp = roomTemp;
    uint32_t lastPublishMs = 0;
    product::ProgrammingControls controls;
    bool ledOn = false;

    for (;;) {
        app->loop();
        const uint32_t now = platform.millis();

        // The programming button and LED. Real firmware samples its button
        // pin here and drives its LED from ledOn().
        constexpr bool kButtonPressed = false;
        switch (controls.update(kButtonPressed, app->isProgrammingModeActive(), now)) {
            case product::ProgrammingControlsEvent::EnterProgrammingMode:
                app->requestProgrammingMode(true);
                break;
            case product::ProgrammingControlsEvent::LeaveProgrammingMode:
            case product::ProgrammingControlsEvent::ProgrammingModeTimedOut:
                app->requestProgrammingMode(false);
                break;
            case product::ProgrammingControlsEvent::FactoryReset:
                if (const auto reset = app->factoryReset(); reset.isError()) {
                    KNX_LOGE("Example.Thermostat", "Factory reset failed: %d", static_cast<int>(reset.error()));
                }
                break;
            default:
                break;
        }
        if (controls.ledOn(now) != ledOn) {
            ledOn = !ledOn;
            KNX_LOGI("Example.Thermostat", "LED %s", ledOn ? "on" : "off");
        }

        // Simulate sensor read (replace with real hardware read).
        roomTemp += 0.01f;

        if (app->lifecycleState() == product::DeviceLifecycleState::Operational
            && ((now - lastPublishMs) >= 300'000u
                || std::fabs(roomTemp - lastPublishedRoomTemp) >= 0.5f)) {
            const auto publish = app->publish<ThermostatPort::MeasuredTemperature>(roomTemp);
            if (publish.isOk()) {
                lastPublishMs = now;
                lastPublishedRoomTemp = roomTemp;
            } else {
                KNX_LOGW("Example.Thermostat", "Temperature publish failed: %d", static_cast<int>(publish.error()));
            }
        }

        platform.delay(5);
    }
}
