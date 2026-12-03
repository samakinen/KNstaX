// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file test_bitbang_mac_physical.cpp
 * @brief Unit tests for generic TP1 MAC physical composition over bitbang backend adapter
 */

#include "unity.h"

#include "knx/physical/tp1_mac_physical.hpp"
#include "knx/application/apci_services.hpp"
#include "knx/datalink/frame_codec.hpp"
#include "knx/datalink/tp1_data_link_layer.hpp"
#include "knx/physical/bitbang_medium_backend_adapter.hpp"
#include "knx/platform/virtual_platform.hpp"
#include "../common/virtual_platform_test_utils.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

using namespace knx;
using namespace knx::physical;

namespace {

class MockBitBangTp1Driver : public BitBangDriverInterface, public BitBangDriverTp1Interface {
public:
    void setVirtualClock(platform::VirtualTestClock* clock) {
        _virtualClock = clock;
    }

    util::Result<void> init(const BitBangConfig&) override {
        _initialized = true;
        _state = DriverState::Idle;
        _pendingTxDeadlineUs.reset();
        return util::Result<void>::ok();
    }

    void close() override {
        _initialized = false;
        _state = DriverState::Uninitialized;
        _pendingTxDeadlineUs.reset();
    }

    util::Result<void> send(std::span<const uint8_t> frame) override {
        if (!_initialized) {
            return util::ErrorCode::NotInitialized;
        }
        ++_sendCalls;
        if (_sendError.has_value()) {
            return _sendError.value();
        }

        _lastSent.assign(frame.begin(), frame.end());

        if (_txCompleteWithoutWindow) {
            Tp1RxEvent event;
            event.type = Tp1RxEventType::TxComplete;
            _events.push_back(event);
        } else if (_txAckResponse.has_value()) {
            Tp1RxEvent event;
            event.type = Tp1RxEventType::TxAckResponse;
            event.ackClass = _txAckResponse.value();
            _events.push_back(event);
        } else if (_virtualClock != nullptr) {
            _pendingTxDeadlineUs = _virtualClock->nowUs() + 20000u;
        }

        return util::Result<void>::ok();
    }

    void setRxCallback(RxCallback callback, void* context) override {
        _rxCallback = callback;
        _rxContext = context;
    }

    void setQueueNotifyCallback(QueueNotifyCallback callback, void* context) override {
        (void)callback;
        (void)context;
    }

    DriverState getState() const override {
        return _state;
    }

    void reset() override {
        _state = DriverState::Idle;
    }

    bool isMediumIdle() const override {
        return true;
    }

    bool isCollisionDetected() const override {
        return false;
    }

    void abortTransmission() override {
        _state = DriverState::Error;
    }

    util::Result<void> setOwnAddress(uint16_t addressRaw) override {
        _ownAddressRaw = addressRaw;
        return util::Result<void>::ok();
    }

    util::Result<void> setBusMonitorMode(bool enabled) override {
        _busMonitorMode = enabled;
        ++_monitorCalls;
        return util::Result<void>::ok();
    }

    void setAckGroupAddresses(std::span<const uint16_t> addresses) override {
        _ackGroupAddresses.assign(addresses.begin(), addresses.end());
    }

    void setLocalBusy(bool busy) override {
        _localBusy = busy;
    }

    void pollTp1() override {
        if (_pendingTxDeadlineUs.has_value() &&
            _virtualClock != nullptr &&
            _virtualClock->nowUs() >= _pendingTxDeadlineUs.value()) {
            Tp1RxEvent event;
            event.type = Tp1RxEventType::TxAckDeadlineMiss;
            _events.push_back(event);
            _pendingTxDeadlineUs.reset();
        }
    }

    bool popTp1Event(Tp1RxEvent& outEvent) override {
        if (_events.empty()) {
            return false;
        }

        outEvent = _events.front();
        _events.erase(_events.begin());
        return true;
    }

    Tp1AckDiagnosticsSnapshot getTp1AckDiagnostics() const override {
        return Tp1AckDiagnosticsSnapshot{};
    }

