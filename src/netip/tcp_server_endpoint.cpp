// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

#include "knx/netip/tcp_server_endpoint.hpp"

#include "knx/util/log.hpp"
#include "knx/util/timing_utils.hpp"

#include <algorithm>

namespace knx {
namespace netip {

namespace {

const char* TAG = "KNX.NETIP.TCP";

constexpr size_t kHeaderLen = 6;

} // namespace

TcpServerEndpoint::~TcpServerEndpoint()
{
    close();
}

uint32_t TcpServerEndpoint::now() const
{
    return _clock ? _clock() : util::nowMs(nullptr);
}

TcpServerEndpoint::Slot* TcpServerEndpoint::slotOf(ConnectionId connection)
{
    if (connection == 0 || connection > kMaxConnections) {
        return nullptr;
    }
    Slot& slot = _slots[connection - 1u];
    return slot.socket ? &slot : nullptr;
}

util::Result<void> TcpServerEndpoint::open(std::unique_ptr<platform::TcpListener> listener, uint16_t port)
{
    close();
    if (!listener) {
        return util::ErrorCode::OperationNotSupported;
    }
    auto opened = listener->open(port);
    if (opened.isError()) {
        KNX_LOGW(TAG, "Cannot listen on TCP port %u", static_cast<unsigned>(port));
        return opened;
    }
    _listener = std::move(listener);
    KNX_LOGI(TAG, "Listening on TCP port %u", static_cast<unsigned>(port));
    return util::Result<void>::ok();
}

void TcpServerEndpoint::close()
{
    for (size_t i = 0; i < _slots.size(); ++i) {
        if (_slots[i].socket) {
            drop(static_cast<ConnectionId>(i + 1u), _slots[i]);
        }
    }
    if (_listener) {
        _listener->close();
        _listener.reset();
    }
}

void TcpServerEndpoint::drop(ConnectionId id, Slot& slot)
{
    if (slot.socket) {
        slot.socket->close();
        slot.socket.reset();
    }
    slot.filled = 0;
    slot.failed = false;
    if (_closed) {
        _closed(id);
    }
}

void TcpServerEndpoint::accept(uint32_t nowMs)
{
    while (auto socket = _listener->accept()) {
        auto free = std::find_if(_slots.begin(), _slots.end(), [](const Slot& s) { return !s.socket; });
        if (free == _slots.end()) {
            KNX_LOGW(TAG, "TCP connection refused: %u in use", static_cast<unsigned>(kMaxConnections));
            socket->close();
            continue;
        }
        free->socket = std::move(socket);
        free->filled = 0;
        free->lastActivityMs = nowMs;
    }
}

void TcpServerEndpoint::read(ConnectionId id, Slot& slot, uint32_t nowMs)
{
    for (;;) {
        const int received = slot.socket->readAvailable(
            std::span<uint8_t>(slot.buffer.data() + slot.filled, slot.buffer.size() - slot.filled));
        if (received < 0) {
            drop(id, slot);  // closed by the client, or failed
            return;
        }
        if (received == 0) {
            return;
        }
        slot.filled += static_cast<size_t>(received);
        slot.lastActivityMs = nowMs;

        // Every complete frame in the buffer.
        size_t offset = 0;
        while (slot.filled - offset >= kHeaderLen) {
            const uint8_t* header = slot.buffer.data() + offset;
            const size_t total = static_cast<size_t>((header[4] << 8) | header[5]);
            if (header[0] != kHeaderLen || header[1] != 0x10 || total < kHeaderLen || total > kMaxFrame) {
                KNX_LOGW(TAG, "TCP connection %u closed: not a KNXnet/IP stream", static_cast<unsigned>(id));
                drop(id, slot);
                return;
            }
            if (slot.filled - offset < total) {
                break;
            }
            if (_frame) {
                _frame(id, std::span<const uint8_t>(header, total));
            }
            if (!slot.socket) {
                return;  // the handler closed it
            }
            offset += total;
        }
        if (offset > 0) {
            std::copy(slot.buffer.begin() + static_cast<std::ptrdiff_t>(offset),
                      slot.buffer.begin() + static_cast<std::ptrdiff_t>(slot.filled), slot.buffer.begin());
            slot.filled -= offset;
        }
    }
}

void TcpServerEndpoint::poll()
{
    if (!_listener) {
        return;
    }
    const uint32_t nowMs = now();
    accept(nowMs);
    for (size_t i = 0; i < _slots.size(); ++i) {
        Slot& slot = _slots[i];
        const auto id = static_cast<ConnectionId>(i + 1u);
        if (!slot.socket) {
            continue;
        }
        if (slot.failed) {
            drop(id, slot);
            continue;
        }
        read(id, slot, nowMs);
        if (slot.socket && nowMs - slot.lastActivityMs >= kIdleTimeoutMs && !(_inUse && _inUse(id))) {
            KNX_LOGI(TAG, "TCP connection %u closed: idle", static_cast<unsigned>(id));
            drop(id, slot);
        }
    }
}

bool TcpServerEndpoint::send(ConnectionId connection, std::span<const uint8_t> frame)
{
    Slot* slot = slotOf(connection);
    if (slot == nullptr) {
        return false;
    }
    if (slot->failed) {
        return false;
    }
    if (slot->socket->send(frame) != static_cast<int>(frame.size())) {
        slot->failed = true;
        return false;
    }
    return true;
}

void TcpServerEndpoint::closeConnection(ConnectionId connection)
{
    if (Slot* slot = slotOf(connection)) {
        drop(connection, *slot);
    }
}

size_t TcpServerEndpoint::connectionCount() const
{
    return static_cast<size_t>(
        std::count_if(_slots.begin(), _slots.end(), [](const Slot& s) { return s.socket != nullptr; }));
}

} // namespace netip
} // namespace knx
