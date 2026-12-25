// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

#include "knx/application/property_gateway.hpp"

#include "knx/util/log.hpp"

namespace knx {
namespace application {

namespace {
constexpr const char* TAG = "KNX.App.Prop";

/// The classic PropertyID is one octet; the extended services carry 12 bits.
/// No interface object here has a PID or a property index above 255, so
/// anything larger does not exist.
constexpr uint16_t kMaxPropertyId = 0xFFu;
} // namespace

std::optional<InterfaceObjectIndex> PropertyGateway::findObject(uint16_t objectType, uint16_t instance) const
{
    // Object instance is 1-based (03/05/01 §4.18.5.2.5); 0 does not exist.
    if (instance == 0 || _backend == nullptr) {
        return std::nullopt;
    }
    return _backend->findObject(InterfaceObjectType(objectType), instance);
}

util::Result<PropertyDescriptionInfo> PropertyGateway::describe(InterfaceObjectIndex index, uint16_t propertyId,
                                                               uint16_t propertyIndex) const
{
    const auto type = _backend != nullptr ? _backend->objectTypeAt(index) : std::nullopt;
    if (!type.has_value()) {
        return util::ErrorCode::InvalidAddress;
    }
    // 03/4/1 §6.2.6.3.4: the Permission for a description read is the OR of the
    // Permissions for the value's read and write. The read side is the weaker
    // of the two everywhere this stack restricts anything, so asking about it
    // is asking about the OR.
    if (propertyId != 0 && _policy && !_policy(type->value(), propertyId, PropertyUse::Read)) {
        return util::ErrorCode::AccessDenied;
    }
    // A Property Identifier other than zero makes the index meaningless: it
    // "shall be ignored" (03/03/07 §3.4.3.2).
    const uint16_t effectiveIndex = propertyId == 0 ? propertyIndex : uint16_t{0};
    if (propertyId > kMaxPropertyId || effectiveIndex > kMaxPropertyId) {
        return util::ErrorCode::InvalidAddress;
    }
    const auto info = _backend->describe(index, static_cast<PropertyID>(propertyId),
                                         PropertyIndex(static_cast<uint8_t>(effectiveIndex)));
    if (!info.has_value()) {
        return util::ErrorCode::InvalidAddress;
    }
    // By index the property is known only now.
    if (propertyId == 0 && _policy
        && !_policy(type->value(), static_cast<uint8_t>(info->propertyId), PropertyUse::Enumerate)) {
        return util::ErrorCode::AccessDenied;
    }
    return *info;
}

util::Result<PropertyDescriptionInfo> PropertyGateway::authorize(const IndividualAddress& source,
                                                                InterfaceObjectIndex index, uint16_t propertyId,
                                                                bool write) const
{
    const auto type = _backend != nullptr ? _backend->objectTypeAt(index) : std::nullopt;
    if (!type.has_value()) {
        return util::ErrorCode::InvalidAddress;
    }
    const auto refuse = [&](util::ErrorCode error, const char* why) {
        KNX_LOGW(TAG, "Property %s refused (%s): src=0x%04X type=%u index=%u pid=%u", write ? "write" : "read", why,
                 source.raw, static_cast<unsigned>(type->value()), static_cast<unsigned>(index.value()),
                 static_cast<unsigned>(propertyId));
        return error;
    };
    if (_policy && !_policy(type->value(), propertyId, write ? PropertyUse::Write : PropertyUse::Read)) {
        return refuse(util::ErrorCode::AccessDenied, "access policy");
    }
    // PID 0 is not a property; it only selects "by index" in a description.
    if (propertyId == 0 || propertyId > kMaxPropertyId) {
        return util::ErrorCode::InvalidAddress;
    }
    const auto info = _backend->describe(index, static_cast<PropertyID>(propertyId), PropertyIndex(0));
    if (!info.has_value()) {
        return refuse(util::ErrorCode::InvalidAddress, "no such property");
    }
    if (write ? info->writeAccess != PropertyWriteAccess::Allowed : !info->readable) {
        return refuse(write ? util::ErrorCode::ReadOnly : util::ErrorCode::WriteOnly, "direction");
    }
    // 03/03/07 §3.5.7: refused when the partner's level is numerically higher
    // than the one the property's description advertises, so that a client can
    // learn in advance what it needs to authorise for. A device without keys
    // gives every partner level 0.
    if (_accessLevel && _accessLevel(source) > (write ? info->writeLevel : info->readLevel)) {
        return refuse(util::ErrorCode::AccessDenied, "access level");
    }
    return *info;
}

util::Result<size_t> PropertyGateway::read(const PropertyDescriptionInfo& property, uint16_t startIndex,
                                          uint8_t elementCount, std::span<uint8_t> out) const
{
    if (_backend == nullptr) {
        return util::ErrorCode::OperationNotReady;
    }
    return _backend->read(property.objectIndex, property.propertyId, startIndex,
                          startIndex == 0 ? uint8_t{1} : elementCount, out);
}

util::Result<void> PropertyGateway::write(const PropertyDescriptionInfo& property, uint16_t startIndex,
                                         std::span<const uint8_t> data) const
{
    if (_backend == nullptr) {
        return util::ErrorCode::OperationNotReady;
    }
    return _backend->write(property.objectIndex, property.propertyId, startIndex, data);
}

#if KNX_FEATURE_FUNCTION_PROPERTIES
util::Result<FunctionPropertyResult> PropertyGateway::invoke(const IndividualAddress& source,
                                                            const FunctionPropertyRequest& request) const
{
    if (!_function) {
        return util::ErrorCode::OperationNotSupported;
    }
    const auto type = _backend != nullptr ? _backend->objectTypeAt(request.objectIndex) : std::nullopt;
    if (request.invocation == FunctionPropertyInvocation::StateRead && type.has_value() && _policy
        && !_policy(type->value(), static_cast<uint8_t>(request.propertyId), PropertyUse::Read)) {
        return util::ErrorCode::AccessDenied;
    }
#if KNX_FEATURE_PRODUCT_INTERFACE_OBJECTS
    if (type.has_value() && type->isManufacturerSpecific()) {
        const auto allowed = authorize(source, request.objectIndex, static_cast<uint8_t>(request.propertyId),
                                       request.invocation == FunctionPropertyInvocation::Command);
        if (allowed.isError()) {
            return allowed.error();
        }
    }
#endif
    return _function(source, request);
}
#endif

} // namespace application
} // namespace knx
