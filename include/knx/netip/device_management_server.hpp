// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

#pragma once

#include "knx/config.hpp"
#include "knx/netip/control_packet_codec.hpp"
#include "knx/netip/datagram_scratch.hpp"
#include "knx/netip/netip_config.hpp"
#include "knx/types.hpp"
#include "knx/util/fixed_vector.hpp"
#include "knx/util/inplace_function.hpp"
#include "knx/util/result.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <span>

namespace knx {
namespace netip {

/**
 * @brief The server side of KNXnet/IP Device Management over UDP (03/08/03).
 *
 * A Device Management connection (connection type 03h) is opened on the
 * device's control endpoint; every DEVICE_CONFIGURATION_REQUEST on it carries
 * one cEMI local management message (M_PropRead.req, M_PropWrite.req,
 * M_Reset.req, M_FuncPropCommand.req, ...). The device answers each with a
 * DEVICE_CONFIGURATION_ACK at once, and the cEMI confirmation in a
 * DEVICE_CONFIGURATION_REQUEST of its own, which the client acknowledges.
 *
 * This class is the protocol only and owns no socket. The product feeds it
 * the datagrams that arrive on the control endpoint (handleDatagram(), from
 * the receive task), and on the stack task takes the cEMI requests out
 * (takeRequest()), has them answered against the interface objects and hands
 * the confirmation back (submitResponse()). Both sides are guarded by one
 * mutex.
 *
 * Over TCP (handleStreamFrame()) the same connection lives in a stream, most
 * often inside a KNXnet/IP Secure session: both HPAIs are TCP route back, no
 * DEVICE_CONFIGURATION_ACK is sent and received ones are ignored (03/08/03
 * §2.3.2, "On TCP"), the sequence counter is not evaluated (03/08/02
 * §6.5.1.1.1), and the connection is reachable only through the stream and
 * session that opened it: a CONNECTIONSTATE_REQUEST or DISCONNECT_REQUEST
 * from anywhere else gets E_CONNECTION_ID (03/08/09 §2.4.1).
 *
 * Device Management version 1: the cEMI Transport Layer of version 2 is not
 * offered, so a cEMI T_Data request is acknowledged and ignored (03/08/03
 * §2.6.1.2, "General exception handling").
 */
class DeviceManagementServer {
public:
    /// DEVICE_CONFIGURATION_REQUEST_TIMEOUT (03/08/03 §2.3.2).
    static constexpr uint32_t kRequestTimeoutMs = 10000;
    /// Repetitions of an unacknowledged request before the connection is
    /// given up (§2.3.2 states it for the client; the server does the same).
    static constexpr uint8_t kRepetitions = 3;
    /// No heartbeat for 120 s ends a connection (03/08/02 §5.4).
    static constexpr uint32_t kConnectionAliveTimeoutMs = 120000;
    /// Concurrent Device Management connections.
    static constexpr size_t kMaxConnections = 2;
    /// cEMI requests received and not yet answered, over all connections.
    static constexpr size_t kRequestQueueDepth = 2;
    /// Confirmations waiting while one is in flight, per connection.
    static constexpr size_t kResponseQueueDepth = 2;
    /// Largest cEMI message carried: a property message header (7 octets)
    /// and the largest property value the interface objects read or write,
    /// which is the APDU's. A longer request is not acknowledged.
    static constexpr size_t kMaxCemiBytes = ::knx::config::MAX_APDU_LENGTH + 8u;

    using Cemi = util::FixedVector<uint8_t, kMaxCemiBytes>;

    /// Where a connection opened over a stream answers: the owner's number
    /// for the TCP connection, and the secure session in it (0: plain TCP)
    /// with that session's user.
    struct StreamRoute {
        uint8_t connection{0};
        uint16_t session{0};
        uint8_t user{0};

        bool sameChannel(const StreamRoute& other) const
        {
            return connection == other.connection && session == other.session;
        }
    };

    struct Request {
        ChannelId channelId{ChannelId::invalid()};
        Cemi cemi{};
        /// Received in a KNXnet/IP Secure session, as @ref user.
        bool secured{false};
        uint8_t user{0};
    };

    /// Sends one datagram to an endpoint.
    using DatagramSender =
        util::InplaceFunction<void(IpAddress address, uint16_t port, std::span<const uint8_t> datagram),
                              ::knx::config::callbackBytes(32)>;
    /// Sends one frame on a stream, wrapped for its session if it has one.
    using StreamSender = util::InplaceFunction<void(const StreamRoute& route, std::span<const uint8_t> frame),
                                               ::knx::config::callbackBytes(32)>;
    /// Whether a plain (unsecured) connection may be opened now: false while
    /// PID_SECURED_SERVICE_FAMILIES requires security for Device Management
    /// (03/08/09 §2.2.1.4.2).
    using PlainAccessCheck = util::InplaceFunction<bool(), ::knx::config::callbackBytes(32)>;
    /// Called, from the receive task, when a request is ready to be taken.
    using RequestNotifier = util::InplaceFunction<void(), ::knx::config::callbackBytes(32)>;
    /// Milliseconds, monotonic. One clock for both tasks: the receive task
    /// stamps activity and the stack task's poll() measures from it.
    using Clock = util::InplaceFunction<uint32_t(), ::knx::config::callbackBytes(16)>;

    DeviceManagementServer() = default;
    DeviceManagementServer(const DeviceManagementServer&) = delete;
    DeviceManagementServer& operator=(const DeviceManagementServer&) = delete;

