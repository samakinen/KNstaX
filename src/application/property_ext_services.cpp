// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file property_ext_services.cpp
 * @brief KNX extended property services implementation
 *
 * 03/03/07 Application Layer v02.01.01 §3.4.3.2, §3.4.5, §3.4.8.
 */

#include "knx/application/property_ext_services.hpp"
#include "knx/config.hpp"
#include "knx/util/log.hpp"

#include <array>

namespace knx {
namespace application {

namespace {
constexpr const char* TAG = "KNX.App.PropExt";

/// PropertyGateway::authorize()'s refusal in the shared Error Code Set
/// (§3.4.5.5). A write to a read-only property is E_ACCESS_READ_ONLY, not the
/// authorisation-flavoured E_ACCESS_DENIED: the two mean different things to
/// the tool.
KnxReturnCode refusalCode(util::ErrorCode error)
{
    switch (error) {
        case util::ErrorCode::AccessDenied: return KnxReturnCode::AccessDenied;
        case util::ErrorCode::ReadOnly: return KnxReturnCode::AccessReadOnly;
        case util::ErrorCode::WriteOnly: return KnxReturnCode::AccessWriteOnly;
        default: return KnxReturnCode::AddressVoid;
    }
}

#if KNX_FEATURE_FUNCTION_PROPERTIES
/// Map the classic function-property return codes onto the unified schema the
/// extended services answer in (03/03/07 §3.4.8.3 table).  The two sets are
/// different code spaces, not the same numbers at different widths.
KnxReturnCode translateFunctionPropertyReturnCode(FunctionPropertyReturnCode code)
{
    switch (code) {
        case FunctionPropertyReturnCode::Success:
            return KnxReturnCode::Success;
        case FunctionPropertyReturnCode::InvalidProperty:
            // Property absent or not PDT_FUNCTION/PDT_CONTROL.
            return KnxReturnCode::DataTypeConflict;
        case FunctionPropertyReturnCode::InvalidCommand:
            // E_DATA_VOID: "the service or the function is supported, but the
            // request data is not valid for this receiver" — which is exactly
            // what the classic InvalidCommand means.
            return KnxReturnCode::DataVoid;
        case FunctionPropertyReturnCode::AccessDenied:
            return KnxReturnCode::AccessDenied;
        default:
            break;
    }
    // PID_GO_DIAGNOSTICS answers in the unified code space already (§4.8.1
    // names E_GD_CONFIG, E_GD_GO_VOID, E_COMMAND_INVALID … as the return codes
    // of the function itself), so those values travel unchanged.
    return static_cast<KnxReturnCode>(static_cast<uint8_t>(code));
}
#endif

} // namespace

void PropertyExtServices::sendValueFailure(const IndividualAddress& destination,
                                           APCIService service,
                                           const PropertyExtValueRequest& request,
                                           KnxReturnCode returnCode)
{
    // §3.4.5.1 / §3.4.5.2: a negative answer sets nr_of_elem to zero, echoes
    // the requested start_index, and carries the error as a single octet.
    PropertyExtValueResponse response;
    response.header = request.header;
    response.elementCount = 0;
    response.startIndex = request.startIndex;
    response.returnCode = returnCode;

    if (service == APCIService::PropertyExtValueResponse) {
        (void)response.data.push_back(static_cast<uint8_t>(returnCode));
    }

    if (_valueResponseCallback) {
        _valueResponseCallback(destination, service, response);
    }
}

util::Result<void> PropertyExtServices::handleValueRead(const IndividualAddress& source,
                                                        const PropertyExtValueRequest& request)
{
    constexpr auto kService = APCIService::PropertyExtValueResponse;

    if (!request.header.fieldsInRange()) {
        sendValueFailure(source, kService, request, KnxReturnCode::AddressVoid);
        return util::Result<void>::err(util::ErrorCode::InvalidParameter);
    }

    const auto objectIndex = _access.findObject(request.header.objectType, request.header.objectInstance);
    if (!objectIndex.has_value()) {
        sendValueFailure(source, kService, request, KnxReturnCode::AddressVoid);
        return util::Result<void>::err(util::ErrorCode::InvalidAddress);
    }

    const auto property = _access.authorize(source, *objectIndex, request.header.propertyId, false);
    if (property.isError()) {
        sendValueFailure(source, kService, request, refusalCode(property.error()));
        return property.error();
    }

    // §3.4.5.1: start_index 0 asks for the *current* element count, answered
    // as a 2-octet value with nr_of_elem forced to 1 however many were
    // requested. Otherwise nr_of_elem 0 reads nothing and is not a request.
    if (request.startIndex != 0 && request.elementCount == 0) {
        sendValueFailure(source, kService, request, KnxReturnCode::DataVoid);
        return util::Result<void>::err(util::ErrorCode::InvalidParameter);
    }

    PropertyExtValueResponse response;
    std::array<uint8_t, config::MAX_APDU_LENGTH> buffer{};
    const auto read = _access.read(property.value(), request.startIndex, request.elementCount, buffer);
    if (read.isError()) {
        // The property exists, so what is missing is the addressed element
        // range: E_ADDRESS_VOID covers "index out of range".
        sendValueFailure(source, kService, request, KnxReturnCode::AddressVoid);
        return read.error();
    }
    if (!response.data.assign(std::span<const uint8_t>(buffer).first(read.value()))) {
        sendValueFailure(source, kService, request, KnxReturnCode::ExceedsMaxApduLength);
        return util::Result<void>::err(util::ErrorCode::BufferTooSmall);
    }
    response.header = request.header;
    response.startIndex = request.startIndex;
    response.elementCount = request.startIndex == 0 ? uint8_t{1} : request.elementCount;
    if (_valueResponseCallback) {
        _valueResponseCallback(source, kService, response);
    }

    KNX_LOGD(TAG, "Ext read OT=%u OI=%u PID=%u -> %zu bytes",
             request.header.objectType, request.header.objectInstance,
             request.header.propertyId, read.value());
    return util::Result<void>::ok();
}

util::Result<void> PropertyExtServices::handleValueWrite(const IndividualAddress& source,
                                                         const PropertyExtValueRequest& request,
                                                         bool confirmed)
{
    constexpr auto kService = APCIService::PropertyExtValueWriteConRes;

    // _WriteUnCon is unconfirmed: perform the write but never answer, not even
    // on failure.  Routing failures through sendValueFailure would put an
    // unexpected response on the bus.
    const auto fail = [&](KnxReturnCode code, util::ErrorCode error) {
        if (confirmed) {
            sendValueFailure(source, kService, request, code);
        }
        return util::Result<void>::err(error);
    };

    if (!request.header.fieldsInRange()) {
        return fail(KnxReturnCode::AddressVoid, util::ErrorCode::InvalidParameter);
    }

    const auto objectIndex = _access.findObject(request.header.objectType, request.header.objectInstance);
    if (!objectIndex.has_value()) {
        return fail(KnxReturnCode::AddressVoid, util::ErrorCode::InvalidAddress);
    }

    const auto property = _access.authorize(source, *objectIndex, request.header.propertyId, true);
    if (property.isError()) {
        return fail(refusalCode(property.error()), property.error());
    }

    if (request.elementCount == 0) {
        return fail(KnxReturnCode::DataVoid, util::ErrorCode::InvalidParameter);
    }

    // A write to array element 0 sets the current number of elements, so its
    // payload is two octets whatever the element size is — sizing it like an
    // element write is what made ETS's "clear this table" write
    // (nr_of_elem = 1, start_index = 0, data = 0000) come back as
    // E_LENGTH_EXCEEDS_MAX_APDU_LENGTH.
    if (request.startIndex == 0) {
        if (request.data.size() != 2u) {
            return fail(KnxReturnCode::DataVoid, util::ErrorCode::InvalidParameter);
        }
    } else {
        // A declared element count that outruns the octets actually sent is a
        // truncated APDU, not a data-content problem.
        const size_t elementSize = propertyDataTypeSize(property.value().type);
        if (elementSize != 0 && request.data.size() < elementSize * request.elementCount) {
            return fail(KnxReturnCode::ExceedsMaxApduLength, util::ErrorCode::InvalidParameter);
        }
    }

    const auto written = _access.write(property.value(), request.startIndex, request.data.span());
    if (written.isError()) {
        return fail(KnxReturnCode::DataVoid, written.error());
    }

    if (confirmed) {
        PropertyExtValueResponse response;
        response.header = request.header;
        response.elementCount = request.elementCount;
        response.startIndex = request.startIndex;
        response.returnCode = KnxReturnCode::Success;
        if (_valueResponseCallback) {
            _valueResponseCallback(source, kService, response);
        }
    }

    KNX_LOGD(TAG, "Ext write OT=%u OI=%u PID=%u (%u elems, confirmed=%d)",
             request.header.objectType, request.header.objectInstance,
             request.header.propertyId, request.elementCount, confirmed ? 1 : 0);
    return util::Result<void>::ok();
}

util::Result<void> PropertyExtServices::handleDescriptionRead(
    const IndividualAddress& source,
    const PropertyExtDescriptionRequest& request)
{
    // §3.4.3.2: "If another Property Description Type than zero is requested,
    // then the MaS shall answer with the A_PropertyExtDescription_Response-PDU
    // of the Property Description Type zero." So the type is always zero, and
    // on a problem "the fields Property Description Type, DPT, writeable, PDT,
    // max_nr_of_elem, and access […] shall be zero" — the defaults.
    PropertyExtDescriptionResponse response;
    response.header = request.header;
    response.descriptionType = 0;
    response.propertyIndex = request.propertyIndex;

    const auto respond = [&]() {
        if (_descriptionResponseCallback) {
            _descriptionResponseCallback(source, response);
        }
    };

    if (!request.header.fieldsInRange()) {
        respond();
        return util::Result<void>::err(util::ErrorCode::InvalidParameter);
    }

    const auto objectIndex = _access.findObject(request.header.objectType, request.header.objectInstance);
    if (!objectIndex.has_value()) {
        respond();
        return util::Result<void>::err(util::ErrorCode::InvalidAddress);
    }

    // §3.4.3.2: a zero Property Identifier selects by Property Index ("Property
    // Index = 0 shall mean the first Property"). The index order is the
    // interface objects' own, which is also what the classic
    // A_PropertyDescription_Read reports.
    const auto described = _access.describe(*objectIndex, request.header.propertyId, request.propertyIndex);
    if (described.isError()) {
        respond();
        return described.error();
    }
    const auto& property = described.value();

    // "The Property Index in the A_PropertyExtDescription_Response-PDU shall
    // be the correct value of the Property Index of the addressed Property."
    response.header.propertyId = static_cast<uint16_t>(property.propertyId);
    response.propertyIndex = property.propertyIndex.value();
    response.writeEnabled = property.writeAccess == PropertyWriteAccess::Allowed;
    response.propertyDataType = static_cast<uint8_t>(property.type) & 0x3Fu;
    response.maxElements = property.maxElements;
    response.readLevel = property.readLevel & 0x0Fu;
    response.writeLevel = property.writeLevel & 0x0Fu;
    // 03/05/01's Datapoint Type of the property; "If no DPT is available,
    // both DPT fields shall be set to zero."
    response.dptMain = property.dptMain;
    response.dptSub = property.dptSub;

    respond();
    return util::Result<void>::ok();
}

util::Result<void> PropertyExtServices::handleFunctionProperty(
    const IndividualAddress& source,
    const FunctionPropertyExtRequest& request,
    FunctionPropertyInvocation invocation)
{
    FunctionPropertyExtResponse response;
    response.header = request.header;

    const auto respond = [&](KnxReturnCode code) {
        response.returnCode = code;
        if (_functionResponseCallback) {
            _functionResponseCallback(source, response);
        }
    };

    if (!request.header.fieldsInRange()) {
        respond(KnxReturnCode::AddressVoid);
        return util::Result<void>::err(util::ErrorCode::InvalidParameter);
    }

    const auto objectIndex = _access.findObject(request.header.objectType, request.header.objectInstance);
    if (!objectIndex.has_value()) {
        respond(KnxReturnCode::AddressVoid);
        return util::Result<void>::err(util::ErrorCode::InvalidAddress);
    }

#if KNX_FEATURE_FUNCTION_PROPERTIES
    FunctionPropertyRequest call{};
    call.objectIndex = *objectIndex;
    call.propertyId = static_cast<PropertyID>(request.header.propertyId);
    call.invocation = invocation;
    // This encoding is the one ETS uses for Data Secure, so the Access Policy
    // has to reach this path too.
    call.security = request.security;
    if (!call.data.assign(request.data.span())) {
        respond(KnxReturnCode::ExceedsMaxApduLength);
        return util::Result<void>::err(util::ErrorCode::BufferTooSmall);
    }

    // No Property here has an identifier above 255 (PropertyGateway).
    const auto result = request.header.propertyId <= 0xFFu
                            ? _access.invoke(source, call)
                            : util::Result<FunctionPropertyResult>(util::ErrorCode::InvalidAddress);
    if (result.isError()) {
        // §3.4.8 uses E_DATA_TYPE_CONFLICT for a property that is not
        // PDT_FUNCTION / PDT_CONTROL. Said out loud, because the alternative
        // is decoding a bare "ResultCode=FE" out of an ETS trace and then
        // working out from the object type which capability ETS asked for.
        KNX_LOGW(TAG, "No function property at object type %u PID %u (from 0x%04X)",
                 static_cast<unsigned>(request.header.objectType),
                 static_cast<unsigned>(request.header.propertyId), source.raw);
        const bool denied = result.error() == util::ErrorCode::AccessDenied;
        respond(denied ? KnxReturnCode::AccessDenied : KnxReturnCode::DataTypeConflict);
        return result.error();
    }

    // The data field is whatever the function produced, for every return code.
    // §3.4.8.3's "a negative return code carries no data" is the generic rule,
    // and the function properties this device implements override it:
    // PID_ROUTETABLE_CONTROL (03/05/01 §4.4.6.6) echoes the ServiceID back with
    // an error code, and every PID_GO_DIAGNOSTICS answer of §4.8.1 repeats it.
    // Without it the client could not tell which of several outstanding
    // commands the refusal belongs to.
    if (!response.data.assign(result.value().data.span())) {
        respond(KnxReturnCode::ExceedsMaxApduLength);
        return util::Result<void>::err(util::ErrorCode::BufferTooSmall);
    }
    respond(translateFunctionPropertyReturnCode(result.value().returnCode));
    return util::Result<void>::ok();
#else
    (void)invocation;
    respond(KnxReturnCode::DataTypeConflict);
    return util::Result<void>::err(util::ErrorCode::OperationNotSupported);
#endif
}

} // namespace application
} // namespace knx
