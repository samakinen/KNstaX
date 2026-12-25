// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file property_gateway.hpp
 * @brief The one path from a property service to an interface object
 *
 * The classic (A_PropertyValue_*, A_PropertyDescription_Read) and the extended
 * services (A_PropertyExt*) differ in how they address a property and in how
 * they answer. What happens in between is the same and is here: may this
 * partner make this access, and if so, make it. Each service only translates
 * the outcome.
 */

#pragma once

#include "knx/application/function_property_services.hpp"
#include "knx/application/property.hpp"
#include "knx/config.hpp"
#include "knx/types.hpp"
#include "knx/util/inplace_function.hpp"
#include "knx/util/result.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace knx {
namespace application {

struct PropertyDescriptionInfo {
    InterfaceObjectIndex objectIndex{};
    PropertyID propertyId{};
    PropertyIndex propertyIndex{};
    PropertyWriteAccess writeAccess{PropertyWriteAccess::Denied};
    /// False for a write-only property. Not part of the classic description
    /// PDU, but the extended value services answer E_ACCESS_WRITE_ONLY with it.
    bool readable{true};
    PropertyDataType type{PropertyDataType::GenericData};
    uint16_t maxElements{1};
    uint8_t readLevel{0};
    uint8_t writeLevel{0};
    /// Datapoint Type of the property, 0/0 when none is known (extended
    /// description only).
    uint16_t dptMain{0};
    uint16_t dptSub{0};
};

/**
 * @brief The interface objects, as the property services see them
 *
 * Addressed by object index throughout: a type is not enough where a device
 * has several objects of one type.
 */
class PropertyBackend {
public:
    /// Type of the object at @p index, nullopt when there is none.
    virtual std::optional<InterfaceObjectType> objectTypeAt(InterfaceObjectIndex index) const = 0;

    /// 03/05/01 §4.18.5.2.5: "The Object Instance shall for each Object Type
    /// start with 1 and shall ascend with the local Interface Object index in
    /// the device."
    virtual std::optional<InterfaceObjectIndex> findObject(InterfaceObjectType type, uint16_t instance) const = 0;

    /// By @p propertyId, or by @p propertyIndex when that is zero.
    virtual std::optional<PropertyDescriptionInfo> describe(InterfaceObjectIndex index, PropertyID propertyId,
                                                            PropertyIndex propertyIndex) const = 0;

    /// @return the octets written to @p out.
    virtual util::Result<size_t> read(InterfaceObjectIndex index, PropertyID propertyId, uint16_t startIndex,
                                      uint8_t elementCount, std::span<uint8_t> out) = 0;

    virtual util::Result<void> write(InterfaceObjectIndex index, PropertyID propertyId, uint16_t startIndex,
                                     std::span<const uint8_t> data) = 0;

protected:
    ~PropertyBackend() = default;
};

/// What a client wants with a property. Enumerate is a description read by
/// Property Index: discovery, before the client knows the identifiers.
enum class PropertyUse : uint8_t { Read, Write, Enumerate };

/// Whether the Access Policies let the current request access a property.
using PropertyAccessPolicy = util::InplaceFunction<bool(
    uint16_t objectType, uint16_t propertyId, PropertyUse use), ::knx::config::callbackBytes(32)>;

/// The A_Authorize level of a partner (03/03/07 §3.5.7).
using AccessLevelQuery =
    util::InplaceFunction<uint8_t(const IndividualAddress& source), ::knx::config::callbackBytes(32)>;

class PropertyGateway {
public:
    /// @p backend outlives this, or is replaced by nullptr.
    void setBackend(PropertyBackend* backend) { _backend = backend; }
    void setPolicy(PropertyAccessPolicy policy) { _policy = std::move(policy); }
    void setAccessLevelQuery(AccessLevelQuery query) { _accessLevel = std::move(query); }

    /// The object of (type, 1-based instance); nullopt when there is none.
    std::optional<InterfaceObjectIndex> findObject(uint16_t objectType, uint16_t instance) const;

    /**
     * @brief Description of a property, by PID or (PID 0) by index
     * @return InvalidAddress when the object or property does not exist;
     *         AccessDenied when the Access Policy refuses it.
     */
    util::Result<PropertyDescriptionInfo> describe(InterfaceObjectIndex index, uint16_t propertyId,
                                                   uint16_t propertyIndex) const;

    /**
     * @brief May @p source read or write this property?
     *
     * Checked in this order: Access Policy, existence, direction, access level.
     * @return the property's description, or AccessDenied (policy or level),
     *         InvalidAddress (no such object or property), WriteOnly, ReadOnly.
     */
    util::Result<PropertyDescriptionInfo> authorize(const IndividualAddress& source, InterfaceObjectIndex index,
                                                    uint16_t propertyId, bool write) const;

    /**
     * @brief Read elements of a property authorize() has let through
     *
     * Start index 0 reads the current number of elements, one element of two
     * octets however many were asked for (03/03/07 §3.4.4.1).
     */
    util::Result<size_t> read(const PropertyDescriptionInfo& property, uint16_t startIndex, uint8_t elementCount,
                              std::span<uint8_t> out) const;

    util::Result<void> write(const PropertyDescriptionInfo& property, uint16_t startIndex,
                             std::span<const uint8_t> data) const;

#if KNX_FEATURE_FUNCTION_PROPERTIES
    void setFunctionPropertyHandler(FunctionPropertyHandler handler) { _function = std::move(handler); }

    /**
     * @brief Invoke a function property
     *
     * The stack's own functions decide for themselves who may use them; one of
     * a product's object (type from 50 001) has the access levels its table
     * gives it, and they are checked here. Reading the state of either is a
     * read to the Access Policy.
     * @return an error when the property is not a function property.
     */
    util::Result<FunctionPropertyResult> invoke(const IndividualAddress& source,
                                                const FunctionPropertyRequest& request) const;
#endif

private:
    PropertyBackend* _backend{nullptr};
    PropertyAccessPolicy _policy;
    AccessLevelQuery _accessLevel;
#if KNX_FEATURE_FUNCTION_PROPERTIES
    FunctionPropertyHandler _function;
#endif
};

} // namespace application
} // namespace knx
