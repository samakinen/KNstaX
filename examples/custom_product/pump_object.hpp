// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/// An interface object of the product's own: what a service tool reads and
/// sets, and what has no place among the group objects.

#pragma once

#include "knx/objects/product_interface_object.hpp"

#include <array>
#include <cstdint>

class PumpObject final : public knx::objects::ProductInterfaceObject {
public:
    static constexpr uint16_t kType = 50001;
    static constexpr auto kPidServiceInterval = static_cast<knx::application::PropertyID>(201);
    static constexpr auto kPidLitres = static_cast<knx::application::PropertyID>(202);
    static constexpr uint16_t kDefaultServiceInterval = 365;

    uint16_t serviceIntervalDays() const { return _serviceIntervalDays; }
    uint32_t litres() const { return _litres; }

    void addLitres(uint32_t amount)
    {
        _litres += amount;
        persistedValueChanged();
    }

    knx::InterfaceObjectType objectType() const override { return knx::InterfaceObjectType(kType); }
    knx::objects::KernelBinding kernelBinding() const override
    {
        return {kProperties.data(), kProperties.size(), {const_cast<PumpObject*>(this)}};
    }
    uint8_t persistenceSlot() const override { return 0; }

    /// The counter belongs to the pump, not to the installation: it stays.
    void onMasterReset(knx::application::EraseCode code) override
    {
        if (code == knx::application::EraseCode::FactoryReset
                || code == knx::application::EraseCode::FactoryResetWithoutIndividualAddress) {
            _serviceIntervalDays = kDefaultServiceInterval;
        }
    }

private:
    // Before the accessors: these are constant expressions, which see only what
    // is declared above them.
    uint16_t _serviceIntervalDays{kDefaultServiceInterval};
    uint32_t _litres{0};

    static constexpr knx::objects::ScalarPropertyData<PumpObject, uint16_t> kServiceInterval{
        [](const PumpObject& pump) { return knx::util::Result<uint16_t>(pump._serviceIntervalDays); },
        [](PumpObject& pump, const uint16_t& days) {
            if (days == 0) {
                return knx::util::Result<void>::err(knx::util::ErrorCode::InvalidParameter);
            }
            pump._serviceIntervalDays = days;
            return knx::util::Result<void>::ok();
        }};
    static constexpr knx::objects::ScalarPropertyData<PumpObject, uint32_t> kLitres{
        [](const PumpObject& pump) { return knx::util::Result<uint32_t>(pump._litres); },
        [](PumpObject& pump, const uint32_t& litres) {
            pump._litres = litres;
            return knx::util::Result<void>::ok();
        }};
    static const std::array<knx::objects::PropertyHandler, 3> kProperties;
};

inline constexpr std::array<knx::objects::PropertyHandler, 3> PumpObject::kProperties{
    knx::objects::objectTypeProperty<PumpObject::kType>(),
    // Read and written by a tool, and stored.
    knx::objects::persistedProperty(knx::objects::ScalarProperty<PumpObject, uint16_t>::make(
        PumpObject::kPidServiceInterval, knx::application::PropertyDataType::UnsignedInt,
        knx::objects::PropertyCapability::ReadWrite, &PumpObject::kServiceInterval)),
    // Stored too, but a tool can only read it.
    knx::objects::persistedProperty(
        knx::objects::ScalarProperty<PumpObject, uint32_t>::make(
            PumpObject::kPidLitres, knx::application::PropertyDataType::UnsignedLong,
            knx::objects::PropertyCapability::ReadWrite, &PumpObject::kLitres),
        knx::objects::PropertyCapability::ReadOnly),
};
