// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file product_interface_object.hpp
 * @brief Base class for the interface objects a product adds to the device
 */

#pragma once

#include "knx/application/function_property_services.hpp"
#include "knx/application/restart_service.hpp"
#include "knx/objects/interface_object.hpp"
#include "knx/objects/property_datapoint_types.hpp"
#include "knx/objects/property_kernel.hpp"

#include <cstdint>
#include <optional>

namespace knx {
namespace objects {

/// PID_OBJECT_TYPE of an object of type @p Type, which every property table has.
template <uint16_t Type>
constexpr PropertyHandler objectTypeProperty()
{
    PropertyHandler handler{};
    handler.id = application::PropertyID::ObjectType;
    handler.type = application::PropertyDataType::UnsignedInt;
    handler.maxElements = 1;
    handler.read = [](const PropertyContext&, DomainIndex, uint16_t, util::ByteWriter& out, const void*) {
        return out.u16be(Type);
    };
    return handler;
}

/**
 * @brief Make @p handler part of the device's persistent state
 *
 * Storing a property needs both of its directions, so build it ReadWrite and
 * name the direction a management client has in @p onBus when that is less.
 */
constexpr PropertyHandler persistedProperty(PropertyHandler handler,
                                            PropertyCapability onBus = PropertyCapability::ReadWrite)
{
    handler.persisted = true;
    handler.capability = onBus;
    return handler;
}

/// Give @p handler access levels other than 3/3 ("anybody"): 0 is the most
/// privileged, which on a device without A_Authorize keys everybody has.
constexpr PropertyHandler withAccessLevels(PropertyHandler handler, uint8_t read, uint8_t write)
{
    handler.levels.read = static_cast<uint8_t>(read & 0x0Fu);
    handler.levels.write = static_cast<uint8_t>(write & 0x0Fu);
    return handler;
}

/**
 * @brief An interface object of a manufacturer-specific type
 *
 * A product derives from this, returns its type and its property table, and
 * hands the object to addInterfaceObject() before the device starts. ETS and
 * other management clients then reach its properties like those of any other
 * object: described, access checked, and stored with the rest of the device's
 * state when the table says so. See "Interface objects of your own" in
 * docs/reference/product_authoring_guide.md.
 *
 * The table (kernelBinding()) must not change while the device runs. The
 * object must outlive the device. Everything here is called from the context
 * that calls loop().
 */
class ProductInterfaceObject : public InterfaceObject {
public:
    ProductInterfaceObject() = default;
    ProductInterfaceObject(const ProductInterfaceObject&) = delete;
    ProductInterfaceObject& operator=(const ProductInterfaceObject&) = delete;

    /// persistenceSlot() of an object without persisted properties.
    static constexpr uint8_t kNoPersistenceSlot = 0xFF;
    static constexpr uint8_t kPersistenceSlots = 16;

    /**
     * @brief Where the persisted properties of this object are stored, 0 to 15
     *
     * Unique in the product, and part of its storage layout: an object that
     * changes its slot finds its stored values no more, and one that takes over
     * the slot of another reads that one's. That is why it is stated, and not
     * the order in which the objects are added.
     */
    virtual uint8_t persistenceSlot() const { return kNoPersistenceSlot; }

    /// Datapoint Type of a property for the extended property description,
    /// which ETS and other tools use to present the value. 0/0 is "none".
    virtual PropertyDatapointType datapointType(application::PropertyID /*propertyId*/) const { return {}; }

#if KNX_FEATURE_FUNCTION_PROPERTIES
    /**
     * @brief Run a function property (declared with FunctionProperty::make())
     *
     * The access levels of the property have been checked. An error means that
     * it is not a function property; a function that ran and failed returns a
     * result with a return code other than Success.
     */
    virtual util::Result<application::FunctionPropertyResult> invokeFunctionProperty(
        const IndividualAddress& /*source*/, const application::FunctionPropertyRequest& /*request*/)
    {
        return util::ErrorCode::OperationNotSupported;
    }
#endif

    /**
     * @brief A management client, or the device's own button, reset the device
     *
     * Called before the state is saved, so an object with persisted properties
     * sets back here what @p eraseCode covers: FactoryReset and
     * FactoryResetWithoutIndividualAddress for everything. What it leaves
     * alone survives the reset.
     */
    virtual void onMasterReset(application::EraseCode /*eraseCode*/) {}

protected:
    ~ProductInterfaceObject() = default;

    /**
     * @brief A persisted property changed by other means than a property write
     *
     * The device then saves it with its next save, within a few seconds. A
     * write by a management client does this by itself.
     */
    void persistedValueChanged() const
    {
        if (_changed != nullptr) {
            _changed(_changedContext);
        }
    }

private:
    friend class InterfaceObjectManager;
    void (*_changed)(void* context){nullptr};
    void* _changedContext{nullptr};
};

} // namespace objects
} // namespace knx
