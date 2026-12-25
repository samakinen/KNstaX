// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file management_server.cpp
 * @brief Management services: request decoding, service objects, response
 *        encoding.
 */

#include "knx/application/management_server.hpp"
#include "knx/config.hpp"
#include "knx/application/security_access_policy.hpp"
#include "knx/util/log.hpp"
#include <algorithm>

static const char* TAG = "KNX.App.Mgmt";

namespace knx {
namespace application {

namespace {

using ResponsePayload = util::FixedVector<uint8_t, config::MAX_SERVICE_DATA_LENGTH>;

bool appendPayloadByte(ResponsePayload& payload, uint8_t value)
{
    return payload.push_back(value);
}

bool appendPayloadBytes(ResponsePayload& payload, std::span<const uint8_t> bytes)
{
    for (uint8_t byte : bytes) {
        if (!payload.push_back(byte)) {
            return false;
        }
    }
    return true;
}

void logOversizedServiceResponse(const char* serviceName, size_t payloadSize)
{
    KNX_LOGW(TAG,
             "%s response exceeds MAX_APDU_LENGTH: %zu > %zu",
             serviceName,
             payloadSize,
             static_cast<size_t>(config::MAX_APDU_LENGTH));
}

/// A management response is sent once; when the send fails the client is left
/// to time out, which is worth a line in the log.
void warnIfResponseNotSent(APCIService service, const util::Result<void>& sent)
{
    if (sent.isError()) {
        KNX_LOGW(TAG, "Response APCI 0x%03X not sent: %s",
                 static_cast<unsigned>(service), util::errorCodeToString(sent.error()));
    }
}

} // namespace

ManagementServer::ManagementServer(ASendPipeline& send)
    : _send(send)
{
}

void ManagementServer::init() {
    // Initialize dependencies
    _deviceDescriptor = std::make_unique<DeviceDescriptor>(DeviceDescriptor::createDefault());
    _addressSpace = std::make_unique<AddressSpace>();

    // Initialize service handlers
    _deviceDescriptorService = std::make_unique<DeviceDescriptorService>(*_deviceDescriptor);
    _propertyServices = std::make_unique<PropertyServices>(_propertyGateway);
#if KNX_FEATURE_PROPERTY_EXT
    _propertyExtServices = std::make_unique<PropertyExtServices>(_propertyGateway);
#endif
    _memoryService = std::make_unique<MemoryService>(*_addressSpace);
    _authorizationService = std::make_unique<AuthorizationService>();
    _restartService = std::make_unique<RestartService>();
#if KNX_FEATURE_FUNCTION_PROPERTIES
    _functionPropertyServices = std::make_unique<FunctionPropertyServices>(_propertyGateway);
#endif
    // In every build, KNX_ENABLE_NETWORK_PARAMETER or not: it also answers
    // the serial-number services, which commission a device without its
    // programming button. Only its A_NetworkParameter_* part follows the option.
    _networkParameterService = std::make_unique<NetworkParameterService>();

    // Wire service handler response callbacks to the send pipeline
    wireServiceCallbacks();
    wireAccessPolicy();

    // Management/commissioning service responses use system priority per KNX
    // spec. They also need real retry budget: the default SendOptions{} is
    // maxAttempts=1, so a single transient "TX busy" (e.g. racing the DL-ACK
    // just sent for the incoming request) silently drops the response for
    // good instead of retrying — sendData() breaks out of its retry loop as
    // soon as attempt>=maxAttempts, before retryOnBusy/retryOnTimeout are
    // even consulted.
    _serviceResponseSendOptions = ASendPipeline::optionsForPreset(SendPolicyPreset::RetryTransientTwice);
    _serviceResponseSendOptions.priority = Priority::System;
}

void ManagementServer::connectionClosed(const IndividualAddress& partner) {
    if (_authorizationService) {
        _authorizationService->clearAuthorization(partner);
    }
}

PointToPointMode ManagementServer::responseMode() const {
    return _activeRequest != nullptr ? _activeRequest->responseMode() : PointToPointMode::Connectionless;
}

RequestSecurity ManagementServer::requestSecurity() const {
    return _activeRequest != nullptr ? _activeRequest->security : RequestSecurity{};
}

void ManagementServer::changeOwnAddress(const IndividualAddress& newAddress) {
    _send.setOwnAddress(newAddress);
    if (_individualAddressUpdateCallback) {
        _individualAddressUpdateCallback(newAddress);
    }
}

util::Result<void> ManagementServer::registerMemoryRegion(const MemoryRegion& region,
                                                          std::span<uint8_t> storage,
                                                          MemoryWriteGuard writeGuard)
{
    if (!_addressSpace || !_memoryService) {
        return util::Result<void>::err(util::ErrorCode::NotInitialized);
    }
    if (storage.size() < region.size) {
        return util::Result<void>::err(util::ErrorCode::InvalidParameter);
    }

    // The address space keeps the region together with its storage, so the
    // region A_Memory_* is validated against and the RAM it reaches cannot
    // disagree, and a region that does not fit is not half-registered.
    auto addRes = _addressSpace->addRegion(region, storage, std::move(writeGuard));
    if (addRes.isError()) {
        return addRes;
    }

    // (Re)wire the storage router. Idempotent: the callbacks look the region
    // up in the address space at call time.
    _memoryService->setReadCallback(
        [this](MemoryAddress address, uint8_t length, std::span<uint8_t> out) -> util::Result<void> {
            if (out.size() < length) {
                return util::Result<void>::err(util::ErrorCode::BufferTooSmall);
            }
            return _addressSpace->read(address, out.first(length));
        });
    _memoryService->setWriteCallback(
        [this](MemoryAddress address, std::span<const uint8_t> data) -> util::Result<void> {
            auto written = _addressSpace->write(address, data);
            if (written.isError() && written.error() == util::ErrorCode::AccessDenied) {
                const MemoryRegion* refused = _addressSpace->findRegion(address);
                KNX_LOGW(TAG, "Write into %s at 0x%04X refused in its current load state",
                         refused != nullptr && refused->name != nullptr ? refused->name : "region",
                         static_cast<unsigned>(address.raw));
            }
            return written;
        });

    return util::Result<void>::ok();
}

void ManagementServer::wireServiceCallbacks() {
    _deviceDescriptorService->setResponseCallback(
        [this](const IndividualAddress& destination, uint8_t descriptorType, std::span<const uint8_t> data) {
            ResponsePayload payload;
            if (!appendPayloadByte(payload, descriptorType) || !appendPayloadBytes(payload, data)) {
                logOversizedServiceResponse("DeviceDescriptor", 1u + data.size());
                return;
            }
            sendServiceResponse(destination, APCIService::DeviceDescriptorResponse, payload);
        });

    _memoryService->setResponseCallback(
        [this](const IndividualAddress& destination, const MemoryResponse& response) {
            ResponsePayload payload;
            if (!appendPayloadByte(payload, response.count)
                || !appendPayloadByte(payload, static_cast<uint8_t>((response.address.raw >> 8) & 0xFF))
                || !appendPayloadByte(payload, static_cast<uint8_t>(response.address.raw & 0xFF))
                || !appendPayloadBytes(payload, response.data.span())) {
                logOversizedServiceResponse("Memory", 3u + response.data.size());
                return;
            }
            sendServiceResponse(destination, APCIService::MemoryResponse, payload);
        });

#if KNX_FEATURE_MEMORY_EXT
    _memoryService->setExtendedResponseCallback(
        [this](const IndividualAddress& destination, const MemoryExtendedResponse& response) {
            // Layout differs from A_Memory_Response: return code first, then a
            // 3-octet address, then the data.  Nothing rides in the APCI.
            ResponsePayload payload;
            if (!appendPayloadByte(payload, static_cast<uint8_t>(response.returnCode))
                || !appendPayloadByte(payload, static_cast<uint8_t>((response.address.raw >> 16) & 0xFF))
                || !appendPayloadByte(payload, static_cast<uint8_t>((response.address.raw >> 8) & 0xFF))
                || !appendPayloadByte(payload, static_cast<uint8_t>(response.address.raw & 0xFF))
                || !appendPayloadBytes(payload, response.data.span())) {
                // The value does not fit the APDU. Dropping it leaves the client
                // to time out, so answer with the error KNX defines for it:
                // E_EXCEED_MAX_APDU_LENGTH, with the return code and the
                // address and no data (03/03/07 §3.5.26, the same code the
                // service itself returns when it knows the length up front).
                logOversizedServiceResponse("MemoryExtended", 4u + response.data.size());
                payload.clear();
                (void)appendPayloadByte(payload, static_cast<uint8_t>(KnxReturnCode::ExceedsMaxApduLength));
                (void)appendPayloadByte(payload, static_cast<uint8_t>((response.address.raw >> 16) & 0xFF));
                (void)appendPayloadByte(payload, static_cast<uint8_t>((response.address.raw >> 8) & 0xFF));
                (void)appendPayloadByte(payload, static_cast<uint8_t>(response.address.raw & 0xFF));
            }
            const auto service = response.kind == MemoryExtendedResponseKind::Read
                                     ? APCIService::MemoryExtendedReadResponse
                                     : APCIService::MemoryExtendedWriteResponse;
            sendServiceResponse(destination, service, payload);
        });
#endif

#if KNX_FEATURE_PROPERTY_EXT
    _propertyExtServices->setValueResponseCallback(
        [this](const IndividualAddress& destination,
               APCIService service,
               const PropertyExtValueResponse& response) {
            ResponsePayload payload;
            uint8_t header[PropertyExtHeader::kEncodedLength]{};
            response.header.encode(header);
            const bool ok =
                appendPayloadBytes(payload, header)
                && appendPayloadByte(payload, response.elementCount)
                && appendPayloadByte(payload, static_cast<uint8_t>((response.startIndex >> 8) & 0xFF))
                && appendPayloadByte(payload, static_cast<uint8_t>(response.startIndex & 0xFF))
                // A_PropertyExtValue_Response trails the payload with data (or a
                // one-octet error), whereas _WriteConRes trails it with the
                // return code.  Distinct layouts, same header.
                && (service == APCIService::PropertyExtValueResponse
                        ? appendPayloadBytes(payload, response.data.span())
                        : appendPayloadByte(payload, static_cast<uint8_t>(response.returnCode)));
            if (!ok) {
                logOversizedServiceResponse("PropertyExtValue",
                                            PropertyExtHeader::kEncodedLength + 3u + response.data.size());
                // Only a response that carries data can be too long. The
                // negative answer of §3.4.5.1 sets nr_of_elem to zero, echoes
                // start_index and carries E_EXCEED_MAX_APDU_LENGTH as the one
                // octet of data; the client would otherwise time out.
                payload.clear();
                (void)appendPayloadBytes(payload, header);
                (void)appendPayloadByte(payload, 0u);
                (void)appendPayloadByte(payload, static_cast<uint8_t>((response.startIndex >> 8) & 0xFF));
                (void)appendPayloadByte(payload, static_cast<uint8_t>(response.startIndex & 0xFF));
                (void)appendPayloadByte(payload, static_cast<uint8_t>(KnxReturnCode::ExceedsMaxApduLength));
            }
            sendServiceResponse(destination, service, payload);
        });
#endif

#if KNX_FEATURE_PROPERTY_EXT
    _propertyExtServices->setDescriptionResponseCallback(
        [this](const IndividualAddress& destination, const PropertyExtDescriptionResponse& response) {
            ResponsePayload payload;
            uint8_t header[PropertyExtHeader::kEncodedLength]{};
            response.header.encode(header);
            const bool ok =
                appendPayloadBytes(payload, header)
                && appendPayloadByte(payload, static_cast<uint8_t>(((response.descriptionType & 0x0Fu) << 4)
                                                                   | ((response.propertyIndex >> 8) & 0x0Fu)))
                && appendPayloadByte(payload, static_cast<uint8_t>(response.propertyIndex & 0xFF))
                && appendPayloadByte(payload, static_cast<uint8_t>((response.dptMain >> 8) & 0xFF))
                && appendPayloadByte(payload, static_cast<uint8_t>(response.dptMain & 0xFF))
                && appendPayloadByte(payload, static_cast<uint8_t>((response.dptSub >> 8) & 0xFF))
                && appendPayloadByte(payload, static_cast<uint8_t>(response.dptSub & 0xFF))
                // bit 7 writeable, bit 6 reserved, bits 5..0 PDT.
                && appendPayloadByte(payload, static_cast<uint8_t>((response.writeEnabled ? 0x80u : 0x00u)
                                                                   | (response.propertyDataType & 0x3Fu)))
                && appendPayloadByte(payload, static_cast<uint8_t>((response.maxElements >> 8) & 0xFF))
                && appendPayloadByte(payload, static_cast<uint8_t>(response.maxElements & 0xFF))
                && appendPayloadByte(payload, static_cast<uint8_t>(((response.readLevel & 0x0Fu) << 4)
                                                                   | (response.writeLevel & 0x0Fu)));
            if (!ok) {
                logOversizedServiceResponse("PropertyExtDescription", 15u);
                return;
            }
            sendServiceResponse(destination, APCIService::PropertyExtDescriptionResponse, payload);
        });
#endif

#if KNX_FEATURE_PROPERTY_EXT && KNX_FEATURE_FUNCTION_PROPERTIES
    _propertyExtServices->setFunctionResponseCallback(
        [this](const IndividualAddress& destination, const FunctionPropertyExtResponse& response) {
            ResponsePayload payload;
            uint8_t header[PropertyExtHeader::kEncodedLength]{};
            response.header.encode(header);
            // Here the return code precedes the data (Figure 64), the opposite
            // of the value services.
            if (!appendPayloadBytes(payload, header)
                || !appendPayloadByte(payload, static_cast<uint8_t>(response.returnCode))
                || !appendPayloadBytes(payload, response.data.span())) {
                logOversizedServiceResponse("FunctionPropertyExt",
                                            PropertyExtHeader::kEncodedLength + 1u + response.data.size());
                // Header and return code only: E_EXCEED_MAX_APDU_LENGTH
                // (03/03/07 §3.4.8.3) tells the client why there is no data.
                payload.clear();
                (void)appendPayloadBytes(payload, header);
                (void)appendPayloadByte(payload, static_cast<uint8_t>(KnxReturnCode::ExceedsMaxApduLength));
            }
            sendServiceResponse(destination, APCIService::FunctionPropertyExtStateResponse, payload);
        });
#endif

#if KNX_FEATURE_FUNCTION_PROPERTIES
    _functionPropertyServices->setResponseCallback(
        [this](const IndividualAddress& destination,
               InterfaceObjectIndex objectIndex,
               PropertyID propertyId,
               bool hasReturnCode,
               FunctionPropertyReturnCode returnCode,
               std::span<const uint8_t> data) {
            ResponsePayload payload;
            // 03/03/07 §3.4.5.3: the "not a function property" answer carries
            // object_index and property_id only — no return code, no data.
            if (!appendPayloadByte(payload, static_cast<uint8_t>(objectIndex.value()))
                || !appendPayloadByte(payload, static_cast<uint8_t>(propertyId))) {
                logOversizedServiceResponse("FunctionProperty", 2u);
                return;
            }
            if (hasReturnCode) {
                if (!appendPayloadByte(payload, static_cast<uint8_t>(returnCode))
                    || !appendPayloadBytes(payload, data)) {
                    logOversizedServiceResponse("FunctionProperty", 3u + data.size());
                    // The result does not fit: say so with E_ERROR and no data
                    // rather than leave the client waiting (03/03/07 §3.4.5.3).
                    payload.clear();
                    (void)appendPayloadByte(payload, static_cast<uint8_t>(objectIndex.value()));
                    (void)appendPayloadByte(payload, static_cast<uint8_t>(propertyId));
                    (void)appendPayloadByte(payload, static_cast<uint8_t>(FunctionPropertyReturnCode::Error));
                }
            }
            sendServiceResponse(destination, APCIService::FunctionPropertyStateResponse, payload);
        });
#endif

    _networkParameterService->setSerialNumberResponseCallback(
        [this](const KnxSerialNumber& serialNumber, uint16_t domainAddress) {
            // Answered on the broadcast address: the requester reached us
            // without knowing our individual address, so it cannot be replied
            // to point-to-point.
            ResponsePayload payload;
            if (!appendPayloadBytes(payload, serialNumber)
                || !appendPayloadByte(payload, static_cast<uint8_t>((domainAddress >> 8) & 0xFF))
                || !appendPayloadByte(payload, static_cast<uint8_t>(domainAddress & 0xFF))
                || !appendPayloadByte(payload, 0u)
                || !appendPayloadByte(payload, 0u)) {
                logOversizedServiceResponse("SerialNumberResponse", serialNumber.size() + 4u);
                return;
            }
            broadcastServiceResponse(APCIService::IndividualAddressSerialNumberResponse, payload);
        });

    _networkParameterService->setDomainAddressResponseCallback(
        [this](const KnxSerialNumber& serialNumber, std::span<const uint8_t> domainAddress) {
            // Figures 27/28/31: serial_number then the domain address at its
            // medium's width, and no reserved tail — unlike the individual
            // address response, which pads to a fixed length.
            ResponsePayload payload;
            if (!appendPayloadBytes(payload, serialNumber)
                || !appendPayloadBytes(payload, domainAddress)) {
                logOversizedServiceResponse("DomainAddressSerialNumberResponse",
                                            serialNumber.size() + domainAddress.size());
                return;
            }
            broadcastServiceResponse(APCIService::DomainAddressSerialNumberResponse, payload);
        });

#if KNX_FEATURE_NETWORK_PARAMETER
    _networkParameterService->setNetworkParameterResponseCallback(
        [this](InterfaceObjectType objectType,
               PropertyID propertyId,
               std::span<const uint8_t> value) {
            ResponsePayload payload;
            if (!appendPayloadByte(payload, static_cast<uint8_t>((objectType.value() >> 8) & 0xFF))
                || !appendPayloadByte(payload, static_cast<uint8_t>(objectType.value() & 0xFF))
                || !appendPayloadByte(payload, static_cast<uint8_t>(propertyId))
                || !appendPayloadBytes(payload, value)) {
                logOversizedServiceResponse("NetworkParameterResponse", 3u + value.size());
                return;
            }
            broadcastServiceResponse(APCIService::NetworkParameterResponse, payload);
        });

#endif
    _networkParameterService->setAddressWriteCallback(
        [this](const IndividualAddress& newAddress) -> util::Result<void> {
            // Same effect as A_IndividualAddress_Write, but reached without
            // programming mode because the serial number already identified us.
            changeOwnAddress(newAddress);
            return util::Result<void>::ok();
        });

    _authorizationService->setResponseCallback(
        [this](const IndividualAddress& destination, AccessLevel level) {
            ResponsePayload payload;
            if (!appendPayloadByte(payload, level)) {
                logOversizedServiceResponse("Authorize", 1u);
                return;
            }
            sendServiceResponse(destination, APCIService::AuthorizeResponse, payload);
        });

    _propertyServices->setValueResponseCallback(
        [this](const IndividualAddress& destination, const PropertyValueResponse& response) {
            ResponsePayload payload;
            if (!appendPayloadByte(payload, response.objectIndex.value())
                || !appendPayloadByte(payload, static_cast<uint8_t>(response.propertyId))
                || !appendPayloadByte(payload,
                                      static_cast<uint8_t>(((response.elementCount & 0x0F) << 4)
                                                           | ((response.startIndex >> 8) & 0x0F)))
                || !appendPayloadByte(payload, static_cast<uint8_t>(response.startIndex & 0xFF))
                || !appendPayloadBytes(payload, response.data.span())) {
                logOversizedServiceResponse("PropertyValue", 4u + response.data.size());
                return;
            }
            sendServiceResponse(destination, APCIService::PropertyValueResponse, payload);
        });

    _propertyServices->setDescriptionResponseCallback(
        [this](const IndividualAddress& destination,
               InterfaceObjectIndex objectIndex,
               PropertyID propertyId,
               PropertyIndex propertyIndex,
               PropertyWriteAccess writeAccess,
               PropertyDataType type,
               uint16_t maxElements,
               uint8_t readLevel,
               uint8_t writeLevel) {
            // The classic PDU has 4 reserved bits and a 12-bit max_nr_of_elem
            // (03/03/07 §3.4.3.1), where the extended one has 16 bits. A larger
            // capacity is reported as the largest the field can carry, not
            // truncated into the reserved bits or wrapped to "does not exist".
            const uint16_t encodedMax = maxElements > 0x0FFFu ? uint16_t{0x0FFFu} : maxElements;
            ResponsePayload payload;
            if (!appendPayloadByte(payload, objectIndex.value())
                || !appendPayloadByte(payload, static_cast<uint8_t>(propertyId))
                || !appendPayloadByte(payload, propertyIndex.value())
                || !appendPayloadByte(payload,
                                      static_cast<uint8_t>(static_cast<uint8_t>(type)
                                                           | (isWriteAllowed(writeAccess) ? 0x80 : 0x00)))
                || !appendPayloadByte(payload, static_cast<uint8_t>((encodedMax >> 8) & 0x0F))
                || !appendPayloadByte(payload, static_cast<uint8_t>(encodedMax & 0xFF))
                || !appendPayloadByte(payload, static_cast<uint8_t>((readLevel << 4) | (writeLevel & 0x0F)))) {
                logOversizedServiceResponse("PropertyDescription", 7u);
                return;
            }
            sendServiceResponse(destination, APCIService::PropertyDescriptionResponse, payload);
        });
}

void ManagementServer::wireAccessPolicy() {
    // The property services know what is being addressed; this layer knows how
    // the request arrived. Neither can decide alone, so the check is installed
    // from here and evaluated inside them, next to the negative responses the
    // spec prescribes for a refusal.
    _propertyGateway.setPolicy([this](uint16_t objectType, uint16_t propertyId, PropertyUse use) {
        // A description carries no value: with Security Mode off, the
        // enumeration ETS discovers an object with stays complete.
        if (use == PropertyUse::Enumerate && !securityModeEnabled()) {
            return true;
        }
        const bool permitted = isPropertyAccessPermitted(objectType, propertyId, use == PropertyUse::Write,
                                                         requestSecurity());
        _accessRefused = _accessRefused || !permitted;
        return permitted;
    });

    // A_Authorize levels (03/03/07 §3.5.7). The authorisation service holds
    // the current level of each partner; the services compare it with what
    // the addressed Resource requires. With no key on any level every partner
    // is at level 0, so a device nobody has keyed is not gated at all.
    _propertyGateway.setAccessLevelQuery([this](const IndividualAddress& source) {
        return _authorizationService->currentAccessLevel(source);
    });
    _memoryService->setWritePermission([this](const IndividualAddress& source) {
        return _authorizationService->currentAccessLevel(source) <= _memoryWriteAccessLevel;
    });
}

util::Result<void> ManagementServer::sendResponse(IndividualAddress destination,
                                                  APCIService service,
                                                  std::span<const uint8_t> data) {
    return _send.sendData(GroupAddress(destination.raw), service, data, AddressType::Individual,
                          _serviceResponseSendOptions, responseMode());
}

void ManagementServer::sendServiceResponse(IndividualAddress destination,
                                           APCIService service,
                                           std::span<const uint8_t> data) {
    warnIfResponseNotSent(service, sendResponse(destination, service, data));
}

util::Result<void> ManagementServer::sendBroadcast(APCIService service, std::span<const uint8_t> data) {
    return _send.sendData(GroupAddress(0), service, data, AddressType::Group, _serviceResponseSendOptions);
}

void ManagementServer::broadcastServiceResponse(APCIService service, std::span<const uint8_t> data) {
    warnIfResponseNotSent(service, sendBroadcast(service, data));
}

#if KNX_FEATURE_FUNCTION_PROPERTIES
void ManagementServer::handleFunctionProperty(const ADataFrame& frame) {
    // object_index + property_id, then the function's input data.
    if (frame.data.size() < FunctionPropertyServices::kRequestHeaderBytes) {
        return;
    }

    FunctionPropertyRequest request{};
    request.objectIndex = InterfaceObjectIndex(frame.data[0]);
    request.propertyId = static_cast<PropertyID>(frame.data[1]);
    request.invocation = (frame.service == APCIService::FunctionPropertyCommand)
                             ? FunctionPropertyInvocation::Command
                             : FunctionPropertyInvocation::StateRead;
    request.security = frame.security;

    const auto payload =
        std::span<const uint8_t>(frame.data).subspan(FunctionPropertyServices::kRequestHeaderBytes);
    if (payload.size() > kMaxFunctionPropertyDataBytes) {
        KNX_LOGW(TAG, "Function property input of %zu bytes exceeds capacity", payload.size());
        return;
    }
    (void)request.data.assign(payload);

    (void)_functionPropertyServices->handleRequest(frame.source, request);
}
#endif

void ManagementServer::handleIndividualAddressSerialNumberRead(const ADataFrame& frame) {
    if (frame.data.size() < kKnxSerialNumberBytes) {
        return;
    }
    KnxSerialNumber serial{};
    std::copy_n(frame.data.begin(), kKnxSerialNumberBytes, serial.begin());
    (void)_networkParameterService->handleSerialNumberRead(serial);
}

void ManagementServer::handleIndividualAddressSerialNumberWrite(const ADataFrame& frame) {
    // serial(6) + new address(2); the 4 reserved octets are optional on the wire.
    if (frame.data.size() < kKnxSerialNumberBytes + 2u) {
        return;
    }
    IndividualAddressSerialNumberWrite request{};
    std::copy_n(frame.data.begin(), kKnxSerialNumberBytes, request.serialNumber.begin());
    request.newAddress = IndividualAddress(static_cast<uint16_t>(
        (static_cast<uint16_t>(frame.data[kKnxSerialNumberBytes]) << 8)
        | frame.data[kKnxSerialNumberBytes + 1u]));
    (void)_networkParameterService->handleSerialNumberWrite(request);
}

void ManagementServer::handleDomainAddressSerialNumberRead(const ADataFrame& frame) {
    // 03/03/07 Figure 26: serial_number(6), nothing else.
    if (frame.data.size() < kKnxSerialNumberBytes) {
        return;
    }
    KnxSerialNumber serial{};
    std::copy_n(frame.data.begin(), kKnxSerialNumberBytes, serial.begin());
    (void)_networkParameterService->handleDomainAddressSerialNumberRead(serial);
}

void ManagementServer::handleDomainAddressSerialNumberWrite(const ADataFrame& frame) {
    // Figures 29/30/31: serial_number(6) then the domain address, whose width
    // is the medium's — 2 octets on PL110, 6 on RF, 4 on plain KNX IP. The
    // service checks the width against its own, because only it knows which
    // medium this device is.
    if (frame.data.size() <= kKnxSerialNumberBytes) {
        return;
    }
    KnxSerialNumber serial{};
    std::copy_n(frame.data.begin(), kKnxSerialNumberBytes, serial.begin());
    const auto domainAddress =
        std::span<const uint8_t>(frame.data).subspan(kKnxSerialNumberBytes);
    (void)_networkParameterService->handleDomainAddressSerialNumberWrite(serial, domainAddress);
}

#if KNX_FEATURE_NETWORK_PARAMETER
namespace {

/// Shared decoder for the two network-parameter request services.
bool decodeNetworkParameterPayload(const ADataFrame& frame, NetworkParameterRequest& request)
{
    constexpr size_t kHeaderBytes = 3u;  // objectType(2) + propertyId(1)
    if (frame.data.size() < kHeaderBytes) {
        return false;
    }
    request.objectType = InterfaceObjectType(static_cast<uint16_t>(
        (static_cast<uint16_t>(frame.data[0]) << 8) | frame.data[1]));
    request.propertyId = static_cast<PropertyID>(frame.data[2]);

    const auto value = std::span<const uint8_t>(frame.data).subspan(kHeaderBytes);
    if (value.size() > kMaxNetworkParameterValueBytes) {
        return false;
    }
    return static_cast<bool>(request.value.assign(value));
}

}  // namespace

void ManagementServer::handleNetworkParameterRead(const ADataFrame& frame) {
    NetworkParameterRequest request{};
    if (!decodeNetworkParameterPayload(frame, request)) {
        return;
    }
    (void)_networkParameterService->handleNetworkParameterRead(request);
}

void ManagementServer::handleNetworkParameterWrite(const ADataFrame& frame) {
    NetworkParameterRequest request{};
    if (!decodeNetworkParameterPayload(frame, request)) {
        return;
    }
    (void)_networkParameterService->handleNetworkParameterWrite(request);
}
#endif

void ManagementServer::handleDeviceDescriptorRead(const ADataFrame& frame) {
    if (frame.data.size() < 1) {
        return;
    }
    uint8_t descriptorType = frame.data[0];
    (void)_deviceDescriptorService->handleReadRequest(frame.source, descriptorType);
}

void ManagementServer::handlePropertyValueRead(const ADataFrame& frame) {
    if (frame.data.size() < 4) {
        return;
    }
    PropertyValueReadRequest request;
    request.objectIndex = InterfaceObjectIndex(frame.data[0]);
    request.propertyId = static_cast<PropertyID>(frame.data[1]);
    request.elementCount = (frame.data[2] >> 4) & 0x0F;
    request.startIndex = static_cast<uint16_t>((static_cast<uint16_t>(frame.data[2] & 0x0F) << 8) | frame.data[3]);
    (void)_propertyServices->handleValueRead(frame.source, request);
}

void ManagementServer::handlePropertyValueWrite(const ADataFrame& frame) {
    if (frame.data.size() < 4) {
        return;
    }
    PropertyValueWriteRequest request;
    request.objectIndex = InterfaceObjectIndex(frame.data[0]);
    request.propertyId = static_cast<PropertyID>(frame.data[1]);
    request.elementCount = (frame.data[2] >> 4) & 0x0F;
    request.startIndex = static_cast<uint16_t>((static_cast<uint16_t>(frame.data[2] & 0x0F) << 8) | frame.data[3]);
    if (frame.data.size() > 4) {
        (void)request.data.assign(std::span<const uint8_t>(frame.data).subspan(4));
    }
    (void)_propertyServices->handleValueWrite(frame.source, request);
}

void ManagementServer::handlePropertyDescriptionRead(const ADataFrame& frame) {
    if (frame.data.size() < 3) {
        return;
    }
    InterfaceObjectIndex objectIndex(frame.data[0]);
    PropertyID propertyId = static_cast<PropertyID>(frame.data[1]);
    PropertyIndex propertyIndex(frame.data[2]);
    (void)_propertyServices->handleDescriptionRead(frame.source, objectIndex, propertyId, propertyIndex);
}

void ManagementServer::handleMemoryRead(const ADataFrame& frame) {
    if (frame.data.size() < 3) {
        return;
    }
    uint8_t count = frame.data[0];
    MemoryAddress address(static_cast<uint16_t>((static_cast<uint16_t>(frame.data[1]) << 8) | frame.data[2]));
    (void)_memoryService->handleReadRequest(frame.source, count, address);
}

void ManagementServer::handleMemoryWrite(const ADataFrame& frame) {
    if (frame.data.size() < 3) {
        return;
    }
    uint8_t count = frame.data[0];
    MemoryAddress address(static_cast<uint16_t>((static_cast<uint16_t>(frame.data[1]) << 8) | frame.data[2]));
    const auto writeData = std::span<const uint8_t>(frame.data.data() + 3, frame.data.size() - 3);
    (void)_memoryService->handleWriteRequest(frame.source, count, address, writeData);
}

#if KNX_FEATURE_MEMORY_EXT
void ManagementServer::handleMemoryExtendedRead(const ADataFrame& frame) {
    // count(1) + address(3); no data6 — the whole request is in the payload.
    if (frame.data.size() < 4) {
        return;
    }
    const uint8_t count = frame.data[0];
    const ExtendedMemoryAddress address(
        (static_cast<uint32_t>(frame.data[1]) << 16)
        | (static_cast<uint32_t>(frame.data[2]) << 8)
        | static_cast<uint32_t>(frame.data[3]));
    (void)_memoryService->handleExtendedReadRequest(frame.source, count, address);
}

void ManagementServer::handleMemoryExtendedWrite(const ADataFrame& frame) {
    if (frame.data.size() < 4) {
        return;
    }
    const uint8_t count = frame.data[0];
    const ExtendedMemoryAddress address(
        (static_cast<uint32_t>(frame.data[1]) << 16)
        | (static_cast<uint32_t>(frame.data[2]) << 8)
        | static_cast<uint32_t>(frame.data[3]));
    const auto writeData = std::span<const uint8_t>(frame.data.data() + 4, frame.data.size() - 4);
    (void)_memoryService->handleExtendedWriteRequest(frame.source, count, address, writeData);
}

#endif
#if KNX_FEATURE_PROPERTY_EXT
namespace {
/// Decode the 5-octet addressing header shared by every extended property
/// service, plus a bounds check so a truncated APDU cannot index past the end.
bool decodePropertyExtHeader(const ADataFrame& frame, size_t minimumLength, PropertyExtHeader& header)
{
    if (frame.data.size() < minimumLength) {
        return false;
    }
    header = PropertyExtHeader::decode(frame.data.span());
    return true;
}
} // namespace

void ManagementServer::handlePropertyExtValueRead(const ADataFrame& frame) {
    // header(5) + nr_of_elem(1) + start_index(2)
    PropertyExtValueRequest request;
    if (!decodePropertyExtHeader(frame, 8, request.header)) {
        return;
    }
    request.elementCount = frame.data[5];
    request.startIndex = static_cast<uint16_t>((static_cast<uint16_t>(frame.data[6]) << 8) | frame.data[7]);
    (void)_propertyExtServices->handleValueRead(frame.source, request);
}

void ManagementServer::handlePropertyExtValueWrite(const ADataFrame& frame, bool confirmed) {
    PropertyExtValueRequest request;
    if (!decodePropertyExtHeader(frame, 8, request.header)) {
        return;
    }
    request.elementCount = frame.data[5];
    request.startIndex = static_cast<uint16_t>((static_cast<uint16_t>(frame.data[6]) << 8) | frame.data[7]);
    for (size_t i = 8; i < frame.data.size(); ++i) {
        (void)request.data.push_back(frame.data[i]);
    }
    (void)_propertyExtServices->handleValueWrite(frame.source, request, confirmed);
}

void ManagementServer::handlePropertyExtDescriptionRead(const ADataFrame& frame) {
    // header(5) + description_type/property_index high nibble(1) + index low(1)
    PropertyExtDescriptionRequest request;
    if (!decodePropertyExtHeader(frame, 7, request.header)) {
        return;
    }
    request.descriptionType = static_cast<uint8_t>((frame.data[5] >> 4) & 0x0Fu);
    request.propertyIndex =
        static_cast<uint16_t>((static_cast<uint16_t>(frame.data[5] & 0x0Fu) << 8) | frame.data[6]);
    (void)_propertyExtServices->handleDescriptionRead(frame.source, request);
}

#endif
#if KNX_FEATURE_PROPERTY_EXT && KNX_FEATURE_FUNCTION_PROPERTIES
void ManagementServer::handleFunctionPropertyExt(const ADataFrame& frame,
                                                 FunctionPropertyInvocation invocation) {
    FunctionPropertyExtRequest request;
    if (!decodePropertyExtHeader(frame, PropertyExtHeader::kEncodedLength, request.header)) {
        return;
    }
    for (size_t i = PropertyExtHeader::kEncodedLength; i < frame.data.size(); ++i) {
        (void)request.data.push_back(frame.data[i]);
    }
    request.security = frame.security;
    (void)_propertyExtServices->handleFunctionProperty(frame.source, request, invocation);
}
#endif

void ManagementServer::handleAuthorizeRequest(const ADataFrame& frame) {
    // 03/03/07 §3.5.7 Figure 86: one reserved octet ("must be 0"), then the
    // four-octet key. A four-octet body without the reserved octet is still
    // read as the bare key, as this layer always did, so a tool that sends
    // that form keeps getting the same answer.
    AuthorizationKey key;
    if (frame.data.size() >= 5) {
        std::copy(frame.data.begin() + 1, frame.data.begin() + 5, key.begin());
    } else if (frame.data.size() == 4) {
        std::copy(frame.data.begin(), frame.data.begin() + 4, key.begin());
    } else {
        return;
    }
    _authorizationService->handleRequest(frame.source, key);
}

void ManagementServer::handleKeyWrite(const ADataFrame& frame) {
    // 03/03/07 §3.5.8 Figure 89: the level, then the four-octet key.
    if (frame.data.size() < 5) {
        return;
    }
    AuthorizationKey key{};
    std::copy(frame.data.begin() + 1, frame.data.begin() + 5, key.begin());
    const AccessLevel answered = _authorizationService->handleKeyWrite(frame.source, frame.data[0], key);

    // Figure 90: A_Key_Response carries one octet, the level set, or FFh.
    ResponsePayload payload;
    if (!appendPayloadByte(payload, answered)) {
        logOversizedServiceResponse("Key", 1u);
        return;
    }
    sendServiceResponse(frame.source, APCIService::KeyResponse, payload);
}

util::Result<void> ManagementServer::applyMasterReset(EraseCode eraseCode, AccessLevel requesterLevel) {
    if (eraseCode == EraseCode::FactoryReset || eraseCode == EraseCode::FactoryResetWithoutIndividualAddress) {
        _authorizationService->resetKeysFrom(requesterLevel);
    }
    return _masterResetHook ? _masterResetHook(eraseCode) : util::Result<void>::ok();
}

util::Result<void> ManagementServer::localMasterReset(EraseCode eraseCode) {
    // ConfirmedRestart (01h) resets nothing; only 02h..07h are Master Resets.
    if (eraseCode == EraseCode::ConfirmedRestart || !_restartService
        || !_restartService->isEraseCodeSupported(static_cast<uint8_t>(eraseCode))) {
        return util::ErrorCode::InvalidParameter;
    }
    return applyMasterReset(eraseCode, AuthorizationService::kMaximumAccessLevel);
}

void ManagementServer::setHooks(Hooks hooks) {
    _masterResetHook = std::move(hooks.masterReset);
    if (_restartService) {
        // 03/05/02 §3.7.1.2.3.2.3: Erase Codes 02h and 07h "set the
        // Authorisation Keys of the access level to which the requesting MaC
        // is authorised and higher level (higher numerical value) to their
        // default settings"; the other codes leave them alone. The keys are
        // this server's, so they are reset here before the owner of the other
        // Resources does its part.
        _restartService->setMasterResetCallback([this](EraseCode eraseCode) -> util::Result<void> {
            return applyMasterReset(eraseCode, _masterResetRequesterLevel);
        });
    }
    if (_memoryService) {
        _memoryService->setVerifyModeProvider(std::move(hooks.verifyMode));
    }
    _authorizationService->setKeyTableChangedCallback(std::move(hooks.authorizationKeysChanged));
}

/// APCI data of an A_Restart request for a Master Reset: restart_type = 1, and
/// neither the response bit nor a reserved one (03/03/07 §3.4.2.2).
static constexpr uint8_t kRestartMasterReset = 0x01u;

void ManagementServer::handleRestart(const ADataFrame& frame) {
    // 03/03/07 §3.4.2.2: restart_type is bit 0 of the APCI data field, NOT the
    // first payload octet.  A basic restart carries no payload at all, so the
    // old "data[0] is the type" reading ignored every basic restart outright and
    // mistook a master reset's erase code for its type.
    //
    // Bit 5 distinguishes the response (0x3A1) from a request within the same
    // service group; a device must not act on somebody else's response.
    constexpr uint8_t kRestartResponseBit = 0x20u;
    if ((frame.apciData & kRestartResponseBit) != 0u) {
        return;
    }

    // Bits 4..1 of octet 7 are reserved. "The Management Server (device) shall
    // check these fields to be 0; if these fields differ from 0 then it shall
    // ignore the service totally. (No negative response shall be sent.)"
    constexpr uint8_t kRestartReservedBits = 0x1Eu;
    if ((frame.apciData & kRestartReservedBits) != 0u) {
        KNX_LOGW(TAG, "A_Restart from 0x%04X with reserved bits 0x%02X set — ignored",
                 frame.source.raw, static_cast<unsigned>(frame.apciData & kRestartReservedBits));
        return;
    }

    const bool masterReset = (frame.apciData & 0x01u) != 0u;

    if (masterReset && frame.data.size() < 2) {
        // Erase code + channel number are mandatory for a master reset.
        KNX_LOGW(TAG, "Master reset from 0x%04X without erase code/channel — ignored",
                 frame.source.raw);
        return;
    }

    if (!masterReset) {
        // A Basic Restart is not confirmed (§3.4.2.2).
        if (_restartService->handleRequest(frame.source, RestartType::Basic).isOk()) {
            _restartService->executePendingRestart();
        }
        return;
    }

    const uint8_t eraseCode = frame.data[0];
    const uint8_t channel = frame.data[1];
    // Taken now: the reset runs later, and by then the connection — and the
    // level that came with it — may be gone.
    _masterResetRequesterLevel = _authorizationService->currentAccessLevel(frame.source);
    const RestartErrorCode errorCode =
        _restartService->handleMasterResetRequest(frame.source, eraseCode, channel);
    const bool accepted = (errorCode == RestartErrorCode::NoError);

    {
        // A master reset MUST be answered before the device goes down
        // (§3.4.2.2), otherwise the management client only sees a timeout —
        // ETS reports exactly "The device does not respond".
        //
        // Process time is a 2-octet second count (DPT_TimePeriodSec); 03/05/02
        // §3.7.1.2.2 allows leaving it at 0 when the restart takes under 5 s,
        // and requires 0 when the confirmation is negative.
        //
        // 0 is only honest for a device that restarts nothing but its own
        // firmware. One that has to bring a network link back up first is not
        // reachable for seconds after the reset, and a client told "under 5 s"
        // spends its whole retry budget on a device that is still booting —
        // ETS then reports the download as failed. config::RESTART_PROCESS_TIME_S
        // is where a product says how long it really needs.
        const uint16_t processTime =
            accepted ? config::RESTART_PROCESS_TIME_S : static_cast<uint16_t>(0u);
        ResponsePayload payload;
        if (appendPayloadByte(payload, static_cast<uint8_t>(errorCode))
            && appendPayloadByte(payload, static_cast<uint8_t>(processTime >> 8))
            && appendPayloadByte(payload, static_cast<uint8_t>(processTime & 0xFFu))) {
            const auto sendResult = sendResponse(frame.source, APCIService::RestartResponse, payload);
            KNX_LOGD(TAG,
                     "Master reset from 0x%04X (erase=0x%02X channel=%u) -> response err=0x%02X (%s)",
                     frame.source.raw, eraseCode, channel, static_cast<unsigned>(errorCode),
                     sendResult.isOk() ? "ok" : util::errorCodeToString(sendResult.error()));
        } else {
            logOversizedServiceResponse("RestartResponse", 3u);
        }
    }

    if (accepted) {
        _restartService->executePendingRestart();
    }
}

void ManagementServer::handleAdcRead(const ADataFrame& frame) {
    // 03/03/07 §3.5.2 Figure 72: channel_nr is the APCI's 6-bit data field and
    // read_count the octet after it. The answer (Figure 73) mirrors both and
    // appends the 2-octet sum.
    // The receive path prepends the APCI data field to the payload for every
    // service that encodes an octet there, so data[0] is the channel echo and
    // data[1] the read count.
    const uint8_t channel = frame.apciData & 0x3Fu;
    const uint8_t readCount = frame.data.size() >= 2u ? frame.data[1] : uint8_t{0};

    // "If the remote application process has a problem, e.g., overflow when
    // computing the summation, or wrong channel number, then the read_count of
    // the A_ADC_Response-PDU shall be zero." A device with no AD converter is
    // permanently in that case — but it still has to say so. Staying silent
    // costs the client its full connection timeout (observed: ETS spending
    // 10 s on this one request mid-commissioning).
    std::optional<uint16_t> sum;
    if (_adcReadProvider && readCount != 0u) {
        sum = _adcReadProvider(channel, readCount);
    }

    ResponsePayload payload;
    if (!appendPayloadByte(payload, channel)
        || !appendPayloadByte(payload, sum.has_value() ? readCount : uint8_t{0})
        || !appendPayloadByte(payload, static_cast<uint8_t>((sum.value_or(0) >> 8) & 0xFFu))
        || !appendPayloadByte(payload, static_cast<uint8_t>(sum.value_or(0) & 0xFFu))) {
        logOversizedServiceResponse("ADCResponse", 4u);
        return;
    }

    const auto sendResult = sendResponse(frame.source, APCIService::ADCResponse, payload);
    KNX_LOGD(TAG,
             "ADCRead from 0x%04X (channel=%u count=%u) -> sum=%u%s (%s)",
             frame.source.raw, channel, readCount,
             static_cast<unsigned>(sum.value_or(0)),
             sum.has_value() ? "" : " [channel not available]",
             sendResult.isOk() ? "ok" : util::errorCodeToString(sendResult.error()));
}

void ManagementServer::handleIndividualAddressRead(const ADataFrame& frame) {
    if (!_programmingModeEnabled) {
        return;
    }

    const uint16_t responseAddress = _send.ownAddress().raw;
    const uint8_t responsePayload[] = {
        static_cast<uint8_t>((responseAddress >> 8) & 0xFF),
        static_cast<uint8_t>(responseAddress & 0xFF)
    };
    const auto sendResult = sendBroadcast(
        APCIService::IndividualAddressResponse,
        std::span<const uint8_t>(responsePayload, sizeof(responsePayload)));
    KNX_LOGD(TAG,
             "IndividualAddressRead from 0x%04X -> responding 0x%04X (%s)",
             frame.source.raw,
             responseAddress,
             sendResult.isOk() ? "ok" : util::errorCodeToString(sendResult.error()));
}

void ManagementServer::handleSystemNetworkParameterRead(const ADataFrame& frame) {
    // 03/03/07 §3.3.8 Figure 31: object_type(2) + PID(12 bits) + reserved(4)
    // + test_info(n).
    constexpr size_t kParameterTypeBytes = 4u;
    if (frame.data.size() < kParameterTypeBytes) {
        return;
    }

    const uint16_t objectType = static_cast<uint16_t>(
        (static_cast<uint16_t>(frame.data[0]) << 8) | frame.data[1]);
    const uint16_t propertyId = static_cast<uint16_t>(
        (static_cast<uint16_t>(frame.data[2]) << 4) | ((frame.data[3] >> 4) & 0x0Fu));
    const auto testInfo = std::span<const uint8_t>(frame.data).subspan(kParameterTypeBytes);

    // 03/05/02 §2.17.1.4 NM_Read_SerialNumber_By_ProgrammingMode: Device Object,
    // PID_SERIAL_NUMBER, single operand octet 01h.  This is how ETS scans for
    // devices in programming mode.
    constexpr uint16_t kDeviceObjectType = 0u;
    constexpr uint16_t kPidSerialNumber = 11u;
    constexpr uint8_t kProgrammingModeOperand = 0x01u;

    const bool isProgrammingModeScan =
        objectType == kDeviceObjectType
        && propertyId == kPidSerialNumber
        && testInfo.size() == 1u
        && testInfo[0] == kProgrammingModeOperand;

    if (!isProgrammingModeScan) {
        // 03/05/02 §2.17.1: an unsupported object_type/PID combination means
        // stay silent.  The A_SystemNetworkParameter_Response with FFFFh/FFh
        // of 03/03/07 would put one broadcast per device on the bus for every
        // scan, which is precisely what a system broadcast must not do.
        KNX_LOGD(TAG,
                 "SystemNetworkParameterRead objectType=%u PID=%u unsupported — ignored",
                 static_cast<unsigned>(objectType),
                 static_cast<unsigned>(propertyId));
        return;
    }

    if (!_programmingModeEnabled) {
        // The whole point of the procedure: only devices in programming mode answer.
        return;
    }

    // "The random wait time for responding in this procedure shall be between
    // 0 s and 1 s" (03/05/02 §2.17.1.4), which spreads the answers when
    // several devices are in programming mode. The answer goes out from
    // processBackgroundWork(); a repeated scan meanwhile is answered once.
    auto& deferred = _deferredSerialNumberResponse;
    if (deferred.pending) {
        return;
    }
    std::copy_n(frame.data.begin(), kParameterTypeBytes, deferred.parameterType.begin());
    deferred.delayMs = nextResponseDelayMs();
    deferred.scheduled = false;
    deferred.pending = true;
    KNX_LOGD(TAG, "NM_Read_SerialNumber_By_ProgrammingMode from 0x%04X -> responding in %u ms",
             frame.source.raw, static_cast<unsigned>(deferred.delayMs));
}

uint16_t ManagementServer::nextResponseDelayMs() {
    // Spreading, not secrecy: an xorshift seeded from the serial number, so
    // two devices scanned together start from different states.
    if (_randomState == 0u) {
        uint32_t seed = 0x9E3779B9u;
        for (const uint8_t octet : _networkParameterService->serialNumber()) {
            seed = (seed ^ octet) * 0x01000193u;
        }
        _randomState = seed != 0u ? seed : 1u;
    }
    _randomState ^= _randomState << 13;
    _randomState ^= _randomState >> 17;
    _randomState ^= _randomState << 5;
    return static_cast<uint16_t>(_randomState % 1001u);
}

void ManagementServer::processBackgroundWork(uint32_t nowMs) {
    auto& deferred = _deferredSerialNumberResponse;
    if (!deferred.pending) {
        return;
    }
    if (!deferred.scheduled) {
        // Timed from the first tick after the request, on the stack's clock.
        deferred.dueMs = nowMs + deferred.delayMs;
        deferred.scheduled = true;
    }
    if (static_cast<int32_t>(nowMs - deferred.dueMs) < 0) {
        return;
    }
    deferred.pending = false;
    // Only a device still in programming mode answers.
    if (_programmingModeEnabled) {
        sendSerialNumberResponse(deferred.parameterType);
    }
}

void ManagementServer::sendSerialNumberResponse(std::span<const uint8_t> parameterType) {
    // Response echoes parameter_type + test_info and appends test_result, here
    // the device's own KNX serial number (03/05/02 Figure 8).
    constexpr uint8_t kProgrammingModeOperand = 0x01u;
    ResponsePayload payload;
    const auto& serial = _networkParameterService->serialNumber();
    if (!appendPayloadBytes(payload, parameterType)
        || !appendPayloadByte(payload, kProgrammingModeOperand)
        || !appendPayloadBytes(payload, std::span<const uint8_t>(serial.data(), serial.size()))) {
        logOversizedServiceResponse("SystemNetworkParameterResponse",
                                    parameterType.size() + 1u + serial.size());
        return;
    }
    const auto sendResult = sendBroadcast(APCIService::SystemNetworkParameterResponse, payload);
    KNX_LOGD(TAG, "NM_Read_SerialNumber_By_ProgrammingMode response (%s)",
             sendResult.isOk() ? "ok" : util::errorCodeToString(sendResult.error()));
}

void ManagementServer::handleIndividualAddressWrite(const ADataFrame& frame) {
    if (!_programmingModeEnabled) {
        return;
    }

    if (frame.data.size() < 2) {
        KNX_LOGW(TAG,
                 "Invalid IndividualAddressWrite payload size %zu from src=0x%04X",
                 frame.data.size(),
                 frame.source.raw);
        return;
    }

    const uint16_t newAddressValue = static_cast<uint16_t>((static_cast<uint16_t>(frame.data[0]) << 8) | frame.data[1]);
    const IndividualAddress newAddress(newAddressValue);
    changeOwnAddress(newAddress);
    KNX_LOGD(TAG,
             "IndividualAddressWrite from 0x%04X -> own address set to 0x%04X",
             frame.source.raw,
             newAddressValue);
}

bool ManagementServer::permitsAnonymousPropertyAccess(uint16_t objectType, uint16_t propertyId, bool write,
                                                      uint8_t requiredLevel) const {
    if (!isPropertyAccessPermitted(objectType, propertyId, write, RequestSecurity{})) {
        return false;
    }
    const AccessLevel level = _authorizationService->hasKeys() ? _authorizationService->freeAccessLevel()
                                                               : AuthorizationService::kMaximumAccessLevel;
    return level <= requiredLevel;
}

bool ManagementServer::isPropertyAccessPermitted(uint16_t objectType,
                                                 uint16_t propertyId,
                                                 bool write,
                                                 const RequestSecurity& security) const {
#if KNX_SECURE_ENABLED
    // Writes in Security Mode are decided by service, before any handler runs
    // (managementServicePermitted()).
    if (!write && !propertyReadPermitted(objectType, propertyId, securityModeEnabled(), security)) {
        return false;
    }
    if (objectType == kSecurityInterfaceObjectType) {
        // Independent of the Security Mode: 03/05/01 §6.3.5 binds the write
        // side of PID_SECURITY_MODE to secure communication "regardless of its
        // value", and key material is never readable in plain either.
        return securityObjectAccessPermitted(propertyId, write, securityModeEnabled(), security);
    }
#if KNX_FEATURE_NETIP
    if (objectType == kKnxNetIpParameterObjectType) {
        switch (propertyId) {
            case 91:  // PID_BACKBONE_KEY
            case 92:  // PID_DEVICE_AUTHENTICATION_CODE
            case 93:  // PID_PASSWORD_HASHES
                // Access Policy 008/008: "shall not be readable and shall
                // only be writable using Application Layer services secured
                // with the Tool Key" (03/08/09 §2.3.1.2-§2.3.1.4).
                return write && security.toolSecured();
            case 97:  // PID_TUNNELLING_USERS, 00C/00C (§2.3.1.8)
                return security.toolSecured();
            default:
                break;
        }
    }
#endif
#else
    // No Security Interface Object in this build: there is nothing to protect.
    (void)objectType;
    (void)propertyId;
    (void)write;
    (void)security;
#endif
    return true;
}

bool ManagementServer::dispatch(const ADataFrame& aFrame) {
    switch (aFrame.service) {
        case APCIService::DeviceDescriptorRead:
            handleDeviceDescriptorRead(aFrame);
            return true;

        case APCIService::PropertyValueRead:
            handlePropertyValueRead(aFrame);
            return true;

        case APCIService::PropertyValueWrite:
            handlePropertyValueWrite(aFrame);
            return true;

        case APCIService::PropertyDescriptionRead:
            handlePropertyDescriptionRead(aFrame);
            return true;

#if KNX_FEATURE_PROPERTY_EXT
        case APCIService::PropertyExtValueRead:
            handlePropertyExtValueRead(aFrame);
            return true;

        case APCIService::PropertyExtValueWriteCon:
            handlePropertyExtValueWrite(aFrame, true);
            return true;

        case APCIService::PropertyExtValueWriteUnCon:
            handlePropertyExtValueWrite(aFrame, false);
            return true;

        case APCIService::PropertyExtDescriptionRead:
            handlePropertyExtDescriptionRead(aFrame);
            return true;
#endif

#if KNX_FEATURE_PROPERTY_EXT && KNX_FEATURE_FUNCTION_PROPERTIES
        case APCIService::FunctionPropertyExtCommand:
            handleFunctionPropertyExt(aFrame, FunctionPropertyInvocation::Command);
            return true;

        case APCIService::FunctionPropertyExtStateRead:
            handleFunctionPropertyExt(aFrame, FunctionPropertyInvocation::StateRead);
            return true;
#endif

#if KNX_FEATURE_MEMORY_EXT
        case APCIService::MemoryExtendedRead:
            handleMemoryExtendedRead(aFrame);
            return true;

        case APCIService::MemoryExtendedWrite:
            handleMemoryExtendedWrite(aFrame);
            return true;
#endif

        case APCIService::MemoryRead:
            handleMemoryRead(aFrame);
            return true;

        case APCIService::MemoryWrite:
            handleMemoryWrite(aFrame);
            return true;

        case APCIService::AuthorizeRequest:
            handleAuthorizeRequest(aFrame);
            return true;

        case APCIService::KeyWrite:
            handleKeyWrite(aFrame);
            return true;

        case APCIService::Restart:
            handleRestart(aFrame);
            return true;

        case APCIService::ADCRead:
            handleAdcRead(aFrame);
            return true;


        case APCIService::IndividualAddressRead:
            handleIndividualAddressRead(aFrame);
            return true;

        case APCIService::SystemNetworkParameterRead:
            handleSystemNetworkParameterRead(aFrame);
            return true;

        case APCIService::SystemNetworkParameterWrite:
            // Not confirmed (03/03/07 §3.3.9), and the only parameter 03/05/02
            // defines for it is the RF Medium Object's PID_RF_BIDIR_TIMEOUT,
            // which this device does not have: nothing to do, nothing to say.
            return true;

        case APCIService::IndividualAddressWrite:
            handleIndividualAddressWrite(aFrame);
            return true;

#if KNX_FEATURE_FUNCTION_PROPERTIES
        case APCIService::FunctionPropertyCommand:
        case APCIService::FunctionPropertyStateRead:
            handleFunctionProperty(aFrame);
            return true;
#endif

        case APCIService::IndividualAddressSerialNumberRead:
            handleIndividualAddressSerialNumberRead(aFrame);
            return true;

        case APCIService::DomainAddressSerialNumberRead:
            handleDomainAddressSerialNumberRead(aFrame);
            return true;

        case APCIService::DomainAddressSerialNumberWrite:
            handleDomainAddressSerialNumberWrite(aFrame);
            return true;

        case APCIService::IndividualAddressSerialNumberWrite:
            handleIndividualAddressSerialNumberWrite(aFrame);
            return true;

#if KNX_FEATURE_NETWORK_PARAMETER
        case APCIService::NetworkParameterRead:
            handleNetworkParameterRead(aFrame);
            return true;

        case APCIService::NetworkParameterWrite:
            handleNetworkParameterWrite(aFrame);
            return true;
#endif

        default:
            return false;
    }
}

bool ManagementServer::handle(const ADataFrame& frame, const RequestContext& context) {
    // Restored rather than cleared, so that answers sent after a nested
    // request finishes still leave on the outer request's path.
    const RequestContext* const outer = _activeRequest;
    _activeRequest = &context;
    const bool outerRefused = _accessRefused;
    _accessRefused = false;
    const bool handled = dispatch(frame);
    // One failure per request, however many questions the policy was asked.
    if (_accessRefused) {
        reportAccessFailure(frame.source);
    }
    _accessRefused = outerRefused;
    _activeRequest = outer;
    return handled;
}

void ManagementServer::refuse(const ADataFrame& frame, const RequestContext& context) {
    const RequestContext* const outer = _activeRequest;
    _activeRequest = &context;
    sendRefusal(frame);
    _activeRequest = outer;
    reportAccessFailure(frame.source);
}

void ManagementServer::reportAccessFailure(const IndividualAddress& source) {
    if (_accessFailureCallback) {
        _accessFailureCallback(source);
    }
}

#if KNX_SECURE_ENABLED
util::Result<void> ManagementServer::sendSecurityReport(uint8_t report) {
    // A_NetworkParameter_InfoReport shares its APCI with the response:
    // object_type | PID | test_info (00h) | test_result (03/05/01 §6.3.11.4).
    constexpr uint8_t kPidSecurityReport = 57;
    const std::array<uint8_t, 5> payload{static_cast<uint8_t>(kSecurityInterfaceObjectType >> 8),
                                         static_cast<uint8_t>(kSecurityInterfaceObjectType & 0xFFu),
                                         kPidSecurityReport, 0x00u, report};
    SendOptions options = _serviceResponseSendOptions;
    options.priority = Priority::Urgent;
    return _send.sendData(GroupAddress(0), APCIService::NetworkParameterResponse, payload, AddressType::Group,
                          options);
}
#endif

void ManagementServer::sendRefusal(const ADataFrame& frame) {
    const std::span<const uint8_t> request(frame.data.data(), frame.data.size());
    constexpr uint8_t kDenied = static_cast<uint8_t>(KnxReturnCode::AccessDenied);
    ResponsePayload payload;

    // Each answer repeats the fields that identify the request, so a request
    // too short to hold them gets none, as when it is permitted.
    switch (frame.service) {
        case APCIService::DeviceDescriptorRead: {
            // AN193 §2.2.4.5: type 0 with the value FFFFh, any other type as
            // 3Fh without data, supported or not.
            constexpr std::array<uint8_t, 3> kUnknownMask{0x00u, 0xFFu, 0xFFu};
            constexpr std::array<uint8_t, 1> kNoDescriptor{DeviceDescriptorService::kUnsupportedDescriptorType};
            if (request.empty()) {
                return;
            }
            sendServiceResponse(frame.source, APCIService::DeviceDescriptorResponse,
                                request[0] == 0u ? std::span<const uint8_t>(kUnknownMask)
                                                 : std::span<const uint8_t>(kNoDescriptor));
            return;
        }

        case APCIService::PropertyValueWrite:
            // object_index, PID, nr_of_elem = 0 with start_index, no data
            // (03/03/07 §3.4.4.2).
            if (request.size() >= 4u && appendPayloadBytes(payload, request.first(4))) {
                payload[2] &= 0x0Fu;
                sendServiceResponse(frame.source, APCIService::PropertyValueResponse, payload);
            }
            return;

#if KNX_FEATURE_PROPERTY_EXT
        case APCIService::PropertyExtValueWriteCon: {
            // header, nr_of_elem = 0, start_index, return code.
            constexpr size_t kCountIndex = PropertyExtHeader::kEncodedLength;
            if (request.size() >= kCountIndex + 3u
                && appendPayloadBytes(payload, request.first(kCountIndex + 3u))
                && appendPayloadByte(payload, kDenied)) {
                payload[kCountIndex] = 0u;
                sendServiceResponse(frame.source, APCIService::PropertyExtValueWriteConRes, payload);
            }
            return;
        }
#endif

#if KNX_FEATURE_FUNCTION_PROPERTIES
        case APCIService::FunctionPropertyCommand:
            // object_index and PID only: this PDU has no code for a refusal,
            // and §3.4.5.3 leaves the return code out when nothing was called.
            if (request.size() >= FunctionPropertyServices::kRequestHeaderBytes
                && appendPayloadBytes(payload, request.first(FunctionPropertyServices::kRequestHeaderBytes))) {
                sendServiceResponse(frame.source, APCIService::FunctionPropertyStateResponse, payload);
            }
            return;
#endif

#if KNX_FEATURE_PROPERTY_EXT && KNX_FEATURE_FUNCTION_PROPERTIES
        case APCIService::FunctionPropertyExtCommand:
            if (request.size() >= PropertyExtHeader::kEncodedLength
                && appendPayloadBytes(payload, request.first(PropertyExtHeader::kEncodedLength))
                && appendPayloadByte(payload, kDenied)) {
                sendServiceResponse(frame.source, APCIService::FunctionPropertyExtStateResponse, payload);
            }
            return;
#endif

        case APCIService::MemoryRead:
        case APCIService::MemoryWrite:
            // number = 0 and the address. A write is confirmed only while
            // Verify Mode is on (§3.5.4), a refused one too.
            if (request.size() >= 3u
                && (frame.service == APCIService::MemoryRead || _memoryService->verifyModeActive())
                && appendPayloadByte(payload, 0u)
                && appendPayloadBytes(payload, request.subspan(1, 2))) {
                sendServiceResponse(frame.source, APCIService::MemoryResponse, payload);
            }
            return;

#if KNX_FEATURE_MEMORY_EXT
        case APCIService::MemoryExtendedRead:
        case APCIService::MemoryExtendedWrite:
            // Return code, then the 3-octet address.
            if (request.size() >= 4u && appendPayloadByte(payload, kDenied)
                && appendPayloadBytes(payload, request.subspan(1, 3))) {
                sendServiceResponse(frame.source,
                                    frame.service == APCIService::MemoryExtendedRead
                                        ? APCIService::MemoryExtendedReadResponse
                                        : APCIService::MemoryExtendedWriteResponse,
                                    payload);
            }
            return;
#endif

        case APCIService::Restart: {
            // Only a well-formed Master Reset is confirmed. An erase code the
            // device does not know is reported as that, whoever asks
            // (03/05/02 Table 4). Process time is 0 in a refusal.
            if (frame.apciData != kRestartMasterReset || request.size() < 2u) {
                return;
            }
            const RestartErrorCode error = _restartService->isEraseCodeSupported(request[0])
                                               ? RestartErrorCode::AccessDenied
                                               : RestartErrorCode::UnsupportedEraseCode;
            const std::array<uint8_t, 3> answer{static_cast<uint8_t>(error), 0u, 0u};
            sendServiceResponse(frame.source, APCIService::RestartResponse, answer);
            return;
        }

        default:
            // Address and key writes, ADC read: policies at service level. The network
            // parameter writes and A_PropertyExtValue_WriteUnCon: no response.
            return;
    }
}

} // namespace application
} // namespace knx
