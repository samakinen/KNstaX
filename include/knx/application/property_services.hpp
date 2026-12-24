// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file property_services.hpp
 * @brief Property service handlers
 * 
 * Handles property value read/write and property description services.
 * Per KNX spec 03/03/07 (Application Layer).
 */

#pragma once

#include "knx/config.hpp"
#include "knx/application/property.hpp"
#include "knx/application/apci_services.hpp"
#include "knx/application/property_gateway.hpp"
#include "knx/types.hpp"
#include "knx/util/result.hpp"
#include <cstddef>
#include <cstdint>

#include "knx/util/inplace_function.hpp"
#include <optional>
#include <span>

namespace knx {
namespace application {

/**
 * @brief Property value response callback
 */
using PropertyValueResponseCallback = util::InplaceFunction<void(
    const IndividualAddress& destination,
    const PropertyValueResponse& response
), ::knx::config::callbackBytes(32)>;

/**
 * @brief Property description response callback
 */
using PropertyDescriptionResponseCallback = util::InplaceFunction<void(
    const IndividualAddress& destination,
    InterfaceObjectIndex objectIndex,
    PropertyID propertyId,
    PropertyIndex propertyIndex,
    PropertyWriteAccess writeAccess,
    PropertyDataType type,
    uint16_t maxElements,
    uint8_t readLevel,
    uint8_t writeLevel
), ::knx::config::callbackBytes(32)>;

/**
 * @brief Property Services
 * 
 * Handles A_PropertyValue_Read/Write and A_PropertyDescription_Read.
 */
class PropertyServices {
public:
    /// The interface objects are reached through @p access.
    explicit PropertyServices(const PropertyGateway& access) : _access(access) {}

    /**
     * @brief Set property value response callback
     */
    void setValueResponseCallback(PropertyValueResponseCallback callback);
    
    /**
     * @brief Set property description response callback
     */
    void setDescriptionResponseCallback(PropertyDescriptionResponseCallback callback);


    /**
     * @brief Handle property value read request
     * 
     * @param source Source address
     * @param request Read request
     * @return Result<void> indicating success or error
     */
    util::Result<void> handleValueRead(
        const IndividualAddress& source,
        const PropertyValueReadRequest& request
    );
    
    /**
     * @brief Handle property value write request
     * 
     * @param source Source address
     * @param request Write request
     * @return Result<void> indicating success or error
     */
    util::Result<void> handleValueWrite(
        const IndividualAddress& source,
        const PropertyValueWriteRequest& request
    );
    
    /**
     * @brief Handle property description read request
     * 
     * @param source Source address
     * @param objectIndex Object index
     * @param propertyId Property ID or index
     * @param propertyIndex Property index (0 for ID query)
     * @return Result<void> indicating success or error
     */
    util::Result<void> handleDescriptionRead(
        const IndividualAddress& source,
        InterfaceObjectIndex objectIndex,
        PropertyID propertyId,
        PropertyIndex propertyIndex
    );
    
private:
    PropertyValueResponseCallback _valueResponseCallback;
    PropertyDescriptionResponseCallback _descriptionResponseCallback;

    const PropertyGateway& _access;
};

} // namespace application
} // namespace knx