    bool reportsEveryTxOutcome() const override {
        return _reportsEveryTxOutcome;
    }

    /// Behave like a driver on BitBangEventPump: an outcome for every frame.
    void setReportsEveryTxOutcome(bool enabled) {
        _reportsEveryTxOutcome = enabled;
    }

    /// The next frames end with TxComplete (sent, no ACK window).
    void setTxCompleteWithoutWindow(bool enabled) {
        _txCompleteWithoutWindow = enabled;
    }

    /// An event already in the queue before the next send(), e.g. the late
    /// outcome of an earlier frame.
    void queueEvent(const Tp1RxEvent& event) {
        _events.push_back(event);
    }

    void simulateReceive(std::span<const uint8_t> frame) {
        if (_rxCallback) {
            _rxCallback(frame, _rxContext);
        }
    }

    void setSendError(util::ErrorCode error) {
        _sendError = error;
    }

    bool localBusy() const {
        return _localBusy;
    }

    void setTxAckResponse(Tp1AckClass ackClass) {
        _txAckResponse = ackClass;
    }

    void clearTxAckResponse() {
        _txAckResponse.reset();
    }

    std::span<const uint8_t> lastSent() const {
        return std::span<const uint8_t>{_lastSent};
    }

    int monitorCalls() const {
        return _monitorCalls;
    }

    uint32_t sendCalls() const {
        return _sendCalls;
    }

protected:
    void process() override {
    }

    const char* getVersion() const override {
        return "mock-bitbang-tp1";
    }

private:
    bool _initialized{false};
    DriverState _state{DriverState::Uninitialized};
    RxCallback _rxCallback;
    void* _rxContext{nullptr};
    uint16_t _ownAddressRaw{0};
    bool _busMonitorMode{false};
    int _monitorCalls{0};
    uint32_t _sendCalls{0};
    platform::VirtualTestClock* _virtualClock{nullptr};
    std::optional<uint64_t> _pendingTxDeadlineUs{};
    std::vector<uint16_t> _ackGroupAddresses{};
    bool _localBusy{false};
    std::optional<util::ErrorCode> _sendError{};
    std::optional<Tp1AckClass> _txAckResponse{Tp1AckClass::Ack};
    std::vector<uint8_t> _lastSent{};
    std::vector<Tp1RxEvent> _events{};
    bool _reportsEveryTxOutcome{false};
    bool _txCompleteWithoutWindow{false};
};

std::unique_ptr<MockBitBangTp1Driver> mockDriver;
std::unique_ptr<Tp1MacPhysical> macPhysical;
std::unique_ptr<platform::VirtualTestClock> virtualClock;
std::unique_ptr<platform::VirtualPlatform> virtualPlatform;

std::vector<uint8_t> buildValidFrame() {
    datalink::LDataFrame frame;
    frame.standardFrame = true;
    frame.repeated = false;
    frame.priority = Priority::Low;
    frame.ackRequested = true;
    frame.confirmation = false;
    frame.source = IndividualAddress(1, 1, 1);
    frame.destination = GroupAddress(2, 2, 4);
    frame.destinationType = AddressType::Group;
    frame.hopCount = 6;
    frame.setTpdu(protocol::TPCI::UnnumberedData,
                  application::APCIService::GroupValueWrite,
                  {0x01u});

    uint8_t buffer[23]{};
    auto encoded = datalink::FrameCodec::encodeFrame(frame, std::span<uint8_t>(buffer));
    TEST_ASSERT_TRUE(encoded.isOk());
    return std::vector<uint8_t>(buffer, buffer + encoded.value());
}

std::vector<uint8_t> buildValidFrameWithoutAckRequest(bool toUnconfiguredAddress = false) {
    datalink::LDataFrame frame;
    frame.standardFrame = true;
    frame.repeated = false;
    frame.priority = Priority::Low;
    frame.ackRequested = false;
    frame.confirmation = false;
    frame.source = IndividualAddress(1, 1, 1);
    if (toUnconfiguredAddress) {
        frame.setDestination(IndividualAddress(0xFFFFu));
    } else {
        frame.destination = GroupAddress(2, 2, 4);
        frame.destinationType = AddressType::Group;
    }
    frame.hopCount = 6;
    frame.setTpdu(protocol::TPCI::UnnumberedData,
                  application::APCIService::GroupValueWrite,
                  {0x01u});

    uint8_t buffer[23]{};
    auto encoded = datalink::FrameCodec::encodeFrame(frame, std::span<uint8_t>(buffer));
    TEST_ASSERT_TRUE(encoded.isOk());
    return std::vector<uint8_t>(buffer, buffer + encoded.value());
}

} // namespace

