// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

// The network side of a KNX IP device, wired as CommissionedProductRuntime
// wires it: the routing socket with discovery and Device Management, and the
// TCP port with KNXnet/IP Secure sessions.

#include "fuzz_support.hpp"
#include "scripted_network.hpp"

#include "knx/netip/core_server_responder.hpp"
#include "knx/netip/device_management_server.hpp"
#include "knx/physical/ip_routing_physical.hpp"
#if KNX_SECURE_ENABLED
#include "knx/netip/ip_secure/secure_session_server.hpp"
#include "knx/netip/tcp_server_endpoint.hpp"
#endif

using namespace knx;
using netip::DeviceManagementServer;

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    fuzz::Input in(data, size);
    fuzz::Platform platform;
    fuzz::Wire wire;
    fuzz::ScriptedNetwork network(wire);
    const uint8_t setup = in.u8();

    DeviceManagementServer management;
    management.setClock([&platform] { return platform.nowMs(); });
    management.setPlainAccessCheck([setup] { return (setup & 1u) == 0u; });
    management.setLocalEndpoint(network.ipAddress(), 3671);
    management.setDatagramSender([](IpAddress, uint16_t, std::span<const uint8_t>) {});
    management.setStreamSender([](const DeviceManagementServer::StreamRoute&, std::span<const uint8_t>) {});

    physical::IpRoutingPhysical routing;
    routing.setNetworkInterface(&network);
    routing.setTimingPlatform(&platform.stack());
    routing.setMulticast(IpAddress::fromOctets(224, 0, 23, 12), NetIpPort(3671));
    routing.setRandomSource([&platform](std::span<uint8_t> out) { platform.stack().randomBytes(out); });
    const std::array<netip::ServiceFamilySupport, 3> families{{{2, 2}, {3, 2}, {5, 2}}};
    routing.setCoreDiscovery([] { return netip::CoreDeviceDescription{}; }, families);
    routing.setDeviceManagementServer(&management);
#if KNX_SECURE_ENABLED
    if (setup & 2u) {
        (void)routing.applySecureRouting(std::vector<uint8_t>(16, 0x5A));
    }
#endif
    if (routing.init().isError()) return 0;

    std::array<std::shared_ptr<fuzz::Stream>, 2> streams;
#if KNX_SECURE_ENABLED
    using netip::ip_secure::SecureSession;
    using netip::ip_secure::SecureSessionServer;
    SecureSessionServer sessions;
    netip::TcpServerEndpoint tcp;  // destroyed first: closing its connections calls the others
    sessions.setClock([&platform] { return platform.nowMs(); });
    sessions.setRandomSource([&platform](std::span<uint8_t> out) { platform.stack().randomBytes(out); });
    sessions.setDeviceAuthenticationCodeSource([](SecureSession::DeviceAuthenticationCode& code) {
        code.fill(0x11);
        return true;
    });
    sessions.setPasswordHashSource([](uint8_t user, SecureSession::UserPasswordKey& hash) {
        hash.fill(0x22);
        return user == SecureSessionServer::kManagementUser;
    });
    sessions.setFrameSender([&tcp](uint8_t connection, std::span<const uint8_t> frame) { return tcp.send(connection, frame); });
    sessions.setFrameHandler([&management](const SecureSessionServer::SessionContext& c, std::span<const uint8_t> frame) {
        (void)management.handleStreamFrame(frame, {c.connection, c.sessionId.value(), c.userId.value()});
    });
    sessions.setSessionClosedHandler([&management](const SecureSessionServer::SessionContext& c) {
        management.closeSession(c.connection, c.sessionId.value());
    });
    tcp.setClock([&platform] { return platform.nowMs(); });
    tcp.setFrameHandler([&](uint8_t connection, std::span<const uint8_t> frame) {
        if (!sessions.handleFrame(connection, frame)) {
            (void)management.handleStreamFrame(frame, {connection, 0, 0});
        }
    });
    tcp.setClosedHandler([&](uint8_t connection) {
        sessions.connectionClosed(connection);
        management.closeStream(connection);
    });
    tcp.setInUseQuery([&](uint8_t connection) {
        return sessions.hasSessionOn(connection) || management.hasStreamConnection(connection);
    });
    FUZZ_CHECK(tcp.open(network.createTcpListener(), 3671).isOk());
#endif

    for (int step = 0; step < 64 && !in.empty(); ++step) {
        const uint8_t op = in.u8();
        auto& stream = streams[(op >> 3) & 1u];
        switch (op & 7u) {
            case 0:
            case 1:
                wire.datagrams.push_back({in.message(), static_cast<uint16_t>(3671 + (op >> 6))});
                break;
            case 2:
            case 3: {
                if (!stream) {
                    stream = std::make_shared<fuzz::Stream>();
                    wire.connecting.push_back(stream);
                }
                const auto octets = in.message();
                stream->toServer.insert(stream->toServer.end(), octets.begin(), octets.end());
                break;
            }
            case 4:
                if (stream) stream->clientClosed = true;
                stream.reset();
                break;
            case 5:
                platform.advanceMs(500u * (op >> 3));
                break;
            case 6: {  // the frame inside an authenticated session
                const auto frame = in.message();
                (void)management.handleStreamFrame(frame, {static_cast<uint8_t>((op >> 3) & 1u), 1, 1});
                break;
            }
            default: {
                DeviceManagementServer::Request request;
                if (management.takeRequest(request)) {
                    (void)management.submitResponse(request.channelId, in.message());
                }
                break;
            }
        }
        (void)routing.beginReceive(0);
        for (int i = 0; i < 4; ++i) {
            const auto progress = routing.pollReceive();
            if (progress.isError()) break;
            if (progress.value() == util::OperationProgressState::Success) (void)routing.receivedFrameView();
        }
        management.poll();
#if KNX_SECURE_ENABLED
        tcp.poll();
        sessions.poll();
#endif
    }
    routing.close();
    return 0;
}
