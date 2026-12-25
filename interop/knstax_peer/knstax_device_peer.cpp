// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

// Interop peer: a commissionable KNstaX device behind a KNstaX KNXnet/IP
// interface, for a commissioning tool to download over a tunnel.
//
//   tool ──KNXnet/IP tunnel──> TunnelingServerEndpoint + Tp1IpInterfaceBridge
//                                  │ frames (no timing, no collisions)
//                                  ▼
//                              the device of device_peer_product.hpp, on a
//                              MockTp1Physical, through the full stack
//
// The device is the real commissioned-product runtime: its load state
// machines, segments, tables and parameter image are what a product ships.
// A_Restart restarts it in process from what it persisted, so a test sees
// whether the download survives a restart, as it would on hardware.
//
// Output, one line per event, for the test to wait on:
//   READY / CONNECTED / RESTART / OPERATIONAL
//   PARAMS startup=2 mode=0 cyclic=0 every=60 setpoint=21.0
//   RELAY on=1                 (a group write reached the Relay object)
//   SETPOINT value=22.5
//   TOOL_TX <hex frame>        (with --trace: every frame from the tool)
//   DEVICE_TX <hex frame>      (with --trace: every frame from the device)

#include "device_peer_product.hpp"

#include "knx/bau/bau.hpp"
#include "knx/datalink/frame_codec.hpp"
#include "knx/datalink/tp1_data_link_layer.hpp"
#include "knx/netip/tunneling_server_endpoint.hpp"
#include "knx/network/tp1_ip_interface_bridge.hpp"
#include "knx/physical/null_tp1_medium_backend.hpp"
#include "knx/physical/tp1_mac_physical.hpp"
#include "knx/platform/linux_platform.hpp"
#include "knx/testing/mock_tp1_physical.hpp"

#include <array>
#include <chrono>
#include <cstdio>
#include <iomanip>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using namespace knx;
using device_peer::Mode;
using device_peer::P;
using device_peer::Port;

namespace {

uint64_t steadyNowMs()
{
    using clock = std::chrono::steady_clock;
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(clock::now().time_since_epoch()).count());
}

bool parseIndividualAddress(const std::string& s, IndividualAddress& out)
{
    int a = 0, b = 0, c = 0;
    if (std::sscanf(s.c_str(), "%d.%d.%d", &a, &b, &c) != 3) {
        return false;
    }
    out = IndividualAddress(static_cast<uint8_t>(a), static_cast<uint8_t>(b), static_cast<uint8_t>(c));
    return true;
}

std::string hex(std::span<const uint8_t> bytes)
{
    std::ostringstream out;
    for (const auto b : bytes) {
        out << std::hex << std::setw(2) << std::setfill('0') << static_cast<unsigned>(b);
    }
    return out.str();
}

/// A_Restart must not end the process: record it, and restart the device in the loop.
class PeerPlatform final : public platform::LinuxPlatform {
public:
    void restart() override { restartRequested = true; }
    bool restartRequested{false};
};

/// The TP1 line of the interface: what the tool sends goes to the device's
/// physical layer, and the device's frames come back through receive().
class LoopbackLine final : public datalink::Tp1DataLinkLayer {
public:
    LoopbackLine(platform::TaskingPlatform& platform, physical::Tp1MacPhysical& physical,
                 testing::MockTp1Physical*& device, bool trace)
        : datalink::Tp1DataLinkLayer(platform, physical)
        , device_(device)
        , trace_(trace)
    {
    }

    util::Result<void> init(const IndividualAddress&) override { return util::Result<void>::ok(); }
    void close() override {}
    bool isOpen() const override { return true; }

    util::Result<void> beginTransmit(const datalink::LDataFrame& frame) override
    {
        std::array<uint8_t, datalink::LDataFrame::MAX_FRAME_SIZE + 8u> buffer{};
        auto encoded = datalink::FrameCodec::encodeFrame(frame, buffer);
        if (encoded.isError()) {
            return encoded.error();
        }
        const auto wire = std::span<const uint8_t>(buffer.data(), encoded.value());
        if (trace_) {
            std::cout << "TOOL_TX " << hex(wire) << "\n";
        }
        if (device_ != nullptr) {   // null while the device restarts: the frame is lost, as on a bus
            device_->injectFrame(wire);
        }
        pending_ = true;
        return util::Result<void>::ok();
    }