void setUp(void) {
    mockDriver = std::make_unique<MockBitBangTp1Driver>();
    virtualClock = std::make_unique<platform::VirtualTestClock>();
    virtualPlatform = std::make_unique<platform::VirtualPlatform>(*virtualClock);
    mockDriver->setVirtualClock(virtualClock.get());
    macPhysical = std::make_unique<Tp1MacPhysical>(std::make_unique<BitBangMediumBackendAdapter>(*mockDriver, *mockDriver));
}

void tearDown(void) {
    if (macPhysical) {
        macPhysical->close();
        macPhysical.reset();
    }

    mockDriver.reset();
    virtualPlatform.reset();
    virtualClock.reset();
}

void test_init_send_receive_and_monitor_mode() {
    TEST_ASSERT_TRUE(macPhysical->setBusMonitorMode(Toggle::Enable).isOk());
    TEST_ASSERT_TRUE(macPhysical->init().isOk());
    TEST_ASSERT_TRUE(macPhysical->isOpen());

    auto frame = buildValidFrame();

    TEST_ASSERT_TRUE(macPhysical->sendFrame(frame).isError());

    TEST_ASSERT_TRUE(macPhysical->setBusMonitorMode(Toggle::Disable).isOk());
    TEST_ASSERT_EQUAL(2, mockDriver->monitorCalls());

    TEST_ASSERT_TRUE(macPhysical->sendFrame(frame).isOk());
    TEST_ASSERT_EQUAL(frame.size(), mockDriver->lastSent().size());

    mockDriver->simulateReceive(frame);
    auto rx = macPhysical->receiveFrame(0);
    TEST_ASSERT_TRUE(rx.isOk());
    TEST_ASSERT_EQUAL(frame.size(), rx.value().size());
}

void test_send_requires_init() {
    auto frame = buildValidFrame();
    auto send = macPhysical->sendFrame(frame);
    TEST_ASSERT_TRUE(send.isError());
    TEST_ASSERT_EQUAL(static_cast<int>(util::ErrorCode::NotInitialized), static_cast<int>(send.error()));
}

// The queue used to drop its OLDEST frame when full. Every frame in it had
// already been acknowledged on the bus, so that lost data the sender believed
// delivered. Now the device answers BUSY before the queue fills (the sender
// repeats later), and the rare overflow drops the newest arrival, keeping the
// queue in arrival order.
void test_receive_queue_signals_busy_before_full_and_keeps_arrival_order() {
    TEST_ASSERT_TRUE(macPhysical->init().isOk());

    const size_t busyThreshold = Tp1MacPhysical::RX_QUEUE_CAPACITY - Tp1MacPhysical::RX_BUSY_RESERVE;
    for (size_t i = 0; i < Tp1MacPhysical::RX_QUEUE_CAPACITY + 2; ++i) {
        auto frame = buildValidFrame();
        frame[1] = static_cast<uint8_t>(0x11 + i);
        mockDriver->simulateReceive(frame);
        // BUSY is asserted exactly when the reserve is reached.
        TEST_ASSERT_EQUAL((i + 1u) >= busyThreshold, mockDriver->localBusy());
    }

    for (size_t i = 0; i < Tp1MacPhysical::RX_QUEUE_CAPACITY; ++i) {
        auto rx = macPhysical->receiveFrame(0);
        TEST_ASSERT_TRUE(rx.isOk());
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(0x11 + i), rx.value()[1]);
    }

    auto none = macPhysical->receiveFrame(0);
    TEST_ASSERT_TRUE(none.isError());
    TEST_ASSERT_EQUAL(static_cast<int>(util::ErrorCode::Timeout), static_cast<int>(none.error()));
    // Drained: the ISR acknowledges normally again.
    TEST_ASSERT_FALSE(mockDriver->localBusy());
}

