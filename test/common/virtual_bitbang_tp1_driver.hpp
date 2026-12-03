// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

#pragma once

// A TP1 bit-bang driver on the virtual bus: the portable timer-ISR core
// (BitBangDriverTimerIsr) bound to TimerGpioHalVirtualBus, with the message
// shared message pump (BitBangEventPump) in front of it, as on the target. Everything above it --
// Tp1MacPhysical, the data link layer, a whole stack port -- is the production
// code, so a test built on it exercises the TP1 path down to the bit cells.
// Shared by the data-link conformance test and the Data Secure end-to-end test.

#include "virtual_tp1_test_scheduler.hpp"

#include "knx/physical/bitbang_driver_interface.hpp"
#include "knx/physical/bitbang_driver_timer_isr.hpp"
#include "knx/physical/bitbang_event_pump.hpp"
#include "knx/physical/bitbang_driver_tp1_interface.hpp"
#include "knx/physical/timer_gpio_hal_virtual.hpp"
#include "knx/physical/tp1_ack_utils.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <span>
#include <string>
#include <vector>

namespace knx {
namespace testsupport {

// The driver is written against the physical layer's vocabulary throughout.
using namespace knx::physical;

class VirtualBitBangTp1Driver : public BitBangDriverInterface,
                                public BitBangDriverTp1Interface,
                                public VirtualTp1SentFrameSource {
public:
    explicit VirtualBitBangTp1Driver(TimerGpioHalVirtualBus& bus)
        : _bus(bus)
    {
    }

    util::Result<void> init(const BitBangConfig& config) override {
        if (_initialized) {
            return util::Result<void>::ok();
        }

        _config = config;
        _hal = {};
        if (!_bus.bind(_hal)) {
            return util::ErrorCode::OperationFailed;
        }
        if (!_core.init(_hal, _config)) {
            return util::ErrorCode::OperationFailed;
        }

        _pump.reset(DriverState::Idle);
        _pump.setObservedDroppedCount(_core.droppedMessageCount());
        _initialized = true;
        _sentFrames.clear();
        return util::Result<void>::ok();
    }

    void close() override {
        if (_initialized) {
            _core.shutdown();
        }
        _initialized = false;
        _pump.reset(DriverState::Uninitialized);
    }

    util::Result<void> send(std::span<const uint8_t> frame) override {
        if (!_initialized) {
            return util::ErrorCode::NotInitialized;
        }
        if (frame.empty()) {
            return util::ErrorCode::InvalidParameter;
        }
        if (_busMonitorMode) {
            return util::ErrorCode::OperationNotSupported;
        }

        _pump.clearCollision();
        _pump.setState(DriverState::Transmitting);
        if (!_core.send(frame)) {
            _pump.setState(DriverState::Idle);
            return util::ErrorCode::Busy;
        }

        {
            std::lock_guard<std::mutex> lock(_sentFramesMutex);
            _sentFrames.emplace_back(frame.begin(), frame.end());
        }
        return util::Result<void>::ok();
    }

    void setRxCallback(RxCallback callback, void* context) override {
        _pump.setRxCallback(std::move(callback), context);
    }

    void setQueueNotifyCallback(QueueNotifyCallback callback, void* context) override {
        if (_callLog != nullptr) {
            _callLog->push_back(callback == nullptr ? "notify-cleared" : "notify-set");
        }
        // As BitBangDriverTimerIsrEspIdf: the ISR core wakes the data link RX
        // task when it queues a message. Without it an RX task on a
        // VirtualPlatform fibre would only look at the bus on its 10 s poll.
        _core.setQueueNotifyCallback(callback, context);
    }

    /// Order-of-teardown probe for Tp1DataLinkLayer::close().
    void setCallLog(std::vector<std::string>* log) {
        _callLog = log;
    }

    DriverState getState() const override {
        return _pump.state();
    }

    void reset() override {
        if (!_initialized) {
            return;
        }
        _pump.clearCollision();
        _pump.setState(DriverState::Idle);
    }

    bool isMediumIdle() const override {
        return _pump.state() != DriverState::Transmitting;
    }

    bool isCollisionDetected() const override {
        return _pump.collisionDetected();
    }

    void abortTransmission() override {
        if (_pump.state() == DriverState::Transmitting) {
            _pump.clearCollision();
            _pump.setState(DriverState::Idle);
        }
    }

    util::Result<void> setOwnAddress(uint16_t addressRaw) override {
        _ownAddressRaw = addressRaw;
        // The ISR core makes the DL-ACK decision autonomously — it needs the
        // own address for its in-frame destination match (mirrors the espidf
        // wrapper's behavior).
        _core.setOwnAddress(addressRaw);
        return util::Result<void>::ok();
    }

    util::Result<void> setBusMonitorMode(bool enabled) override {
        _busMonitorMode = enabled;
        return util::Result<void>::ok();
    }

    void setAckGroupAddresses(std::span<const uint16_t> addresses) override {
        _core.setAckGroupAddresses(addresses.data(),
                                   static_cast<uint8_t>(addresses.size()));
    }

    void setAckIndividualAddresses(std::span<const uint16_t> addresses) override {
        _core.setAckIndividualAddresses(addresses.data(), addresses.size());
    }

    void setLocalBusy(bool busy) override {
        _core.setLocalBusy(busy);
    }

    void pollTp1() override {
        process();
    }

    bool popTp1Event(Tp1RxEvent& outEvent) override {
        return _pump.popEvent(outEvent);
    }

    Tp1AckDiagnosticsSnapshot getTp1AckDiagnostics() const override {
        return _pump.diagnostics();
    }

    bool reportsEveryTxOutcome() const override {
        return true;
    }

    const BitBangConfig& config() const {
        return _config;
    }

    void clearSentFrames() {
        std::lock_guard<std::mutex> lock(_sentFramesMutex);
        _sentFrames.clear();
    }

    size_t sentFrameCount() const {
        std::lock_guard<std::mutex> lock(_sentFramesMutex);
        return _sentFrames.size();
    }

    std::vector<uint8_t> sentFrame(size_t index) const {
        std::lock_guard<std::mutex> lock(_sentFramesMutex);
        return _sentFrames[index];
    }

    const BitBangConfig& sentFrameConfig() const override {
        return _config;
    }

protected:
    void process() override {
        if (!_initialized) {
            return;
        }
        _pump.process(_core);
    }

    const char* getVersion() const override {
        return "knstax-timer-isr-virtual-test";
    }

private:
    TimerGpioHalVirtualBus& _bus;
    bool _initialized{false};
    bool _busMonitorMode{false};
    uint16_t _ownAddressRaw{0};

    BitBangConfig _config{};
    BitBangDriverTimerIsr _core;
    knx_timer_gpio_hal_t _hal{};
    BitBangEventPump<128> _pump;

    mutable std::mutex _sentFramesMutex;
    std::vector<std::vector<uint8_t>> _sentFrames;
    std::vector<std::string>* _callLog{nullptr};
};

} // namespace testsupport
} // namespace knx