    util::Result<TxProgressState> pollTransmit() override
    {
        if (!pending_) {
            return util::ErrorCode::OperationNotReady;
        }
        pending_ = false;
        return TxProgressState::Success;
    }

    void setReceiveCallback(datalink::LDataCallback callback) override { rx_ = std::move(callback); }

    /// Hand the device's transmissions to the interface.
    void drainDevice()
    {
        if (device_ == nullptr) {
            return;
        }
        std::vector<uint8_t> wire;
        while (device_->tryGetSentFrame(wire)) {
            if (trace_) {
                std::cout << "DEVICE_TX " << hex(wire) << "\n";
            }
            datalink::LDataFrame frame;
            if (datalink::FrameCodec::decodeFrame(wire, frame).isOk() && rx_) {
                rx_(frame);
            }
        }
    }

private:
    testing::MockTp1Physical*& device_;
    bool trace_;
    bool pending_{false};
    datalink::LDataCallback rx_{};
};

struct DeviceState {
    bool relay{false};
    bool publishRelay{false};
    float setpoint{0.0f};
};

template <typename View>
void printParameters(View parameters)
{
    const auto block = parameters.template block<P>();
    std::ostringstream line;
    line << "PARAMS startup=" << static_cast<unsigned>(block.template get<P::StartupDelayS>())
         << " mode=" << static_cast<unsigned>(block.template get<P::RelayMode>())
         << " cyclic=" << (block.template get<P::SendStateCyclically>() ? 1 : 0)
         << " every=" << block.template get<P::StateCycleS>()
         << " setpoint=" << std::fixed << std::setprecision(1) << static_cast<float>(block.template get<P::DefaultSetpoint>());
    std::cout << line.str() << "\n";
}

auto startDevice(PeerPlatform& platform, IndividualAddress address, DeviceState& state,
                 testing::MockTp1Physical*& physicalOut)
{
    auto physical = std::make_unique<testing::MockTp1Physical>();
    physicalOut = physical.get();
    auto stackPort = bau::detail::createTp1MockTestStackPort(platform, std::move(physical));

    product::CommissionedProductOptions options{};
    // The address the device starts with; a download keeps it, a programmed
    // individual address replaces it.
    options.standaloneDemoIndividualAddress = address;

    const auto& product = device_peer::kProduct;
    return product::startCommissionedProduct(
        platform, product,
        product::makeCommissionedBindings(product)
            .onCommand<Port::Relay>([&state](bool on) {
                state.relay = on;
                state.publishRelay = true;
                std::cout << "RELAY on=" << (on ? 1 : 0) << "\n";
            })
            .provideState<Port::RelayState>([&state] { return state.relay; })
            .onStateWrite<Port::Setpoint>([&state](float value) {
                state.setpoint = value;
                std::cout << "SETPOINT value=" << std::fixed << std::setprecision(1) << value << "\n";
            })
            .provideState<Port::Setpoint>([&state] { return state.setpoint; })
            .onParametersChanged([](auto parameters) {
                printParameters(parameters);
            })
            .onLifecycleChanged([](product::DeviceLifecycleState s) {
                if (s == product::DeviceLifecycleState::Operational) {
                    std::cout << "OPERATIONAL\n";
                }
            }),
        std::move(stackPort), std::move(options));
}

} // namespace