// receivedFrameView() lends out the queue slot instead of a copy; the slot
// must not be reused by a frame arriving while the caller still reads it.
void test_received_frame_view_is_not_overwritten_by_later_arrivals() {
    TEST_ASSERT_TRUE(macPhysical->init().isOk());

    auto first = buildValidFrame();
    first[1] = 0x21u;
    mockDriver->simulateReceive(first);

    TEST_ASSERT_TRUE(macPhysical->beginReceive(0).isOk());
    auto progress = macPhysical->pollReceive();
    TEST_ASSERT_TRUE(progress.isOk());
    TEST_ASSERT_TRUE(progress.value() == Tp1MacPhysical::ProgressState::Complete);
    auto view = macPhysical->receivedFrameView();
    TEST_ASSERT_TRUE(view.isOk());

    for (size_t i = 0; i < Tp1MacPhysical::RX_QUEUE_CAPACITY + 2; ++i) {
        auto later = buildValidFrame();
        later[1] = static_cast<uint8_t>(0x40u + i);
        mockDriver->simulateReceive(later);
    }

    TEST_ASSERT_EQUAL_UINT8(0x21u, view.value()[1]);

    // The next receive releases the slot and returns the following frame.
    auto next = macPhysical->receiveFrame(0);
    TEST_ASSERT_TRUE(next.isOk());
    TEST_ASSERT_EQUAL_UINT8(0x40u, next.value()[1]);
}

void test_receive_timeout_can_follow_virtual_time() {
    TEST_ASSERT_TRUE(macPhysical->init().isOk());
    macPhysical->setTimingPlatform(virtualPlatform.get());

    bool finished = false;
    util::Result<std::vector<uint8_t>> result = util::ErrorCode::Timeout;

    knx::testsupport::ScopedVirtualTask worker(*virtualPlatform, "rx_worker", [&]() {
        result = macPhysical->receiveFrame(5u);
        finished = true;
    });

    // The worker polls in 1 ms delays until its 5 ms deadline.
    TEST_ASSERT_TRUE(virtualPlatform->waitUntilActiveDelayCalls(1u));
    TEST_ASSERT_FALSE(finished);

    virtualClock->advanceMs(4u);
    TEST_ASSERT_FALSE(finished);

    virtualClock->advanceMs(1u);
    TEST_ASSERT_TRUE(finished);
    TEST_ASSERT_TRUE(result.isError());
    TEST_ASSERT_EQUAL(static_cast<int>(util::ErrorCode::Timeout), static_cast<int>(result.error()));
}

void test_receive_success_can_follow_virtual_time_without_wall_clock_sleep() {
    TEST_ASSERT_TRUE(macPhysical->init().isOk());
    macPhysical->setTimingPlatform(virtualPlatform.get());

    const auto frame = buildValidFrame();

    bool finished = false;
    util::Result<std::vector<uint8_t>> result = util::ErrorCode::Timeout;

    knx::testsupport::ScopedVirtualTask worker(*virtualPlatform, "rx_worker", [&]() {
        result = macPhysical->receiveFrame(20u);
        finished = true;
    });

    // Parked in its poll delay; the frame arrives, and the next poll finds it.
    TEST_ASSERT_TRUE(virtualPlatform->waitUntilActiveDelayCalls(1u));
    mockDriver->simulateReceive(frame);
    TEST_ASSERT_FALSE(finished);
    virtualClock->advanceMs(2u);

    TEST_ASSERT_TRUE(finished);
    TEST_ASSERT_TRUE(result.isOk());
    TEST_ASSERT_EQUAL(frame.size(), result.value().size());
    TEST_ASSERT_EQUAL_UINT8(frame[1], result.value()[1]);
}

