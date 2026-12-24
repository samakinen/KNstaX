// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file tp1_medium_backend.hpp
 * @brief Medium-neutral TP1 backend contract for Bitbang and TPUART-class backends
 */

#pragma once

#include "knx/config.hpp"
#include "knx/physical/group_ack_filter.hpp"
#include "knx/physical/link_state.hpp"
#include "knx/util/inplace_function.hpp"
#include "knx/util/result.hpp"
#include "knx/util/shared_group_address_list.hpp"
#include <cstdint>
#include <cstddef>
#include <span>

namespace knx {
namespace physical {

enum class Tp1MediumState : uint8_t {
    Uninitialized,
    Idle,
    Receiving,
    Transmitting,
    Error
};

enum class Tp1AckClass : uint8_t {
    None,
    Ack,
    Nack,
    Busy,
    NackBusy
};

enum class Tp1RxEventType : uint8_t {
    TelegramStart,
    DataByte,
    TelegramEnd,
    ReceiveError,
    RxAckObserved,
    TxAckResponse,
    TxAckDeadlineMiss,
    /// The frame was sent and no acknowledge window follows it (individual
    /// destination FFFFh). The outcome of that frame: success. Emitted only
    /// by backends that set Tp1CapabilityProfile::reportsEveryTxOutcome.
    TxComplete,
    AckDiagnosticsSnapshot,
    MediumStateChanged,
    /// Debounced change of medium health (bus power, interface/tunnel up-down).
    /// Carries Tp1RxEvent::linkStatus; the frame span is empty.
    LinkStateChanged
};

struct Tp1AckDiagnosticsSnapshot {
    uint32_t windowOpenedNoDecisionCount{0};
    uint32_t decisionLatchedLateCount{0};
    uint32_t responseEmittedCount{0};
    uint32_t deadlineMissCount{0};
    uint32_t overflowErrorCount{0};
    uint32_t rxAckObservedCount{0};
    uint32_t unsupportedRawIngressCount{0};
};

struct Tp1CapabilityProfile {
    bool supportsHardwareAutoAck{false};
    bool supportsAddressedFiltering{false};
    bool supportsByteEventStream{false};
    bool supportsDetailedTxConfirm{false};
    bool supportsCollisionIndication{false};
    bool supportsDiagnosticsSnapshot{false};
    /// Backend can report medium health independently of bus traffic.
    bool supportsLinkStateIndication{false};
    /// The transceiver repeats a frame after BUSY, NACK or no acknowledge by
    /// itself (TP-UART, NCN5120), and its confirmation is the final outcome.
    /// The data link layer then makes exactly one attempt per frame; repeating
    /// on top would send a frame up to 16 times.
    bool transceiverRepeats{false};
    /// Every frame handed to sendFrame() ends with exactly one outcome event:
    /// TxAckResponse, TxAckDeadlineMiss or TxComplete. The MAC then waits for
    /// that event for every frame instead of inferring the outcome of a frame
    /// without an acknowledge window from the medium state.
    bool reportsEveryTxOutcome{false};
};

struct Tp1MediumConfig {
    uint16_t ownIndividualAddressRaw{0};
    bool busMonitorMode{false};
};

struct Tp1RxEvent {
    Tp1RxEventType type{Tp1RxEventType::MediumStateChanged};
    uint8_t dataByte{0};
    uint8_t errorFlags{0};
    Tp1AckClass ackClass{Tp1AckClass::None};
    Tp1AckDiagnosticsSnapshot ackDiagnostics{};
    LinkStatus linkStatus{};
    // Valid only for the duration of the callback that receives this event.
    std::span<const uint8_t> frame{};
};

using Tp1EventCallback = util::InplaceFunction<void(const Tp1RxEvent&, void* context), ::knx::config::callbackBytes(64)>;

class Tp1MediumDiagnostics {
public:
    virtual ~Tp1MediumDiagnostics() = default;
    virtual util::Result<void> requestDiagnosticsSnapshot() = 0;
};

class Tp1MediumBackend {
public:
    using QueueNotifyCallback = void(*)(void* context);

    virtual ~Tp1MediumBackend() = default;

    virtual util::Result<void> init(const Tp1MediumConfig& config) = 0;
    virtual void close() = 0;