    /// Set before the first datagram.
    void setDatagramSender(DatagramSender sender) { _send = std::move(sender); }
    void setStreamSender(StreamSender sender) { _streamSend = std::move(sender); }
    void setPlainAccessCheck(PlainAccessCheck check) { _plainAllowed = std::move(check); }
    void setRequestNotifier(RequestNotifier notifier) { _notify = std::move(notifier); }
    void setClock(Clock clock) { _clock = std::move(clock); }

    /// The device's own endpoint, the data endpoint every connection is given
    /// (03/08/03 §2.3.2: the "KNXnet/IP Device HPAI"). Kept current by the
    /// caller, as the address changes with DHCP.
    void setLocalEndpoint(IpAddress address, uint16_t port);

    /**
     * Handle a datagram received on the control endpoint. Returns false when
     * it is not Device Management (another service, or a connection request of
     * another type), for the caller to pass on.
     */
    bool handleDatagram(std::span<const uint8_t> datagram, IpAddress source, uint16_t sourcePort);

    /**
     * Handle a frame received on a stream, through @p route (inside a secure
     * session the frame as unwrapped). Returns false when it is not Device
     * Management.
     */
    bool handleStreamFrame(std::span<const uint8_t> frame, const StreamRoute& route);

    /// The secure session @p session on stream @p connection ended: its
    /// connections close without a word (03/08/09 §2.4.2).
    void closeSession(uint8_t connection, uint16_t session);
    /// The stream ended: every connection in it closes (03/08/02 §6.5.1.2).
    void closeStream(uint8_t connection);

    /// Run the timers: repetition of unacknowledged confirmations, and the
    /// end of connections that stopped sending heartbeats.
    void poll();

    /// The oldest cEMI request not yet taken, if any.
    bool takeRequest(Request& out);
    /// Send a cEMI confirmation on a connection; queued while another awaits
    /// its ACK. Fails when the connection has gone or its queue is full.
    util::Result<void> submitResponse(ChannelId channelId, std::span<const uint8_t> cemi);

    size_t activeConnectionCount() const;
    /// Whether a connection lives in stream @p connection.
    bool hasStreamConnection(uint8_t connection) const;
    bool hasPendingRequest() const;
    /// Close every connection, telling each client.
    void closeAll();

private:
    struct Outgoing {
        Cemi cemi{};
    };

    struct Connection {
        bool active{false};
        ChannelId channelId{ChannelId::invalid()};
        IpAddress remoteAddress{IpAddress(0)};
        control_packet::HpaiEndpoint controlEndpoint{};
        control_packet::HpaiEndpoint dataEndpoint{};
        bool stream{false};
        StreamRoute route{};
        uint8_t expectedRxSequence{0};
        uint8_t txSequence{0};
        uint32_t lastActivityMs{0};

        bool inFlight{false};
        Outgoing current{};
        uint32_t sentMs{0};
        uint8_t repetitions{0};
        std::array<Outgoing, kResponseQueueDepth> queue{};
        size_t queueHead{0};
        size_t queueCount{0};
    };

    uint32_t now() const;
    Connection* findConnection(uint8_t channelId);
    const Connection* findConnection(uint8_t channelId) const;

    void handleConnectRequest(std::span<const uint8_t> datagram, IpAddress source, uint16_t sourcePort,
                              const control_packet::ConnectRequest& request, uint32_t nowMs);
    bool handleConnectionState(std::span<const uint8_t> datagram, IpAddress source, uint16_t sourcePort,
                               uint32_t nowMs);
    bool handleDisconnect(std::span<const uint8_t> datagram, IpAddress source, uint16_t sourcePort);
    void handleConfigurationRequest(const control_packet::ConnectionHeaderFrame& frame, IpAddress source,
                                    uint32_t nowMs);
    void handleConfigurationAck(const control_packet::ConnectionHeaderFrame& frame, IpAddress source, uint32_t nowMs);

    void sendChannelStatus(NetIpServiceType serviceType,
                           const control_packet::HpaiEndpoint& destination, uint8_t channelId, uint8_t status);
    void sendAck(const Connection& connection, uint8_t sequence, uint8_t status);
    void transmitCurrent(Connection& connection, uint32_t nowMs);
    void startNext(Connection& connection, uint32_t nowMs);
    void terminate(Connection& connection, bool tellClient);
    void dropRequestsOf(ChannelId channelId);
    void sendTo(const control_packet::HpaiEndpoint& endpoint, std::span<const uint8_t> datagram);
    /// To the client's data endpoint, or down its stream.
    void sendData(const Connection& connection, std::span<const uint8_t> frame);
    void sendStream(const StreamRoute& route, std::span<const uint8_t> frame);
    Connection* openConnection();
    void queueRequest(Connection& connection, std::span<const uint8_t> cemi);
    void handleStreamConnect(const control_packet::ConnectRequest& request, const StreamRoute& route,
                             uint32_t nowMs);
    void handleStreamChannelRequest(std::span<const uint8_t> frame, NetIpServiceType service,
                                    const StreamRoute& route, uint32_t nowMs);

    mutable std::mutex _mutex;
    DatagramSender _send{};
    StreamSender _streamSend{};
    PlainAccessCheck _plainAllowed{};
    RequestNotifier _notify{};
    Clock _clock{};
    control_packet::HpaiEndpoint _localEndpoint{};

    std::array<Connection, kMaxConnections> _connections{};
    std::array<Request, kRequestQueueDepth> _requests{};
    size_t _requestHead{0};
    size_t _requestCount{0};

    DatagramBuffer<config::kUdpBufferSize> _txBuffer{};
};

} // namespace netip
} // namespace knx
