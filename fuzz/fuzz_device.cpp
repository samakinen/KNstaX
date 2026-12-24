// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

// A whole commissioned product on the bus: group communication, the transport
// layer, the management services of an ETS download, Data Secure's
// unauthenticated part, and restarts from what the device stored.

#include "fuzz_support.hpp"

#include "../interop/knstax_peer/device_peer_product.hpp"

#include "knx/bau/bau.hpp"
#include "knx/datalink/frame_codec.hpp"
#include "knx/objects/flash_hal_virtual.hpp"
#include "knx/objects/flash_log.hpp"
#include "knx/objects/flash_log_persistence.hpp"
#include "knx/testing/mock_tp1_physical.hpp"

#include <memory>

using namespace knx;
using device_peer::Port;

namespace {

constexpr uint16_t kDevice = 0x1114;  // 1.1.20
constexpr uint16_t kTool = 0x1101;    // 1.1.1

objects::FlashLog* g_flash = nullptr;

std::unique_ptr<objects::ObjectPersistence> makePersistence()
{
    return std::make_unique<objects::FlashLogPersistence>(*g_flash);
}

class Bus {
public:
    Bus(uint8_t setup, objects::FlashLog& flash) : _setup(setup), _flash(flash) { start(); }

    /// @return false when the device did not start
    bool running() const { return _device != nullptr; }

    void send(const datalink::LDataFrame& frame)
    {
        std::array<uint8_t, datalink::LDataFrame::MAX_FRAME_SIZE + 8u> buffer{};
        const auto encoded = datalink::FrameCodec::encodeFrame(frame, buffer);
        if (encoded.isOk()) sendRaw(std::span<const uint8_t>(buffer).first(encoded.value()));
    }

    void sendRaw(std::span<const uint8_t> wire)
    {
        // The device may handle the frame right here, a restart included.
        untilRestart([&] {
            _physical->injectFrame(wire);
            run(true);
        });
    }

    void toDevice(std::span<const uint8_t> tpdu, uint16_t source)
    {
        if (tpdu.empty() || tpdu.size() > datalink::LDataFrame::MAX_FRAME_SIZE) return;
        datalink::LDataFrame frame;
        frame.source = IndividualAddress(source);
        frame.destination = GroupAddress(kDevice);
        frame.destinationType = AddressType::Individual;
        frame.priority = Priority::System;
        frame.tpdu.assign(tpdu);
        send(frame);
    }

    /// Run the device; as the tool, acknowledge what it sends on the connection.
    void pump(bool acknowledge)
    {
        untilRestart([&] { run(acknowledge); });
    }

    void advanceMs(uint32_t ms) { _platform.advanceMs(ms); }
    void publish(bool on)
    {
        untilRestart([&] { (void)_device->publish<Port::RelayState>(on); });
    }

private:
    template <typename Work>
    void untilRestart(Work&& work)
    {
        try {
            work();
        } catch (const fuzz::Restart&) {
            _device.reset();
            start();
        }
    }

    void run(bool acknowledge)
    {
        for (int i = 0; i < 4 && _device; ++i) {
            _platform.advanceMs(1);
            _device->loop();
            (void)_flash.service();
            std::vector<uint8_t> wire;
            while (_physical->tryGetSentFrame(wire)) {
                datalink::LDataFrame sent;
                FUZZ_CHECK(datalink::FrameCodec::decodeFrame(wire, sent).isOk());
                const bool numbered = !sent.tpdu.empty() && (sent.tpdu[0] & 0xC0u) == 0x40u;
                if (acknowledge && numbered && sent.destinationType == AddressType::Individual) {
                    const std::array<uint8_t, 1> ack{static_cast<uint8_t>(0xC2u | (sent.tpdu[0] & 0x3Cu))};
                    datalink::LDataFrame reply;
                    reply.source = IndividualAddress(sent.destination.raw);
                    reply.destination = GroupAddress(sent.source.raw);
                    reply.destinationType = AddressType::Individual;
                    reply.tpdu.assign(ack);
                    std::array<uint8_t, 16> buffer{};
                    const auto encoded = datalink::FrameCodec::encodeFrame(reply, buffer);
                    if (encoded.isOk()) _physical->injectFrame(std::span<const uint8_t>(buffer).first(encoded.value()));
                }
            }
        }
    }

