// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

// The octet stream of a TP-UART2, with errors, gaps and answers nobody asked
// for, through the MAC and data link layers.

#include "fuzz_support.hpp"

#include "knx/datalink/frame_codec.hpp"
#include "knx/datalink/tp1_data_link_layer.hpp"
#include "knx/physical/tp1_mac_physical.hpp"
#include "knx/physical/tpuart_medium_backend.hpp"
#include "knx/physical/uart_hal_virtual.hpp"

using namespace knx;

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    fuzz::Input in(data, size);
    fuzz::Platform platform;
    physical::UartHalVirtual uart;
    // A chip that answers a reset at once, and otherwise says what the input says.
    uart.setTxListener(
        [](void* context) {
            auto& port = *static_cast<physical::UartHalVirtual*>(context);
            for (const uint8_t octet : port.transmitAll()) {
                if (octet == 0x01u) (void)port.deliverRx(0x03u);
            }
        },
        &uart);
    knx_uart_hal_t hal{};
    uart.bind(hal, {.reset = false, .save = true, .saveEdge = true});

    physical::Tp1MacPhysical mac(std::make_unique<physical::TpUartMediumBackend>(hal, platform.stack(), physical::TpUartConfig{}));
    mac.setTimingPlatform(&platform.stack());
    auto config = datalink::Tp1DataLinkConfig::defaults();
    config.enableRxTask = false;
    datalink::Tp1DataLinkLayer link(platform.stack(), mac, config);
    size_t delivered = 0;
    link.setReceiveCallback([&delivered](const datalink::LDataFrame& frame) {
        FUZZ_CHECK(frame.isValid());
        ++delivered;
    });
    if (link.init(IndividualAddress(0x110A)).isError()) return 0;
    (void)link.addGroupAddress(GroupAddress(0x0801));

    const auto advance = [&](uint32_t us) {
        uart.advanceUs(us);
        platform.advanceMs(us / 1000u);
    };
    for (int step = 0; step < 200 && !in.empty(); ++step) {
        const uint8_t op = in.u8();
        switch (op & 7u) {
            case 0:
            case 1:
            case 2: {  // octets back to back; op 2 gives them a right checksum
                auto octets = in.message();
                if ((op & 7u) == 2u && !octets.empty()) {
                    octets.back() = datalink::FrameCodec::calculateChecksum(
                        std::span<const uint8_t>(octets).first(octets.size() - 1));
                }
                for (const uint8_t octet : octets) {
                    advance(573u);
                    (void)uart.deliverRx(octet);
                }
                break;
            }
            case 3:
                (void)uart.deliverRx(in.u8(), in.u8());
                break;
            case 4:
                advance(100u * (op >> 3));
                break;
            case 5:
                advance(100'000u * (op >> 3));
                break;
            case 6: {
                datalink::LDataFrame frame;
                frame.source = IndividualAddress(0x110A);
                frame.destination = GroupAddress(0x0801);
                const std::array<uint8_t, 2> tpdu{0x00, 0x81};
                frame.tpdu.assign(tpdu);
                (void)link.beginTransmit(frame);
                break;
            }
            default:
                uart.setSave((op & 8u) != 0u);
                break;
        }
        (void)link.pollTransmit();
        (void)link.processRxAvailable(0);
    }
    link.close();
    return 0;
}
