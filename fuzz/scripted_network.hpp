// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file scripted_network.hpp
 * @brief A network interface whose datagrams and streams come from the fuzz input
 */

#pragma once

#include "knx/platform/network_interface.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <deque>
#include <memory>
#include <optional>
#include <vector>

namespace knx::fuzz {

inline const IpAddress kPeerAddress = IpAddress::fromOctets(192, 168, 1, 10);

/// One end of a TCP connection; the far end is the target's.
struct Stream {
    std::deque<uint8_t> toServer;
    bool clientClosed{false};
};

struct Wire {
    struct Datagram {
        std::vector<uint8_t> bytes;
        uint16_t sourcePort;
    };
    std::deque<Datagram> datagrams;
    std::deque<std::shared_ptr<Stream>> connecting;
    std::vector<uint8_t> lastSent;
};

class ScriptedUdpSocket final : public platform::UdpSocket {
public:
    explicit ScriptedUdpSocket(Wire& wire) : _wire(wire) {}
    util::Result<void> open(uint16_t port) override
    {
        _port = port;
        _open = true;
        return util::Result<void>::ok();
    }
    void close() override { _open = false; }
    bool isOpen() const override { return _open; }
    util::Result<void> joinMulticast(IpAddress, IpAddress) override { return util::Result<void>::ok(); }
    void leaveMulticast(IpAddress, IpAddress) override {}
    util::Result<void> setMulticastInterface(IpAddress) override { return util::Result<void>::ok(); }
    util::Result<void> setMulticastLoopback(platform::MulticastLoopbackMode) override { return util::Result<void>::ok(); }
    util::Result<void> setMulticastTtl(uint8_t) override { return util::Result<void>::ok(); }
    int send(IpAddress, uint16_t, std::span<const uint8_t> data) override
    {
        _wire.lastSent.assign(data.begin(), data.end());
        return static_cast<int>(data.size());
    }
    int receive(std::span<uint8_t> buffer) override
    {
        IpAddress address(0);
        uint16_t port = 0;
        return receive(buffer, address, port);
    }
    int receive(std::span<uint8_t> buffer, IpAddress& address, uint16_t& port) override
    {
        if (_wire.datagrams.empty()) return 0;
        const auto datagram = std::move(_wire.datagrams.front());
        _wire.datagrams.pop_front();
        const size_t length = std::min(buffer.size(), datagram.bytes.size());
        std::copy_n(datagram.bytes.begin(), length, buffer.begin());
        address = kPeerAddress;
        port = datagram.sourcePort;
        return static_cast<int>(length);
    }
    size_t available() const override { return _wire.datagrams.empty() ? 0u : _wire.datagrams.front().bytes.size(); }
    util::Result<bool> waitReadable(uint32_t) override { return !_wire.datagrams.empty(); }
    uint16_t localPort() const override { return _port; }

private:
    Wire& _wire;
    uint16_t _port{0};
    bool _open{false};
};

class ScriptedTcpSocket final : public platform::TcpSocket {
public:
    explicit ScriptedTcpSocket(std::shared_ptr<Stream> stream) : _stream(std::move(stream)) {}
    util::Result<void> connect(IpAddress, uint16_t) override { return util::ErrorCode::OperationNotSupported; }
    void close() override { _open = false; }
    bool isOpen() const override { return _open; }
    int send(std::span<const uint8_t> data) override { return static_cast<int>(data.size()); }
    int receive(std::span<uint8_t> buffer) override { return readAvailable(buffer); }
    size_t available() const override { return _stream->toServer.size(); }
    int readAvailable(std::span<uint8_t> buffer) override
    {
        if (_stream->toServer.empty()) return _stream->clientClosed ? -1 : 0;
        const size_t length = std::min(buffer.size(), _stream->toServer.size());
        std::copy_n(_stream->toServer.begin(), length, buffer.begin());
        _stream->toServer.erase(_stream->toServer.begin(), _stream->toServer.begin() + static_cast<std::ptrdiff_t>(length));
        return static_cast<int>(length);
    }

private:
    std::shared_ptr<Stream> _stream;
    bool _open{true};
};

class ScriptedListener final : public platform::TcpListener {
public:
    explicit ScriptedListener(Wire& wire) : _wire(wire) {}
    util::Result<void> open(uint16_t) override
    {
        _open = true;
        return util::Result<void>::ok();
    }
    void close() override { _open = false; }
    bool isOpen() const override { return _open; }
    std::unique_ptr<platform::TcpSocket> accept() override
    {
        if (_wire.connecting.empty()) return nullptr;
        auto stream = std::move(_wire.connecting.front());
        _wire.connecting.pop_front();
        return std::make_unique<ScriptedTcpSocket>(std::move(stream));
    }

private:
    Wire& _wire;
    bool _open{false};
};

class ScriptedNetwork final : public platform::NetworkInterface {
public:
    explicit ScriptedNetwork(Wire& wire) : _wire(wire) {}
    util::Result<void> init() override { return util::Result<void>::ok(); }
    bool isConnected() const override { return true; }
    IpAddress ipAddress() const override { return IpAddress::fromOctets(192, 168, 1, 2); }
    IpAddress subnetMask() const override { return IpAddress::fromOctets(255, 255, 255, 0); }
    IpAddress gateway() const override { return IpAddress::fromOctets(192, 168, 1, 1); }
    void macAddress(std::span<uint8_t> mac) const override { std::fill(mac.begin(), mac.end(), uint8_t{2}); }
    std::unique_ptr<platform::UdpSocket> createUdpSocket() override { return std::make_unique<ScriptedUdpSocket>(_wire); }
    std::unique_ptr<platform::TcpListener> createTcpListener() override { return std::make_unique<ScriptedListener>(_wire); }

private:
    Wire& _wire;
};

} // namespace knx::fuzz