    auto bindings()
    {
        return product::makeCommissionedBindings(device_peer::kProduct)
            .onCommand<Port::Relay>([this](bool on) { _relay = on; })
            .provideState<Port::RelayState>([this] { return _relay; })
            .onStateWrite<Port::Setpoint>([this](float value) { _setpoint = value; })
            .provideState<Port::Setpoint>([this] { return _setpoint; });
    }

    void start()
    {
        auto physical = std::make_unique<testing::MockTp1Physical>();
        physical->setPolledReceive(true);
        _physical = physical.get();
        product::CommissionedProductOptions options{};
        options.standaloneDemoIndividualAddress = IndividualAddress(kDevice);
        options.startInProgrammingMode = (_setup & 1u) != 0u;
#if KNX_SECURE_ENABLED
        if (_setup & 2u) {
            options.secure.factoryToolKey = std::array<uint8_t, 16>{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
        }
        options.secure.securityModeAtFactoryReset = (_setup & 4u) != 0u;
#endif
        auto started = product::startCommissionedProduct(
            _platform.stack(), device_peer::kProduct, bindings(),
            bau::detail::createTp1MockTestStackPort(_platform.stack(), std::move(physical)), std::move(options));
        if (started.isOk()) _device = std::move(started.value());
    }

    using Device = product::CommissionedProductHandle<std::remove_cvref_t<decltype(device_peer::kProduct)>>;

    uint8_t _setup;
    objects::FlashLog& _flash;
    fuzz::Platform _platform;
    testing::MockTp1Physical* _physical{nullptr};
    bool _relay{false};
    float _setpoint{0.0f};
    Device _device;
};

} // namespace

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    fuzz::Input in(data, size);
    const uint8_t setup = in.u8();

    objects::FlashHalVirtual hal({0u, 1024u, 32u, 2u});
    objects::FlashLog flash(hal.hal());
    FUZZ_CHECK(flash.mount().isOk());
    g_flash = &flash;
    objects::setPersistenceFactory(&makePersistence);

    Bus bus(setup, flash);
    FUZZ_CHECK(bus.running());

    uint8_t sequence = 0;  // of the tool's next T_Data_Connected
    for (int step = 0; step < 48 && !in.empty() && bus.running(); ++step) {
        const uint8_t op = in.u8();
        const uint16_t source = static_cast<uint16_t>(kTool + ((op >> 3) & 1u));
        switch (op & 7u) {
            case 0:
            case 1: {  // to the device, numbered as a well-behaved tool numbers it
                auto tpdu = in.message();
                if (!tpdu.empty()) {
                    if (tpdu[0] == 0x80u) sequence = 0;
                    if ((tpdu[0] & 0xC0u) == 0x40u) {
                        tpdu[0] = static_cast<uint8_t>((tpdu[0] & 0xC3u) | ((sequence++ & 0x0Fu) << 2));
                    }
                }
                bus.toDevice(tpdu, source);
                break;
            }
            case 2:  // to the device, exactly as given
                bus.toDevice(in.message(), source);
                break;
            case 3: {  // group address or broadcast
                datalink::LDataFrame frame;
                frame.source = IndividualAddress(source);
                frame.destination = GroupAddress(in.u16());
                frame.priority = static_cast<Priority>((op >> 4) & 3u);
                const auto tpdu = in.message();
                if (tpdu.size() > datalink::LDataFrame::MAX_FRAME_SIZE) break;
                frame.tpdu.assign(tpdu);
                bus.send(frame);
                break;
            }
            case 4: {  // any octets with a right checksum
                auto wire = in.message();
                if (!wire.empty()) {
                    wire.back() = datalink::FrameCodec::calculateChecksum(
                        std::span<const uint8_t>(wire).first(wire.size() - 1));
                }
                bus.sendRaw(wire);
                break;
            }
            case 5:
                bus.advanceMs(200u * (op >> 3));
                bus.pump(false);
                break;
            case 6:
                bus.publish((op & 8u) != 0u);
                bus.pump(true);
                break;
            default:
                bus.pump(false);
                break;
        }
    }
    return 0;
}