    virtual util::Result<size_t> sendFrame(std::span<const uint8_t> frame) = 0;

    virtual void setEventCallback(Tp1EventCallback callback, void* context) = 0;

    virtual Tp1MediumState getState() const = 0;
    virtual Tp1CapabilityProfile getCapabilities() const = 0;

    /// Current medium health. The default reports Unknown, which the layers
    /// above treat as "assume usable" — a backend without a health signal
    /// therefore needs no changes and causes no behaviour change.
    virtual LinkState getLinkState() const { return LinkState::Unknown; }

    /**
     * @brief Register the pre-debounce power-fail handler
     *
     * Called from the edge interrupt of the transceiver's power signal (STKNX
     * KNX_OK on the bitbang driver, SAVE on a TP-UART) when it reports the
     * bus supply gone, before any debouncing, provided the backend's
     * LinkSignalPolicy::notifyPowerFailFromIsr is set and the board gives the
     * signal an edge interrupt. The debounced loss still arrives later as a
     * LinkStateChanged event. See LinkPowerFailIsrHandler for what the handler
     * may do. Null unregisters.
     *
     * The default ignores it: a backend without such a signal never calls it.
     *
     * @thread_safety Main context. May be called before or after init(); a
     * handler set before init() is kept.
     */
    virtual void setPowerFailIsrHandler(LinkPowerFailIsrHandler handler, void* context) {
        (void)handler;
        (void)context;
    }

    virtual util::Result<void> setBusMonitorMode(bool enabled) = 0;
    /// Called often by the stack, from its receive task or loop(), and while it
    /// waits for the outcome of a frame it sends: the place to report events
    /// (setEventCallback()) for what happened since the last call.
    virtual util::Result<void> service() = 0;
    virtual util::Result<void> setOwnAddress([[maybe_unused]] uint16_t addressRaw) { return util::Result<void>::ok(); }

    /**
     * @brief Register the wake-up for the stack's receive task
     *
     * A backend that learns of received octets or frames by itself, in an
     * interrupt or a task, calls @p callback then, and returns true: the
     * stack's receive task sleeps until it does. Null unregisters.
     *
     * The default returns false: the stack calls service() every 10 ms. That
     * works, at the price of the wake-ups and of up to 10 ms for each frame.
     * Without a receive task (bare metal) service() is called from loop(), and
     * this makes no difference.
     */
    virtual bool setQueueNotifyCallback(QueueNotifyCallback callback, void* context) {
        (void)callback;
        (void)context;
        return false;
    }

    // ── ACK decision inputs (task context, ahead of time) ──────────────────
    // The DL-ACK decision itself belongs to the medium's own timing domain
    // (bitbang ISR, TPUART silicon): a task-scheduled per-telegram decision
    // can never reliably meet the 15-bit-time t_ack deadline, so no such API
    // exists. Backends that decide autonomously consume these inputs; the
    // defaults are no-ops for media that manage them elsewhere (e.g. a TPUART
    // configured through its own address services).
    virtual void setAckGroupAddresses(std::span<const uint16_t> addresses) {
        (void)addresses;
    }
    /// Read the group address list where its owner keeps it instead of taking
    /// a copy through setAckGroupAddresses(). Returns true when the backend
    /// does so (it then needs no copy); false (the default) asks for the copy.
    /// The view stays valid until the next call; see SharedGroupAddressView.
    virtual bool setAckGroupAddressView(const util::SharedGroupAddressView& view) {
        (void)view;
        return false;
    }
    /// Individual Addresses acknowledged besides the own one (a KNXnet/IP
    /// interface's tunnel addresses, 03_08_04 §2.2.2).
    virtual void setAckIndividualAddresses(std::span<const uint16_t> addresses) {
        (void)addresses;
    }
    virtual void setLocalBusy(bool busy) { (void)busy; }
#if KNX_FEATURE_COUPLER
    /// A coupler's group acknowledge rule (see GroupAckFilter); null clears it.
    virtual void setGroupAckFilter(const GroupAckFilter* filter) { (void)filter; }
#endif

    virtual Tp1MediumDiagnostics* diagnostics() { return nullptr; }
    virtual const Tp1MediumDiagnostics* diagnostics() const { return nullptr; }
};

} // namespace physical
} // namespace knx