void test_raw_ack_byte_is_not_buffered_as_received_frame() {
    TEST_ASSERT_TRUE(macPhysical->init().isOk());

    const uint8_t ackByte = 0xCC;
    mockDriver->simulateReceive(std::span<const uint8_t>(&ackByte, 1u));

    auto rx = macPhysical->receiveFrame(0);
    TEST_ASSERT_TRUE(rx.isError());
    TEST_ASSERT_EQUAL(static_cast<int>(util::ErrorCode::Timeout), static_cast<int>(rx.error()));
}

void test_send_timeout_can_follow_virtual_time_without_wall_clock_sleep() {
    TEST_ASSERT_TRUE(macPhysical->init().isOk());
    macPhysical->setTimingPlatform(virtualPlatform.get());
    mockDriver->clearTxAckResponse();

    const auto frame = buildValidFrame();

    bool finished = false;
    util::Result<size_t> result = util::ErrorCode::Timeout;

    knx::testsupport::ScopedVirtualTask worker(*virtualPlatform, "tx_worker", [&]() {
        result = macPhysical->sendFrame(frame);
        finished = true;
    });

    // The frame went out, and the worker is polling for an outcome that never
    // comes until the 20 ms TX-outcome deadline.
    TEST_ASSERT_TRUE(mockDriver->sendCalls() > 0u);
    TEST_ASSERT_TRUE(virtualPlatform->waitUntilActiveDelayCalls(1u));
    TEST_ASSERT_FALSE(finished);

    virtualClock->advanceMs(19u);
    TEST_ASSERT_FALSE(finished);

    virtualClock->advanceMs(1u);
    TEST_ASSERT_TRUE(finished);
    TEST_ASSERT_TRUE(result.isError());
    TEST_ASSERT_EQUAL(static_cast<int>(util::ErrorCode::Timeout), static_cast<int>(result.error()));
}

void test_send_timeout_uses_configured_tx_outcome_timeout() {
    TEST_ASSERT_TRUE(macPhysical->init().isOk());
    macPhysical->setTimingPlatform(virtualPlatform.get());
    macPhysical->setTxOutcomeTimeoutMs(7u);
    TEST_ASSERT_EQUAL_UINT32(7u, macPhysical->txOutcomeTimeoutMs());
    mockDriver->clearTxAckResponse();

    const auto frame = buildValidFrame();

    bool finished = false;
    util::Result<size_t> result = util::ErrorCode::Timeout;

    knx::testsupport::ScopedVirtualTask worker(*virtualPlatform, "tx_worker", [&]() {
        result = macPhysical->sendFrame(frame);
        finished = true;
    });

    TEST_ASSERT_TRUE(mockDriver->sendCalls() > 0u);
    TEST_ASSERT_TRUE(virtualPlatform->waitUntilActiveDelayCalls(1u));

    virtualClock->advanceMs(6u);
    TEST_ASSERT_FALSE(finished);

    virtualClock->advanceMs(1u);
    TEST_ASSERT_TRUE(finished);
    TEST_ASSERT_TRUE(result.isError());
    TEST_ASSERT_EQUAL(static_cast<int>(util::ErrorCode::Timeout), static_cast<int>(result.error()));
}

// Individual address 0xFFFF (shared by every unconfigured device) is the one
// destination nobody acknowledges, so it completes when the bits are out. (This
// test used a group frame without the A bit; group frames are acknowledged on
// TP1, see the next test.)
void test_send_frame_to_address_0xffff_completes_without_tx_ack_response() {
    TEST_ASSERT_TRUE(macPhysical->init().isOk());
    mockDriver->clearTxAckResponse();

    const auto frame = buildValidFrameWithoutAckRequest(true);

    auto result = macPhysical->sendFrame(frame);
    TEST_ASSERT_TRUE(result.isOk());
    TEST_ASSERT_EQUAL(frame.size(), result.value());
}

