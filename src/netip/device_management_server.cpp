// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

#include "knx/netip/device_management_server.hpp"

#include "knx/netip/header_codec.hpp"
#include "knx/util/timing_utils.hpp"
#include "knx/util/log.hpp"

namespace knx {
namespace netip {

namespace {

const char* TAG = "KNX.NETIP.DevMgmt";

using control_packet::Codec;
using control_packet::HpaiEndpoint;
using control_packet::HpaiProtocol;

/// The HPAI of a connection in a TCP stream: TCP route back (03/08/02
/// §6.5.1.1.3).
constexpr HpaiEndpoint kTcpRouteBack{HpaiProtocol::Tcp, IpAddress(0), 0};

bool isTcpRouteBack(const HpaiEndpoint& endpoint)
{
    return endpoint.protocol == HpaiProtocol::Tcp && Codec::isRouteBack(endpoint);
}

void resolveRouteBack(HpaiEndpoint& endpoint, IpAddress source, uint16_t sourcePort)
{
    // "Route Back" (03/08/02 §8.6.2.2): reply to where the packet came from.
    if (Codec::isRouteBack(endpoint)) {
        endpoint.address = source;
        endpoint.port = sourcePort;
    }
}

} // namespace

void DeviceManagementServer::setLocalEndpoint(IpAddress address, uint16_t port)
{
    std::lock_guard<std::mutex> lock(_mutex);
    _localEndpoint = HpaiEndpoint{HpaiProtocol::Udp, address, port};
}

uint32_t DeviceManagementServer::now() const
{
    return _clock ? _clock() : util::nowMs(nullptr);
}

DeviceManagementServer::Connection* DeviceManagementServer::findConnection(uint8_t channelId)
{
    for (auto& connection : _connections) {
        if (connection.active && connection.channelId.value() == channelId) {
            return &connection;
        }
    }
    return nullptr;
}

const DeviceManagementServer::Connection* DeviceManagementServer::findConnection(uint8_t channelId) const
{
    for (const auto& connection : _connections) {
        if (connection.active && connection.channelId.value() == channelId) {
            return &connection;
        }
    }
    return nullptr;
}

void DeviceManagementServer::sendTo(const HpaiEndpoint& endpoint, std::span<const uint8_t> datagram)
{
    if (_send) {
        _send(endpoint.address, endpoint.port, datagram);
    }
}

void DeviceManagementServer::sendStream(const StreamRoute& route, std::span<const uint8_t> frame)
{
    if (_streamSend) {
        _streamSend(route, frame);
    }
}

void DeviceManagementServer::sendData(const Connection& connection, std::span<const uint8_t> frame)
{
    if (connection.stream) {
        sendStream(connection.route, frame);
    } else {
        sendTo(connection.dataEndpoint, frame);
    }
}

DeviceManagementServer::Connection* DeviceManagementServer::openConnection()
{
    for (auto& connection : _connections) {
        if (!connection.active) {
            connection = Connection{};
            connection.active = true;
            connection.channelId = ChannelId(static_cast<uint8_t>(&connection - _connections.data() + 1));
            return &connection;
        }
    }
    return nullptr;
}

void DeviceManagementServer::queueRequest(Connection& connection, std::span<const uint8_t> cemi)
{
    auto& slot = _requests[(_requestHead + _requestCount) % kRequestQueueDepth];
    slot.channelId = connection.channelId;
    (void)slot.cemi.assign(cemi);
    slot.secured = connection.stream && connection.route.session != 0;
    slot.user = slot.secured ? connection.route.user : uint8_t{0};
    ++_requestCount;
}

void DeviceManagementServer::sendChannelStatus(NetIpServiceType serviceType, const HpaiEndpoint& destination,
                                               uint8_t channelId, uint8_t status)
{
    PacketWriter packet(_txBuffer.span());
    if (Codec::encodeChannelStatusResponse(packet, serviceType, channelId, status).isOk()) {
        sendTo(destination, packet.span());
    }
}

void DeviceManagementServer::sendAck(const Connection& connection, uint8_t sequence, uint8_t status)
{
    PacketWriter packet(_txBuffer.span());
    if (Codec::encodeConnectionHeaderFrame(packet, control_packet::kServiceDeviceConfigurationAck,
                                           connection.channelId.value(), sequence, status, {})
            .isOk()) {
        sendData(connection, packet.span());
    }
}

bool DeviceManagementServer::handleDatagram(std::span<const uint8_t> datagram, IpAddress source,
                                            uint16_t sourcePort)
{
    const uint32_t nowMs = now();
    KnxNetIpHeader header{};
    if (KnxNetIpCodec::decodeHeader(datagram, header).isError()) {
        return false;
    }

    bool notify = false;
    bool handled = true;
    {
        std::lock_guard<std::mutex> lock(_mutex);
        const size_t requestsBefore = _requestCount;
        switch (header.serviceType.value()) {
            case control_packet::kServiceConnectionRequest.value(): {
                auto request = Codec::decodeConnectRequest(datagram);
                if (request.isError()) {
                    return true;  // malformed: discarded
                }
                handleConnectRequest(datagram, source, sourcePort, request.value(), nowMs);
                break;
            }
            case control_packet::kServiceConnectionStateRequest.value():
                handled = handleConnectionState(datagram, source, sourcePort, nowMs);
                break;
            case control_packet::kServiceDisconnectRequest.value():
                handled = handleDisconnect(datagram, source, sourcePort);
                break;
            case control_packet::kServiceDisconnectResponse.value():
                // The answer to a DISCONNECT_REQUEST of ours; nothing to do.
                break;
            case control_packet::kServiceDeviceConfigurationRequest.value(): {
                auto frame = Codec::decodeConnectionHeaderFrame(datagram,
                                                                control_packet::kServiceDeviceConfigurationRequest);
                if (frame.isOk()) {
                    handleConfigurationRequest(frame.value(), source, nowMs);
                }
                break;
            }
            case control_packet::kServiceDeviceConfigurationAck.value(): {
                auto frame =
                    Codec::decodeConnectionHeaderFrame(datagram, control_packet::kServiceDeviceConfigurationAck);
                if (frame.isOk()) {
                    handleConfigurationAck(frame.value(), source, nowMs);
                }
                break;
            }
            default:
                handled = false;
                break;
        }
        notify = _requestCount > requestsBefore;
    }
    if (notify && _notify) {
        _notify();
    }
    return handled;
}

void DeviceManagementServer::handleConnectRequest(std::span<const uint8_t> /*datagram*/, IpAddress source,
                                                  uint16_t sourcePort, const control_packet::ConnectRequest& request,
                                                  uint32_t nowMs)
{
    // "If a Frame sent via UDP communication contains a TCP HPAI, the Frame
    // shall be ignored by the server" (03/08/03 §2.3.2).
    if (request.controlEndpoint.protocol != HpaiProtocol::Udp || request.dataEndpoint.protocol != HpaiProtocol::Udp) {
        return;
    }
    HpaiEndpoint control = request.controlEndpoint;
    HpaiEndpoint data = request.dataEndpoint;
    resolveRouteBack(control, source, sourcePort);
    resolveRouteBack(data, source, sourcePort);

    const auto refuse = [&](uint8_t status) {
        KNX_LOGW(TAG, "CONNECT_REQUEST (type 0x%02X) refused: status 0x%02X",
                 static_cast<unsigned>(request.connectionType), static_cast<unsigned>(status));
        sendChannelStatus(control_packet::kServiceConnectionResponse, control, 0, status);
    };

    // The only connection this endpoint serves.
    if (request.connectionType != Codec::kConnectionTypeDeviceManagement) {
        refuse(control_packet::kStatusConnectionType);
        return;
    }
    // "Unwrapped (plain) CONNECT_REQUESTs are only accepted if and only if the
    // respective service family is set to non-secure" (03/08/09 §2.2.1.4.2).
    if (_plainAllowed && !_plainAllowed()) {
        refuse(control_packet::kStatusConnectionType);
        return;
    }

    Connection* slot = openConnection();
    if (slot == nullptr) {
        refuse(control_packet::kStatusNoMoreConnections);
        return;
    }
    slot->remoteAddress = source;
    slot->controlEndpoint = control;
    slot->dataEndpoint = data;
    slot->lastActivityMs = nowMs;

    KNX_LOGI(TAG, "Device Management connection %u opened", static_cast<unsigned>(slot->channelId.value()));
    PacketWriter packet(_txBuffer.span());
    if (Codec::encodeDeviceManagementConnectResponse(packet, slot->channelId.value(), control_packet::kStatusNoError,
                                                     _localEndpoint)
            .isOk()) {
        sendTo(control, packet.span());
    }
}

bool DeviceManagementServer::handleConnectionState(std::span<const uint8_t> datagram, IpAddress source,
                                                   uint16_t sourcePort, uint32_t nowMs)
{
    auto request = Codec::decodeChannelEndpointRequest(datagram, control_packet::kServiceConnectionStateRequest);
    if (request.isError()) {
        return true;
    }
    HpaiEndpoint control = request.value().controlEndpoint;
    resolveRouteBack(control, source, sourcePort);

    auto* connection = findConnection(request.value().channelId);
    if (connection == nullptr || connection->stream || connection->remoteAddress != source) {
        sendChannelStatus(control_packet::kServiceConnectionStateResponse, control, request.value().channelId,
                          control_packet::kStatusConnectionId);
        return true;
    }
    connection->lastActivityMs = nowMs;
    sendChannelStatus(control_packet::kServiceConnectionStateResponse, control, request.value().channelId,
                      control_packet::kStatusNoError);
    return true;
}

bool DeviceManagementServer::handleDisconnect(std::span<const uint8_t> datagram, IpAddress source,
                                              uint16_t sourcePort)
{
    auto request = Codec::decodeChannelEndpointRequest(datagram, control_packet::kServiceDisconnectRequest);
    if (request.isError()) {
        return true;
    }
    HpaiEndpoint control = request.value().controlEndpoint;
    resolveRouteBack(control, source, sourcePort);

    auto* connection = findConnection(request.value().channelId);
    if (connection == nullptr || connection->stream || connection->remoteAddress != source) {
        sendChannelStatus(control_packet::kServiceDisconnectResponse, control, request.value().channelId,
                          control_packet::kStatusConnectionId);
        return true;
    }
    KNX_LOGI(TAG, "Device Management connection %u closed by the client",
             static_cast<unsigned>(connection->channelId.value()));
    terminate(*connection, false);
    sendChannelStatus(control_packet::kServiceDisconnectResponse, control, request.value().channelId,
                      control_packet::kStatusNoError);
    return true;
}

void DeviceManagementServer::handleConfigurationRequest(const control_packet::ConnectionHeaderFrame& frame,
                                                        IpAddress source, uint32_t nowMs)
{
    auto* connection = findConnection(frame.channelId);
    if (connection == nullptr || connection->stream || connection->remoteAddress != source) {
        return;  // no data endpoint to answer
    }

    const uint8_t expected = connection->expectedRxSequence;
    if (frame.sequence == static_cast<uint8_t>(expected - 1u)) {
        // Our ACK was lost: acknowledge again, do not process twice.
        connection->lastActivityMs = nowMs;
        sendAck(*connection, frame.sequence, control_packet::kStatusNoError);
        return;
    }
    if (frame.sequence != expected) {
        // "The KNXnet/IP Server shall send no DEVICE_CONFIGURATION_ACK and
        // shall discard the frame if it receives a frame with an unexpected
        // sequence number" (03/08/03 §2.3.2).
        return;
    }
    if (frame.body.empty() || frame.body.size() > kMaxCemiBytes || _requestCount >= kRequestQueueDepth) {
        // Not acknowledged: the client repeats it once there is room.
        return;
    }

    queueRequest(*connection, frame.body);

    connection->expectedRxSequence = static_cast<uint8_t>(expected + 1u);
    connection->lastActivityMs = nowMs;
    sendAck(*connection, frame.sequence, control_packet::kStatusNoError);
}

void DeviceManagementServer::handleConfigurationAck(const control_packet::ConnectionHeaderFrame& frame,
                                                    IpAddress source, uint32_t nowMs)
{
    auto* connection = findConnection(frame.channelId);
    if (connection == nullptr || connection->stream || connection->remoteAddress != source || !connection->inFlight
        || frame.sequence != connection->txSequence) {
        return;
    }
    connection->lastActivityMs = nowMs;
    if (frame.status != control_packet::kStatusNoError) {
        // An error status counts as a missing ACK: repeat (§2.3.2).
        if (connection->repetitions >= kRepetitions) {
            terminate(*connection, true);
            return;
        }
        ++connection->repetitions;
        transmitCurrent(*connection, nowMs);
        return;
    }
    connection->txSequence = static_cast<uint8_t>(connection->txSequence + 1u);
    connection->inFlight = false;
    startNext(*connection, nowMs);
}

void DeviceManagementServer::transmitCurrent(Connection& connection, uint32_t nowMs)
{
    PacketWriter packet(_txBuffer.span());
    const auto cemi = std::span<const uint8_t>(connection.current.cemi.data(), connection.current.cemi.size());
    if (Codec::encodeConnectionHeaderFrame(packet, control_packet::kServiceDeviceConfigurationRequest,
                                           connection.channelId.value(), connection.txSequence, 0x00, cemi)
            .isOk()) {
        sendData(connection, packet.span());
    }
    connection.sentMs = nowMs;
}

void DeviceManagementServer::startNext(Connection& connection, uint32_t nowMs)
{
    while (!connection.inFlight && connection.queueCount > 0) {
        connection.current = connection.queue[connection.queueHead];
        connection.queueHead = (connection.queueHead + 1u) % kResponseQueueDepth;
        --connection.queueCount;
        connection.repetitions = 0;
        if (connection.stream) {
            // TCP delivers it; there is no ACK to wait for.
            transmitCurrent(connection, nowMs);
            connection.txSequence = static_cast<uint8_t>(connection.txSequence + 1u);
            continue;
        }
        connection.inFlight = true;
        transmitCurrent(connection, nowMs);
    }
}

void DeviceManagementServer::dropRequestsOf(ChannelId channelId)
{
    // Requests of a closed connection have nobody to answer.
    size_t kept = 0;
    std::array<Request, kRequestQueueDepth> remaining{};
    for (size_t i = 0; i < _requestCount; ++i) {
        const auto& request = _requests[(_requestHead + i) % kRequestQueueDepth];
        if (request.channelId != channelId) {
            remaining[kept++] = request;
        }
    }
    _requests = remaining;
    _requestHead = 0;
    _requestCount = kept;
}

void DeviceManagementServer::terminate(Connection& connection, bool tellClient)
{
    if (tellClient) {
        // The server ends a connection with a DISCONNECT_REQUEST to the
        // client's control endpoint (03/08/02 §5.4, §5.5).
        KNX_LOGI(TAG, "Device Management connection %u closed by the server",
                 static_cast<unsigned>(connection.channelId.value()));
        PacketWriter packet(_txBuffer.span());
        if (connection.stream) {
            if (Codec::encodeDisconnectRequest(packet, connection.channelId.value(), kTcpRouteBack).isOk()) {
                sendStream(connection.route, packet.span());
            }
        } else if (Codec::encodeDisconnectRequest(packet, connection.channelId.value(), _localEndpoint).isOk()) {
            sendTo(connection.controlEndpoint, packet.span());
        }
    }
    dropRequestsOf(connection.channelId);
    connection = Connection{};
}

void DeviceManagementServer::poll()
{
    const uint32_t nowMs = now();
    std::lock_guard<std::mutex> lock(_mutex);
    for (auto& connection : _connections) {
        if (!connection.active) {
            continue;
        }
        if ((nowMs - connection.lastActivityMs) >= kConnectionAliveTimeoutMs) {
            terminate(connection, true);
            continue;
        }
        if (connection.inFlight && (nowMs - connection.sentMs) >= kRequestTimeoutMs) {
            if (connection.repetitions >= kRepetitions) {
                terminate(connection, true);
                continue;
            }
            ++connection.repetitions;
            transmitCurrent(connection, nowMs);
        }
    }
}

bool DeviceManagementServer::takeRequest(Request& out)
{
    std::lock_guard<std::mutex> lock(_mutex);
    if (_requestCount == 0) {
        return false;
    }
    out = _requests[_requestHead];
    _requestHead = (_requestHead + 1u) % kRequestQueueDepth;
    --_requestCount;
    return true;
}

util::Result<void> DeviceManagementServer::submitResponse(ChannelId channelId, std::span<const uint8_t> cemi)
{
    const uint32_t nowMs = now();
    std::lock_guard<std::mutex> lock(_mutex);
    auto* connection = findConnection(channelId.value());
    if (connection == nullptr) {
        return util::ErrorCode::InvalidParameter;
    }
    if (cemi.size() > kMaxCemiBytes) {
        return util::ErrorCode::BufferTooSmall;
    }
    if (connection->queueCount >= kResponseQueueDepth) {
        return util::ErrorCode::QueueFull;
    }
    auto& slot = connection->queue[(connection->queueHead + connection->queueCount) % kResponseQueueDepth];
    (void)slot.cemi.assign(cemi);
    ++connection->queueCount;
    startNext(*connection, nowMs);
    return util::Result<void>::ok();
}

size_t DeviceManagementServer::activeConnectionCount() const
{
    std::lock_guard<std::mutex> lock(_mutex);
    size_t count = 0;
    for (const auto& connection : _connections) {
        count += connection.active ? 1u : 0u;
    }
    return count;
}

bool DeviceManagementServer::hasStreamConnection(uint8_t connection) const
{
    std::lock_guard<std::mutex> lock(_mutex);
    for (const auto& entry : _connections) {
        if (entry.active && entry.stream && entry.route.connection == connection) {
            return true;
        }
    }
    return false;
}

bool DeviceManagementServer::hasPendingRequest() const
{
    std::lock_guard<std::mutex> lock(_mutex);
    return _requestCount > 0;
}

bool DeviceManagementServer::handleStreamFrame(std::span<const uint8_t> frame, const StreamRoute& route)
{
    const uint32_t nowMs = now();
    KnxNetIpHeader header{};
    if (KnxNetIpCodec::decodeHeader(frame, header).isError()) {
        return false;
    }
    bool notify = false;
    bool handled = true;
    {
        std::lock_guard<std::mutex> lock(_mutex);
        const size_t requestsBefore = _requestCount;
        switch (header.serviceType.value()) {
            case control_packet::kServiceConnectionRequest.value(): {
                auto request = Codec::decodeConnectRequest(frame);
                if (request.isError()) {
                    break;  // malformed: discarded
                }
                if (request.value().connectionType != Codec::kConnectionTypeDeviceManagement) {
                    handled = false;  // another connection type: the owner's
                    break;
                }
                handleStreamConnect(request.value(), route, nowMs);
                break;
            }
            case control_packet::kServiceConnectionStateRequest.value():
            case control_packet::kServiceDisconnectRequest.value():
                handleStreamChannelRequest(frame, header.serviceType, route, nowMs);
                break;
            case control_packet::kServiceDisconnectResponse.value():
            case control_packet::kServiceDeviceConfigurationAck.value():
                // The answer to a DISCONNECT_REQUEST of ours; and "Received
                // DEVICE_CONFIGURATION_ACK Frames shall be ignored" on TCP.
                break;
            case control_packet::kServiceDeviceConfigurationRequest.value(): {
                auto request =
                    Codec::decodeConnectionHeaderFrame(frame, control_packet::kServiceDeviceConfigurationRequest);
                if (request.isError()) {
                    break;
                }
                auto* connection = findConnection(request.value().channelId);
                if (connection == nullptr || !connection->stream || !connection->route.sameChannel(route)) {
                    break;  // not this stream's: discarded
                }
                connection->lastActivityMs = nowMs;
                const auto& body = request.value().body;
                if (body.empty() || body.size() > kMaxCemiBytes) {
                    break;
                }
                if (_requestCount >= kRequestQueueDepth) {
                    // TCP has no repetition to fall back on.
                    KNX_LOGW(TAG, "DEVICE_CONFIGURATION_REQUEST dropped: request queue full");
                    break;
                }
                queueRequest(*connection, body);
                break;
            }
            default:
                handled = false;
                break;
        }
        notify = _requestCount > requestsBefore;
    }
    if (notify && _notify) {
        _notify();
    }
    return handled;
}

void DeviceManagementServer::handleStreamConnect(const control_packet::ConnectRequest& request,
                                                 const StreamRoute& route, uint32_t nowMs)
{
    // "If Control Endpoint is 'Route Back', Data Endpoint must also be
    // 'Route Back'" (03/08/02 §6.5.1.1.3): over TCP both are.
    if (!isTcpRouteBack(request.controlEndpoint) || !isTcpRouteBack(request.dataEndpoint)) {
        return;
    }
    const auto refuse = [&](uint8_t status) {
        KNX_LOGW(TAG, "CONNECT_REQUEST over TCP refused: status 0x%02X", static_cast<unsigned>(status));
        PacketWriter packet(_txBuffer.span());
        if (Codec::encodeChannelStatusResponse(packet, control_packet::kServiceConnectionResponse, 0, status).isOk()) {
            sendStream(route, packet.span());
        }
    };
    // A plain connection, outside any session, is held to the same rule as
    // over UDP (03/08/09 §2.2.1.4.2).
    if (route.session == 0 && _plainAllowed && !_plainAllowed()) {
        refuse(control_packet::kStatusConnectionType);
        return;
    }
    Connection* slot = openConnection();
    if (slot == nullptr) {
        refuse(control_packet::kStatusNoMoreConnections);
        return;
    }
    slot->stream = true;
    slot->route = route;
    slot->controlEndpoint = kTcpRouteBack;
    slot->dataEndpoint = kTcpRouteBack;
    slot->lastActivityMs = nowMs;
    KNX_LOGI(TAG, "Device Management connection %u opened over TCP%s", static_cast<unsigned>(slot->channelId.value()),
             route.session != 0 ? " in a secure session" : "");
    PacketWriter packet(_txBuffer.span());
    if (Codec::encodeDeviceManagementConnectResponse(packet, slot->channelId.value(), control_packet::kStatusNoError,
                                                     kTcpRouteBack)
            .isOk()) {
        sendStream(route, packet.span());
    }
}

void DeviceManagementServer::handleStreamChannelRequest(std::span<const uint8_t> frame, NetIpServiceType service,
                                                        const StreamRoute& route, uint32_t nowMs)
{
    auto request = Codec::decodeChannelEndpointRequest(frame, service);
    if (request.isError()) {
        return;
    }
    const bool state = service == control_packet::kServiceConnectionStateRequest;
    const NetIpServiceType responseType =
        state ? control_packet::kServiceConnectionStateResponse : control_packet::kServiceDisconnectResponse;
    auto* connection = findConnection(request.value().channelId);
    // "E_CONNECTION_ID if the referenced connection identifier is used
    // outside the associated session" (03/08/09 §2.4.1).
    const bool ours = connection != nullptr && connection->stream && connection->route.sameChannel(route);
    if (ours) {
        if (state) {
            connection->lastActivityMs = nowMs;
        } else {
            KNX_LOGI(TAG, "Device Management connection %u closed by the client",
                     static_cast<unsigned>(connection->channelId.value()));
            terminate(*connection, false);
        }
    }
    PacketWriter packet(_txBuffer.span());
    if (Codec::encodeChannelStatusResponse(packet, responseType, request.value().channelId,
                                           ours ? control_packet::kStatusNoError : control_packet::kStatusConnectionId)
            .isOk()) {
        sendStream(route, packet.span());
    }
}

void DeviceManagementServer::closeSession(uint8_t connection, uint16_t session)
{
    std::lock_guard<std::mutex> lock(_mutex);
    for (auto& entry : _connections) {
        if (entry.active && entry.stream && entry.route.connection == connection && entry.route.session == session) {
            terminate(entry, false);
        }
    }
}

void DeviceManagementServer::closeStream(uint8_t connection)
{
    std::lock_guard<std::mutex> lock(_mutex);
    for (auto& entry : _connections) {
        if (entry.active && entry.stream && entry.route.connection == connection) {
            terminate(entry, false);
        }
    }
}

void DeviceManagementServer::closeAll()
{
    std::lock_guard<std::mutex> lock(_mutex);
    for (auto& connection : _connections) {
        if (connection.active) {
            terminate(connection, true);
        }
    }
}

} // namespace netip
} // namespace knx
