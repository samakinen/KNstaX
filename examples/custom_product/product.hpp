// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/// What ETS sees of the pump: a switch, and a status of the product's own type.

#pragma once

#include "pump_status_dpt.hpp"

#include "knx/product/commissioned_product.hpp"

enum class Port : uint16_t { Switch, Status };

constexpr auto kPumpProduct = knx::product::makeCommissionedProduct(
    knx::product::makeEndpointDefinition<
        Port,
        knx::product::CommandPort<Port::Switch, "switch", "Pump on/off", knx::application::dpt::Switch>,
        knx::product::StatePort<Port::Status, "status", "Pump status", PumpStatusDpt>>(
        knx::product::ProductIdentity{
            .productKey = "custom_pump",
            .productDisplayName = "Custom pump",
            .manufacturerId = knx::ManufacturerId(0x00FA),  // the KNX Association's, for tests
            .medium = knx::product::endpoint::Medium::TP1,
            .applicationNumber = 1,
            .applicationVersion = 1,
            .firmwareRevision = 1,
        },
        knx::product::PersistencePolicy{
            .namespacePrefix = "custom_pump",
            .schemaVersion = 1,
            .persistKnxState = true,
        }));
