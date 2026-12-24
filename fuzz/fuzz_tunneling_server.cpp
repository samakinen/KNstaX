// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

// The tunnelling server of a KNXnet/IP interface (03/08/04) on its UDP port.

#include "fuzz_support.hpp"
#include "scripted_network.hpp"

#include "knx/datalink/tp1_data_link_layer.hpp"
#include "knx/netip/cemi.hpp"
#include "knx/netip/tunneling_server_endpoint.hpp"

using namespace knx;

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    fuzz::Input in(data, size);
    fuzz::Platform platform;
    fuzz::Wire wire;
    fuzz::ScriptedNetwork network(wire);

    netip::TunnelingServerEndpoint server;
    server.setTimingPlatform(&platform.stack());
    server.setReceiveCallback([](ChannelId, std::span<const uint8_t> cemi) {
        datalink::LDataFrame frame;
        uint8_t code = 0;
        (void)netip::decodeCemiLData(cemi, frame, code);
    });
    netip::TunnelingServerEndpoint::Options options{};
    options.tunnelAddresses = {IndividualAddress(1, 1, 10), IndividualAddress(1, 1, 11)};
    FUZZ_CHECK(server.open(network, options).isOk());

    for (int step = 0; step < 64 && !in.empty(); ++step) {
        const uint8_t op = in.u8();
        switch (op & 3u) {
            case 0:
            case 1:
                wire.datagrams.push_back({in.message(), static_cast<uint16_t>(3671 + (op >> 6))});
                break;
            case 2:
                (void)server.sendCemiToAll(in.message());
                break;
            default:
                platform.advanceMs(250u * (op >> 2));
                break;
        }
        (void)server.poll(0);
        FUZZ_CHECK(server.activeChannelCount() <= options.tunnelAddresses.size());
    }
    server.close();
    return 0;
}
