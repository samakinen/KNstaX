// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

// Every stateless KNXnet/IP decoder on one datagram: what a server or a
// gateway may send the client role included (03/08/02 to 03/08/09).

#include "fuzz_support.hpp"

#include "knx/netip/control_packet_codec.hpp"
#include "knx/netip/core_discovery_codec.hpp"
#include "knx/netip/device_management_codec.hpp"
#include "knx/netip/gateway_discovery_codec.hpp"
#include "knx/netip/header_codec.hpp"
#include "knx/netip/routing.hpp"
#if KNX_SECURE_ENABLED
#include "knx/netip/ip_secure/secure_session.hpp"
#include "knx/netip/ip_secure/secure_wrapper.hpp"
#endif

using namespace knx::netip;

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    const std::span<const uint8_t> datagram(data, size);
    using control_packet::Codec;

    KnxNetIpHeader header;
    (void)KnxNetIpCodec::decodeHeader(datagram, header);
    (void)RoutingCodec::decodeHeader(datagram, header);

    for (const auto service : {control_packet::kServiceConnectionResponse, control_packet::kServiceConnectionStateResponse,
                               control_packet::kServiceDisconnectResponse}) {
        (void)Codec::decodeChannelStatusResponse(datagram, service);
    }
    (void)Codec::decodeConnectRequest(datagram);
    (void)Codec::decodeConnectResponse(datagram);
    (void)Codec::decodeTunnelingAck(datagram);
    if (const auto request = Codec::decodeTunnelingRequest(datagram); request.isOk()) {
        FUZZ_CHECK(request.value().cemi.size() + 10u <= size);
    }
    for (const auto service : {control_packet::kServiceConnectionStateRequest, control_packet::kServiceDisconnectRequest}) {
        (void)Codec::decodeChannelEndpointRequest(datagram, service);
    }
    for (const auto service : {control_packet::kServiceDeviceConfigurationRequest,
                               control_packet::kServiceDeviceConfigurationAck}) {
        (void)Codec::decodeConnectionHeaderFrame(datagram, service);
    }

    for (const auto service : {control_packet::kServiceSearchRequest, control_packet::kServiceDescriptionRequest,
                               CoreDiscoveryCodec::kServiceSearchRequestExtended}) {
        (void)CoreDiscoveryCodec::parseReturnEndpoint(datagram, service);
    }
    GatewayInfo gateway{};
    (void)GatewayDiscoveryCodec::parseSearchResponse(datagram, gateway);
    gateway = GatewayInfo{};
    (void)GatewayDiscoveryCodec::parseDescriptionResponse(datagram, gateway);

    if (const auto cemi = RoutingCodec::decodeRoutingIndication(datagram); cemi.isOk()) {
        FUZZ_CHECK(cemi.value().size() + KnxNetIpCodec::kHeaderLen <= size);
    }
    (void)RoutingCodec::decodeRoutingSystemBroadcast(datagram);
    RoutingLostMessageInfo lost{};
    (void)RoutingCodec::decodeRoutingLostMessage(datagram, lost);
    RoutingBusyInfo busy{};
    (void)RoutingCodec::decodeRoutingBusy(datagram, busy);

#if KNX_IP_TUNNELING
    (void)device_management::decodePropertyReadConfirmation(datagram);
    (void)device_management::decodePropertyWriteConfirmation(datagram);
#endif

#if KNX_SECURE_ENABLED
    using ip_secure::SecureSession;
    using ip_secure::SecureWrapper;
    SecureSession::SessionResponse response{};
    (void)SecureSession::decodeSessionResponse(datagram, response);
    uint8_t status = 0;
    (void)SecureSession::decodeSessionStatus(datagram, status);

    const SecureWrapper::Key key{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    std::vector<uint8_t> plain(size);
    (void)SecureWrapper::unwrapAndVerify(key, knx::SessionId(1), datagram, plain);

    // The other direction with the same octets as the inner frame.
    std::vector<uint8_t> wrapped(size + 64u);
    const auto length = SecureWrapper::wrap(key, knx::SessionId(1), {}, {}, {}, {0, 0, 0xFF, 0}, datagram, wrapped);
    if (length.isOk()) {
        wrapped.resize(length.value());
        std::vector<uint8_t> unwrapped(size);
        const auto inner = SecureWrapper::unwrapAndVerify(key, knx::SessionId(1), wrapped, unwrapped);
        FUZZ_CHECK(inner.isOk() && inner.value() == size);
        FUZZ_CHECK(std::equal(unwrapped.begin(), unwrapped.end(), datagram.begin()));
    }
#endif
    return 0;
}