int main(int argc, char** argv)
{
    std::cout.setf(std::ios::unitbuf);

    uint16_t port = 3671;
    std::vector<IndividualAddress> tunnels;
    IndividualAddress deviceAddress(1, 1, 20);
    uint32_t timeoutMs = 60000;
    bool trace = false;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        const auto next = [&]() -> std::string { return (i + 1 < argc) ? std::string(argv[++i]) : std::string(); };
        if (arg == "--port") {
            port = static_cast<uint16_t>(std::stoul(next()));
        } else if (arg == "--tunnel") {
            IndividualAddress address(0);
            if (!parseIndividualAddress(next(), address)) {
                std::cerr << "Invalid --tunnel\n";
                return 2;
            }
            tunnels.push_back(address);
        } else if (arg == "--device") {
            if (!parseIndividualAddress(next(), deviceAddress)) {
                std::cerr << "Invalid --device\n";
                return 2;
            }
        } else if (arg == "--timeout-ms") {
            timeoutMs = static_cast<uint32_t>(std::stoul(next()));
        } else if (arg == "--trace") {
            trace = true;
        } else {
            std::cerr << "Unknown argument: " << arg << "\n";
            return 2;
        }
    }
    if (tunnels.empty()) {
        tunnels = {IndividualAddress(1, 1, 10), IndividualAddress(1, 1, 11)};
    }

    PeerPlatform platform;
    auto* net = platform.network();
    if (net == nullptr || net->init().isError()) {
        std::cerr << "Failed to init LinuxPlatform network interface\n";
        return 3;
    }

    DeviceState state;
    testing::MockTp1Physical* devicePhysical = nullptr;
    auto started = startDevice(platform, deviceAddress, state, devicePhysical);
    if (started.isError()) {
        std::cerr << "Device start failed: " << static_cast<int>(started.error()) << "\n";
        return 6;
    }
    auto device = std::move(started.value());
    printParameters(device->parameters());

    physical::Tp1MacPhysical mac(std::make_unique<physical::NullTp1MediumBackend>());
    LoopbackLine line(platform, mac, devicePhysical, trace);
    (void)line.init(IndividualAddress(1, 1, 0));

    netip::TunnelingServerEndpoint server;
    server.setTimingPlatform(&platform);
    auto openResult = server.open(*net, netip::TunnelingServerEndpoint::Options{
                                            .port = NetIpPort(port),
                                            .tunnelAddresses = tunnels,
                                            .dataEndpointAddress = IpAddress::fromOctets(127, 0, 0, 1),
                                        });
    if (openResult.isError()) {
        std::cerr << "Tunnelling server open failed: " << static_cast<int>(openResult.error()) << "\n";
        return 4;
    }

    network::Tp1IpInterfaceBridge bridge(line, server);
    if (bridge.init().isError()) {
        std::cerr << "Bridge init failed\n";
        return 5;
    }

    std::cout << "READY\n";

    const uint64_t start = steadyNowMs();
    bool connected = false;
    while (steadyNowMs() - start < timeoutMs) {
        (void)server.poll(1);
        bridge.poll();
        device->loop();
        line.drainDevice();

        if (!connected && server.activeChannelCount() > 0) {
            connected = true;
            std::cout << "CONNECTED\n";
        }
        if (state.publishRelay) {
            state.publishRelay = false;
            (void)device->publish<Port::RelayState>(state.relay);
        }
        if (platform.restartRequested) {
            platform.restartRequested = false;
            std::cout << "RESTART\n";
            // restart() does not return on hardware: what the device had sent is out
            // (drained above), and a frame it has not looked at yet is lost. A tool
            // checks that nothing answers on the old connection.
            device.reset();
            devicePhysical = nullptr;
            state = DeviceState{};
            auto restarted = startDevice(platform, deviceAddress, state, devicePhysical);
            if (restarted.isError()) {
                std::cerr << "Device restart failed: " << static_cast<int>(restarted.error()) << "\n";
                return 7;
            }
            device = std::move(restarted.value());
            printParameters(device->parameters());
        }
    }

    const auto stats = bridge.statistics();
    std::cout << "STATS ip_to_tp1=" << stats.ipToTp1Forwarded << " tp1_to_ip=" << stats.tp1ToIpForwarded << "\n";
    bridge.close();
    server.close();
    return 0;
}
