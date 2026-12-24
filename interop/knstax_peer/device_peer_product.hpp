// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file device_peer_product.hpp
 * @brief The product behind knstax_device_peer: small, but with everything a
 *        commissioning tool has to get right.
 *
 * Parameters of four widths and kinds (a number with bounds, an option list,
 * a bool, a 16-bit number shown by a condition, a DPT 9 float), a command, a
 * state and an in/out object. The same header is the device and, through
 * knx_commissioned_product(), its product file, so a tool commissions the
 * device from the file this header produces.
 */

#pragma once

#include "knx/product/commissioned_product.hpp"

namespace device_peer {

using namespace knx;
using namespace knx::application;
using namespace knx::product;

enum class Port : uint16_t {
    Relay = 0,
    RelayState = 1,
    Setpoint = 2,
};

enum class Mode : uint8_t { Normal, Inverted };

enum class P : uint16_t {
    StartupDelayS = 0,
    RelayMode = 1,
    SendStateCyclically = 2,
    StateCycleS = 3,
    DefaultSetpoint = 4,
};

inline constexpr auto kModeOptions = params::options<Mode>({{Mode::Normal, "Normal"}, {Mode::Inverted, "Inverted"}});

inline constexpr auto kParameters = params::parameterLayout(params::parameterBlock<P>(
    {.key = "device", .name = "Device"},
    params::param<P::StartupDelayS, uint8_t>({.name = "Start-up delay", .def = 2, .min = 0, .max = 60, .unit = "s"}),
    params::param<P::RelayMode, Mode>({.name = "Relay", .def = Mode::Normal, .options = kModeOptions}),
    params::param<P::SendStateCyclically, bool>({.name = "Send the state cyclically"}),
    params::param<P::StateCycleS, uint16_t>({.name = "Every", .def = 60, .min = 1, .max = 3600, .unit = "s",
                                             .visible = params::when<P::SendStateCyclically>(true)}),
    params::param<P::DefaultSetpoint, Dpt9Float>({.name = "Default setpoint", .def = 21, .min = 5, .max = 35,
                                                  .unit = "°C"})));

inline constexpr auto kProduct = makeCommissionedProduct<kParameters>(
    makeEndpointDefinition<Port,
                           semantics::SwitchCommand<Port::Relay, "relay", "Relay">,
                           semantics::SwitchState<Port::RelayState, "relay_state", "Relay state">,
                           semantics::TemperatureStateInOut<Port::Setpoint, "setpoint", "Setpoint">>(
        ProductIdentity{
            .productKey = "knstax_device_peer",
            .productDisplayName = "KNstaX interop device",
            .manufacturerId = ManufacturerId(0x00FA),
            .medium = endpoint::Medium::TP1,
            .applicationNumber = 90,
            .applicationVersion = 1,
            .firmwareRevision = 1,
            // What a TP-UART2 device takes: downloads have to be chunked.
            .maxApduLength = 55,
        },
        PersistencePolicy{
            .namespacePrefix = "device_peer",
            .schemaVersion = 1,
            .persistKnxState = true,
        }));

} // namespace device_peer
