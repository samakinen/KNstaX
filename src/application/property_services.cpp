// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file property_services.cpp
 * @brief Property services implementation
 */

#include "knx/application/property_services.hpp"
#include "knx/util/log.hpp"
#include "knx/util/result.hpp"

static const char* TAG = "KNX.App.PropSvc";

namespace knx {
namespace application {

void PropertyServices::setValueResponseCallback(PropertyValueResponseCallback callback) {
    _valueResponseCallback = callback;
}

void PropertyServices::setDescriptionResponseCallback(PropertyDescriptionResponseCallback callback) {
    _descriptionResponseCallback = callback;
}

util::Result<void> PropertyServices::handleValueRead(
    const IndividualAddress& source,
    const PropertyValueReadRequest& request
) {
    if (!_valueResponseCallback) {
        KNX_LOGW(TAG, "No value response callback set");
        return util::Result<void>::err(util::ErrorCode::OperationNotReady);
    }

    // KNX 03.03.07: a read of a non-existent or unreadable property is
    // answered with a PropertyValue_Response carrying NumberOfElements = 0
    // and no data — never with silence, which would make the client (ETS)
    // retry into a timeout and abort the whole download.
    const auto sendNegativeResponse = [&]() {
        PropertyValueResponse response;
        response.objectIndex = request.objectIndex;
        response.propertyId = request.propertyId;
        response.elementCount = 0;
        response.startIndex = request.startIndex;
        _valueResponseCallback(source, response);
    };

    const auto property =
        _access.authorize(source, request.objectIndex, static_cast<uint8_t>(request.propertyId), false);
    if (property.isError()) {
        sendNegativeResponse();
        return property.error();
    }

    PropertyValueResponse response;
    response.data.resize(response.data.capacity());
    const auto read =
        _access.read(property.value(), request.startIndex, request.elementCount, response.data.span());
    if (read.isError()) {
        KNX_LOGW(TAG, "Property not readable: obj=%d, prop=%d, start=%u, count=%u",
                 request.objectIndex.value(), static_cast<uint8_t>(request.propertyId),
                 static_cast<unsigned>(request.startIndex), static_cast<unsigned>(request.elementCount));
        sendNegativeResponse();
        return read.error();
    }
    // The response carries object index, property id and count/start index
    // (4 octets) besides the data, and the whole APDU may not exceed the
    // configured maximum: a value that does not fit is answered with the
    // negative response (03/03/07 §3.4.4.1, elements = 0), not built and then
    // dropped.
    if (read.value() + 4u > config::MAX_SERVICE_DATA_LENGTH) {
        KNX_LOGW(TAG, "Property value does not fit the maximum APDU: obj=%d, prop=%d, bytes=%zu",
                 request.objectIndex.value(), static_cast<uint8_t>(request.propertyId), read.value());
        sendNegativeResponse();
        return util::Result<void>::err(util::ErrorCode::BufferTooSmall);
    }

    response.data.resize(read.value());
    response.objectIndex = request.objectIndex;
    response.propertyId = request.propertyId;
    // 03/03/07 §3.4.4.1: a read with start_index = 0 asks for the current
    // number of elements and "shall respond […] with start_index = 0 and
    // nr_of_elem = 1", however many elements the client happened to request.
    response.elementCount = (request.startIndex == 0) ? uint8_t{1} : request.elementCount;
    response.startIndex = request.startIndex;
    _valueResponseCallback(source, response);
    return util::Result<void>::ok();
}

util::Result<void> PropertyServices::handleValueWrite(
    const IndividualAddress& source,
    const PropertyValueWriteRequest& request
) {
    // KNX 03.03.07: a rejected PropertyValue_Write is answered with a
    // PropertyValue_Response carrying NumberOfElements = 0 and no data —
    // never with silence, which would make the client (ETS) retry into a
    // timeout and abort the whole download.
    const auto sendNegativeResponse = [&]() {
        if (!_valueResponseCallback) {
            return;
        }
        PropertyValueResponse response;
        response.objectIndex = request.objectIndex;
        response.propertyId = request.propertyId;
        response.elementCount = 0;
        response.startIndex = request.startIndex;
        _valueResponseCallback(source, response);
    };

    // KNX 03.03.07: the response to A_PropertyValue_Write carries the CURRENT
    // value of the property after the write — not an echo of the request.
    // ETS SystemB relies on this for PID_LOAD_STATE_CONTROL: after writing a
    // load event it checks the returned load state (StartLoading must yield
    // Loading) and aborts the download with "internal device error" when the
    // echoed event byte comes back instead. Falls back to echoing the request
    // only when the property cannot be read back (write-only properties).
    const auto sendWriteConfirmation = [&](const PropertyDescriptionInfo& property) {
        if (!_valueResponseCallback) {
            return;
        }
        PropertyValueResponse response;
        response.objectIndex = request.objectIndex;
        response.propertyId = request.propertyId;
        response.elementCount = request.elementCount;
        response.startIndex = request.startIndex;
        if (property.readable) {
            response.data.resize(response.data.capacity());
            const auto read =
                _access.read(property, request.startIndex, request.elementCount, response.data.span());
            if (read.isOk()) {
                response.data.resize(read.value());
                _valueResponseCallback(source, response);
                return;
            }
        }
        // Reading back zero elements from the start of an existing fixed-size
        // property yields no data, so the confirmation carries none rather
        // than the echo.
        const bool nothingToEcho = request.elementCount == 0 && request.startIndex == 1
                                && property.maxElements != 0 && propertyDataTypeSize(property.type) != 0;
        if (nothingToEcho) {
            response.data.clear();
        } else {
            response.data = request.data;  // write-only properties
        }
        _valueResponseCallback(source, response);
    };

    const auto property =
        _access.authorize(source, request.objectIndex, static_cast<uint8_t>(request.propertyId), true);
    if (property.isError()) {
        sendNegativeResponse();
        return property.error();
    }

    const auto written = _access.write(property.value(), request.startIndex, request.data.span());
    if (written.isError()) {
        KNX_LOGW(TAG, "Property write rejected: obj=%d, prop=%d",
                 request.objectIndex.value(), static_cast<uint8_t>(request.propertyId));
        sendNegativeResponse();
        return written;
    }

    sendWriteConfirmation(property.value());

    KNX_LOGD(TAG, "Property value written: obj=%d, prop=%d, bytes=%zu",
             request.objectIndex.value(), static_cast<uint8_t>(request.propertyId), request.data.size());

    return util::Result<void>::ok();
}

util::Result<void> PropertyServices::handleDescriptionRead(
    const IndividualAddress& source,
    InterfaceObjectIndex objectIndex,
    PropertyID propertyId,
    PropertyIndex propertyIndex
) {
    if (!_descriptionResponseCallback) {
        KNX_LOGW(TAG, "No description response callback set");
        return util::Result<void>::err(util::ErrorCode::OperationNotReady);
    }

    const auto info =
        _access.describe(objectIndex, static_cast<uint8_t>(propertyId), propertyIndex.value());
    if (info.isOk()) {
        const auto& property = info.value();
        _descriptionResponseCallback(source, property.objectIndex, property.propertyId, property.propertyIndex,
                                     property.writeAccess, property.type, property.maxElements,
                                     property.readLevel, property.writeLevel);
        return util::Result<void>::ok();
    }

    // KNX 03.03.07: A_PropertyDescription_Read is ALWAYS answered. When the
    // object or property does not exist, the response echoes the requested
    // indices with max_nr_of_elem = 0 (type and access are meaningless then).
    // Staying silent would make the client retry and eventually abort, e.g.
    // ETS aborts the whole download after two unanswered description reads.
    KNX_LOGW(TAG, "Property description not found: obj=%d, prop=%d, index=%d",
             objectIndex.value(), static_cast<int>(propertyId), propertyIndex.value());
    _descriptionResponseCallback(
        source,
        objectIndex,
        propertyId,
        propertyIndex,
        PropertyWriteAccess::Denied,
        static_cast<PropertyDataType>(0),
        0u,   // maxElements = 0 → "property does not exist"
        0u,
        0u);
    return info.error() == util::ErrorCode::AccessDenied ? util::Result<void>::err(info.error())
                                                         : util::Result<void>::ok();
}

} // namespace application
} // namespace knx
