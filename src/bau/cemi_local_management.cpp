// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file cemi_local_management.cpp
 * @brief cEMI local device management (03_06_03 §4.1.7) against the device's
 *        interface objects, for KNXnet/IP Device Management (03_08_03).
 */

#include "knx/bau/bau.hpp"
#include "knx/bau/detail/device_management.hpp"
#include "knx/bau/detail/device_model.hpp"

#include "knx/objects/interface_object_manager.hpp"
#include "knx/util/log.hpp"

#include <algorithm>

namespace knx {
namespace bau {

namespace {

const char* TAG = "KNX.CemiMgmt";

// Message codes (03_06_03 Table 1).
constexpr uint8_t kMPropReadReq = 0xFC;
constexpr uint8_t kMPropReadCon = 0xFB;
constexpr uint8_t kMPropWriteReq = 0xF6;
constexpr uint8_t kMPropWriteCon = 0xF5;
constexpr uint8_t kMFuncPropCommandReq = 0xF8;
constexpr uint8_t kMFuncPropStateReadReq = 0xF9;
constexpr uint8_t kMFuncPropCon = 0xFA;
constexpr uint8_t kMResetReq = 0xF1;

/// MC, IOT (2), OI, PID, NoE/SIx (2).
constexpr size_t kPropertyHeaderBytes = 7;
/// MC, IOT (2), OI, PID.
constexpr size_t kFunctionHeaderBytes = 5;

/// Error Code Set (03_06_03 §4.1.7.3.7.2, Table 14).
enum class CemiError : uint8_t {
    Unspecified = 0x00,
    OutOfRange = 0x01,
    ReadOnly = 0x05,
    VoidDp = 0x07,
    TypeConflict = 0x08,
    IndexRange = 0x09,
};

struct PropertyAddress {
    InterfaceObjectType objectType{};
    InterfaceObjectInstance instance{1};
    application::PropertyID propertyId{};
    uint8_t elementCount{0};
    uint16_t startIndex{0};
};

PropertyAddress decodePropertyAddress(std::span<const uint8_t> request)
{
    PropertyAddress address{};
    address.objectType = InterfaceObjectType(static_cast<uint16_t>((request[1] << 8) | request[2]));
    address.instance = InterfaceObjectInstance(request[3]);
    address.propertyId = static_cast<application::PropertyID>(request[4]);
    address.elementCount = static_cast<uint8_t>(request[5] >> 4);
    address.startIndex = static_cast<uint16_t>(((request[5] & 0x0Fu) << 8) | request[6]);
    return address;
}

/// The confirmation header: the request's header with its own message code.
size_t writeConfirmationHeader(std::span<const uint8_t> request, uint8_t messageCode, std::span<uint8_t> response,
                               size_t headerBytes)
{
    std::copy_n(request.begin(), headerBytes, response.begin());
    response[0] = messageCode;
    return headerBytes;
}

/// A negative confirmation: NoE 0, the start index as received, one error
/// octet (03_06_03 §4.1.7.3.3, §4.1.7.3.5).
size_t writeNegativeConfirmation(std::span<const uint8_t> request, uint8_t messageCode, std::span<uint8_t> response,
                                 CemiError error)
{
    writeConfirmationHeader(request, messageCode, response, kPropertyHeaderBytes);
    response[5] = static_cast<uint8_t>(response[5] & 0x0Fu);
    response[7] = static_cast<uint8_t>(error);
    return kPropertyHeaderBytes + 1u;
}

CemiError readError(util::ErrorCode code)
{
    switch (code) {
        case util::ErrorCode::NotFound:
        case util::ErrorCode::InvalidAddress:
        case util::ErrorCode::OperationNotSupported:
            return CemiError::VoidDp;
        case util::ErrorCode::InvalidParameter:
            return CemiError::IndexRange;
        default:
            return CemiError::Unspecified;
    }
}

} // namespace

util::Result<size_t> DeviceManagement::handleLocalManagement(std::span<const uint8_t> request,
                                                             std::span<uint8_t> response, bool managementUser)
{
    // Plain Device Management is anonymous: no Data Security, role
    // "unlisted" (03/08/09 §2.2.1.4.3). It gets what an unsecured request over
    // the bus from a partner that has not authorised gets, and no more. In a
    // secure session authenticated as the management user it has the Tool's
    // rights ("The management user (= User ID 01h) shall always be granted
    // full access", §2.2.1.4): only the Access Policies that admit nobody,
    // such as reading key material, still refuse it.
    const auto permitted = [this, managementUser](application::APCIService service, InterfaceObjectType objectType,
                                                  application::PropertyID propertyId, bool write,
                                                  uint8_t requiredLevel) {
        if (_stackPort == nullptr) {
            return false;
        }
        if (managementUser) {
            return _stackPort->permitsToolManagement(objectType.value(), static_cast<uint16_t>(propertyId), write);
        }
        return _stackPort->permitsAnonymousManagement(service, objectType.value(),
                                                      static_cast<uint16_t>(propertyId), write, requiredLevel);
    };

    auto* objects = _model.interfaceObjectManager();
    if (objects == nullptr) {
        return util::ErrorCode::NotInitialized;
    }
    if (request.empty()) {
        return util::ErrorCode::InvalidParameter;
    }
    // The largest confirmation is a read of the largest property value.
    if (response.size() < kPropertyHeaderBytes + 1u) {
        return util::ErrorCode::BufferTooSmall;
    }

    const uint8_t messageCode = request[0];
    switch (messageCode) {
        case kMPropReadReq: {
            if (request.size() < kPropertyHeaderBytes) {
                return util::ErrorCode::InvalidFrameSize;
            }
            const auto address = decodePropertyAddress(request);
            if (address.elementCount == 0) {
                return writeNegativeConfirmation(request, kMPropReadCon, response, CemiError::IndexRange);
            }
            objects::PropertyDescription description{};
            if (objects->describeProperty(address.objectType, address.instance, address.propertyId, 0, description)
                    .isError()) {
                return writeNegativeConfirmation(request, kMPropReadCon, response, CemiError::VoidDp);
            }
            if (!permitted(application::APCIService::PropertyValueRead, address.objectType, address.propertyId,
                           false, description.readLevel)) {
                return writeNegativeConfirmation(request, kMPropReadCon, response, CemiError::Unspecified);
            }
            application::PropertyServiceDataBuffer value{};
            const auto read = objects->readProperty(address.objectType, address.instance, address.propertyId,
                                                    address.startIndex, address.elementCount, value);
            if (read.isError()) {
                return writeNegativeConfirmation(request, kMPropReadCon, response, readError(read.error()));
            }
            if (kPropertyHeaderBytes + value.size() > response.size()) {
                return writeNegativeConfirmation(request, kMPropReadCon, response, CemiError::Unspecified);
            }
            size_t length = writeConfirmationHeader(request, kMPropReadCon, response, kPropertyHeaderBytes);
            std::copy(value.begin(), value.end(), response.begin() + static_cast<std::ptrdiff_t>(length));
            length += value.size();
            return length;
        }

        case kMPropWriteReq: {
            if (request.size() < kPropertyHeaderBytes) {
                return util::ErrorCode::InvalidFrameSize;
            }
            const auto address = decodePropertyAddress(request);
            const auto data = request.subspan(kPropertyHeaderBytes);
            // The error testing sequence of 03_06_03 §4.1.7.3.7.3.
            objects::PropertyDescription description{};
            if (objects->describeProperty(address.objectType, address.instance, address.propertyId, 0, description)
                    .isError()) {
                return writeNegativeConfirmation(request, kMPropWriteCon, response, CemiError::VoidDp);
            }
            if (address.elementCount == 0 || data.empty()) {
                return writeNegativeConfirmation(request, kMPropWriteCon, response, CemiError::IndexRange);
            }
            if (address.startIndex != 0 && description.maxElements != 0
                && static_cast<uint32_t>(address.startIndex) + address.elementCount - 1u > description.maxElements) {
                return writeNegativeConfirmation(request, kMPropWriteCon, response, CemiError::IndexRange);
            }
            // "write access to a 'read only' or a write protected Property"
            // (Table 14): both are Read Only.
            if (description.capability == objects::PropertyCapability::ReadOnly
                || !permitted(application::APCIService::PropertyValueWrite, address.objectType, address.propertyId,
                              true, description.writeLevel)) {
                return writeNegativeConfirmation(request, kMPropWriteCon, response, CemiError::ReadOnly);
            }
            const uint8_t elementSize = application::propertyDataTypeSize(description.type);
            const size_t expected = address.startIndex == 0 ? 2u
                                                            : static_cast<size_t>(elementSize) * address.elementCount;
            if (elementSize != 0 && data.size() != expected) {
                return writeNegativeConfirmation(request, kMPropWriteCon, response, CemiError::TypeConflict);
            }
            const auto written = _model.writePropertyAsManagement(address.objectType, address.instance,
                                                                  address.propertyId, address.startIndex, data);
            if (written.isError()) {
                const CemiError error = written.error() == util::ErrorCode::ReadOnly       ? CemiError::ReadOnly
                                        : written.error() == util::ErrorCode::NotFound     ? CemiError::VoidDp
                                        : written.error() == util::ErrorCode::InvalidParameter ? CemiError::OutOfRange
                                                                                              : CemiError::Unspecified;
                return writeNegativeConfirmation(request, kMPropWriteCon, response, error);
            }
            return writeConfirmationHeader(request, kMPropWriteCon, response, kPropertyHeaderBytes);
        }

        case kMFuncPropCommandReq:
        case kMFuncPropStateReadReq: {
            if (request.size() < kFunctionHeaderBytes) {
                return util::ErrorCode::InvalidFrameSize;
            }
            size_t length = writeConfirmationHeader(request, kMFuncPropCon, response, kFunctionHeaderBytes);
#if KNX_FEATURE_FUNCTION_PROPERTIES
            application::FunctionPropertyRequest call{};
            call.propertyId = static_cast<application::PropertyID>(request[4]);
            call.invocation = messageCode == kMFuncPropCommandReq ? application::FunctionPropertyInvocation::Command
                                                                  : application::FunctionPropertyInvocation::StateRead;
            if (!call.data.assign(request.subspan(kFunctionHeaderBytes))) {
                return length;  // too long for any function: no return code
            }
            const InterfaceObjectType objectType(static_cast<uint16_t>((request[1] << 8) | request[2]));
            const bool command = messageCode == kMFuncPropCommandReq;
            objects::PropertyDescription description{};
            const uint8_t requiredLevel =
                objects->describeProperty(objectType, InterfaceObjectInstance(request[3]), call.propertyId, 0,
                                          description)
                        .isOk()
                    ? (command ? description.writeLevel : description.readLevel)
                    : uint8_t{0};
            if (!permitted(command ? application::APCIService::FunctionPropertyCommand
                                   : application::APCIService::FunctionPropertyStateRead,
                           objectType, call.propertyId, command, requiredLevel)) {
                return length;  // refused: neither return code nor data
            }
            // Anonymous: no Data Security, no individual address. Instance 0 is
            // "unspecified" and means the first.
            const auto index = objects->findObject(objectType, request[3] == 0 ? uint16_t{1} : request[3]);
            if (!index.has_value()) {
                return length;
            }
            call.objectIndex = *index;
            const auto result = invokeFunctionProperty(IndividualAddress(0), call);
            if (result.isOk()) {
                const auto& value = result.value();
                if (length + 1u + value.data.size() <= response.size()) {
                    response[length++] = static_cast<uint8_t>(value.returnCode);
                    std::copy(value.data.begin(), value.data.end(),
                              response.begin() + static_cast<std::ptrdiff_t>(length));
                    length += value.data.size();
                }
            }
#endif
            // Not a function property: no return code and no data
            // (03_06_03 §4.1.7.4.5).
            return length;
        }

        case kMResetReq:
            // No confirmation; the DEVICE_CONFIGURATION_ACK is already out.
            if (!managementUser
                && (_stackPort == nullptr
                    || !_stackPort->permitsAnonymousManagement(application::APCIService::Restart, 0, 0, true,
                                                               0xFFu))) {
                KNX_LOGW(TAG, "M_Reset.req refused: Security Mode is on");
                return size_t{0};
            }
            KNX_LOGI(TAG, "Restarting on M_Reset.req");
            _model.flushPersistenceIfDirty();
            _platform.restart();
            return size_t{0};

        default:
            // cEMI Transport Layer (Device Management v2) and anything else:
            // acknowledged by the transport, otherwise ignored (03_08_03
            // §2.6.1.2).
            KNX_LOGD(TAG, "cEMI message 0x%02X ignored", static_cast<unsigned>(messageCode));
            return size_t{0};
    }
}

} // namespace bau
} // namespace knx