// 03_02_02 §2.4.2: L_Data is acknowledged for group destinations too. A group
// frame without the A bit used to be reported sent as soon as its bits were
// out, so a NAK was never seen and the frame never repeated.
void test_group_frame_without_ack_request_reports_the_acknowledge() {
    TEST_ASSERT_TRUE(macPhysical->init().isOk());
    const auto frame = buildValidFrameWithoutAckRequest(false);

    mockDriver->setTxAckResponse(Tp1AckClass::Nack);
    auto nak = macPhysical->sendFrame(frame);
    TEST_ASSERT_TRUE(nak.isError());
    TEST_ASSERT_EQUAL(static_cast<int>(util::ErrorCode::TransmissionFailed), static_cast<int>(nak.error()));

    mockDriver->setTxAckResponse(Tp1AckClass::Ack);
    auto ack = macPhysical->sendFrame(frame);
    TEST_ASSERT_TRUE(ack.isOk());
}

// A driver that reports every outcome is waited for even for FFFFh, so a
// frame the ISR abandoned after losing arbitration ten times is a failure,
// not a frame "sent" because the medium left Transmitting.
void test_ffff_frame_abandoned_after_arbitration_loss_is_reported_failed() {
    mockDriver->setReportsEveryTxOutcome(true);
    TEST_ASSERT_TRUE(macPhysical->init().isOk());
    mockDriver->setTxAckResponse(Tp1AckClass::None);  // what the pump reports for TxArbitrationLost

    auto result = macPhysical->sendFrame(buildValidFrameWithoutAckRequest(true));
    TEST_ASSERT_TRUE(result.isError());
    TEST_ASSERT_EQUAL(static_cast<int>(util::ErrorCode::TransmissionFailed), static_cast<int>(result.error()));
}

void test_ffff_frame_completes_on_tx_complete() {
    mockDriver->setReportsEveryTxOutcome(true);
    TEST_ASSERT_TRUE(macPhysical->init().isOk());
    mockDriver->setTxCompleteWithoutWindow(true);

    auto result = macPhysical->sendFrame(buildValidFrameWithoutAckRequest(true));
    TEST_ASSERT_TRUE(result.isOk());
}

// The late outcome of an earlier frame, still queued when the next frame is
// sent, must not be taken for the new frame's.
void test_stale_outcome_is_not_credited_to_the_next_frame() {
    mockDriver->setReportsEveryTxOutcome(true);
    TEST_ASSERT_TRUE(macPhysical->init().isOk());

    Tp1RxEvent stale;
    stale.type = Tp1RxEventType::TxAckResponse;
    stale.ackClass = Tp1AckClass::Nack;
    mockDriver->queueEvent(stale);
    mockDriver->setTxAckResponse(Tp1AckClass::Ack);

    auto result = macPhysical->sendFrame(buildValidFrame());
    TEST_ASSERT_TRUE(result.isOk());
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_init_send_receive_and_monitor_mode);
    RUN_TEST(test_send_requires_init);
    RUN_TEST(test_receive_queue_signals_busy_before_full_and_keeps_arrival_order);
    RUN_TEST(test_received_frame_view_is_not_overwritten_by_later_arrivals);
    RUN_TEST(test_receive_timeout_can_follow_virtual_time);
    RUN_TEST(test_receive_success_can_follow_virtual_time_without_wall_clock_sleep);
    RUN_TEST(test_raw_ack_byte_is_not_buffered_as_received_frame);
    RUN_TEST(test_send_timeout_can_follow_virtual_time_without_wall_clock_sleep);
    RUN_TEST(test_send_timeout_uses_configured_tx_outcome_timeout);
    RUN_TEST(test_send_frame_to_address_0xffff_completes_without_tx_ack_response);
    RUN_TEST(test_group_frame_without_ack_request_reports_the_acknowledge);
    RUN_TEST(test_ffff_frame_abandoned_after_arbitration_loss_is_reported_failed);
    RUN_TEST(test_ffff_frame_completes_on_tx_complete);
    RUN_TEST(test_stale_outcome_is_not_credited_to_the_next_frame);

    return UNITY_END();
}