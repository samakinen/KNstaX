// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

#pragma once

/**
 * @file tcp_server_endpoint.hpp
 * @brief The TCP side of a KNXnet/IP server (03/08/02 §8.4.3): accepts the
 *        clients' connections and cuts each stream into KNXnet/IP frames.
 *
 * What the frames mean is the owner's business: it gets each complete frame
 * with the number of the connection it came on, sends on a connection by that
 * number, and hears when one closes, so it can end what lived in it (secure
 * sessions and KNXnet/IP connections, 03/08/02 §6.5.1.2).
 *
 * - A connection beyond kMaxConnections is accepted and closed at once: "If
 *   no more TCP connections are possible, the KNXnet/IP Server shall indicate
 *   this by not creating the TCP connection".
 * - A connection that carries no session and no KNXnet/IP connection (the
 *   owner says, InUseQuery) is closed after 10 s without a frame (§6.5.1.2,
 *   "its 10 s idle timeout").
 * - A stream that does not parse as KNXnet/IP frames is closed: there is no
 *   way to find the next frame boundary in it.
 *
 * Everything runs in poll(), which never blocks; call it from one task.
 */

#include "knx/config.hpp"
#include "knx/platform/network_interface.hpp"
#include "knx/util/inplace_function.hpp"
#include "knx/util/result.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace knx {
namespace netip {

class TcpServerEndpoint {
public:
    /// 1 … kMaxConnections; 0 is no connection.
    using ConnectionId = uint8_t;

    static constexpr size_t kMaxConnections = 2;
    static constexpr uint32_t kIdleTimeoutMs = 10'000;
    /// The largest frame taken: a SECURE_WRAPPER around the largest frame
    /// the device management carries, with room to spare.
    static constexpr size_t kMaxFrame = 512;

    using FrameHandler = util::InplaceFunction<void(ConnectionId, std::span<const uint8_t>),
                                               ::knx::config::callbackBytes(32)>;
    using ClosedHandler = util::InplaceFunction<void(ConnectionId), ::knx::config::callbackBytes(32)>;
    /// Whether something still lives in the connection (a secure session, a
    /// KNXnet/IP connection): such a connection does not time out.
    using InUseQuery = util::InplaceFunction<bool(ConnectionId), ::knx::config::callbackBytes(32)>;
    using Clock = util::InplaceFunction<uint32_t(), ::knx::config::callbackBytes(16)>;

    TcpServerEndpoint() = default;
    TcpServerEndpoint(const TcpServerEndpoint&) = delete;
    TcpServerEndpoint& operator=(const TcpServerEndpoint&) = delete;
    ~TcpServerEndpoint();

    void setFrameHandler(FrameHandler handler) { _frame = std::move(handler); }
    void setClosedHandler(ClosedHandler handler) { _closed = std::move(handler); }
    void setInUseQuery(InUseQuery query) { _inUse = std::move(query); }
    void setClock(Clock clock) { _clock = std::move(clock); }

    /// Listen on @p port with a listener from @p listener.
    util::Result<void> open(std::unique_ptr<platform::TcpListener> listener, uint16_t port);
    /// Close the listener and every connection, telling the owner of each.
    void close();
    bool isOpen() const { return _listener != nullptr; }

    /// Accept, read, hand frames over, time idle connections out.
    void poll();

    /// Write one frame on @p connection. False when it is not open or the
    /// write failed; a failed connection is closed in the next poll(), so
    /// the owner never hears of the close from inside its own send.
    bool send(ConnectionId connection, std::span<const uint8_t> frame);
    void closeConnection(ConnectionId connection);

    size_t connectionCount() const;

private:
    struct Slot {
        std::unique_ptr<platform::TcpSocket> socket{};
        std::array<uint8_t, kMaxFrame> buffer{};
        size_t filled{0};
        uint32_t lastActivityMs{0};
        bool failed{false};
    };

    uint32_t now() const;
    void accept(uint32_t nowMs);
    void read(ConnectionId id, Slot& slot, uint32_t nowMs);
    void drop(ConnectionId id, Slot& slot);
    Slot* slotOf(ConnectionId connection);

    std::unique_ptr<platform::TcpListener> _listener{};
    std::array<Slot, kMaxConnections> _slots{};
    FrameHandler _frame{};
    ClosedHandler _closed{};
    InUseQuery _inUse{};
    Clock _clock{};
};

} // namespace netip
} // namespace knx
