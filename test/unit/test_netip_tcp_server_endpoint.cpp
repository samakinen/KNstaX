// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

// The TCP side of a KNXnet/IP server (03/08/02 §8.4.3), with the listener and
// the streams scripted.

#include "unity.h"

#include "knx/netip/tcp_server_endpoint.hpp"

#include <algorithm>
#include <deque>
#include <memory>
#include <vector>

using knx::netip::TcpServerEndpoint;

namespace {

/// The far end of one scripted stream.
struct Wire {
    std::deque<uint8_t> toServer;
    std::vector<uint8_t> fromServer;
    bool clientClosed{false};
    bool serverClosed{false};
};

class ScriptedStream final : public knx::platform::TcpSocket {
public:
    explicit ScriptedStream(std::shared_ptr<Wire> wire) : _wire(std::move(wire)) {}
    knx::util::Result<void> connect(knx::IpAddress, uint16_t) override { return knx::util::ErrorCode::OperationNotSupported; }
    void close() override { _wire->serverClosed = true; }
    bool isOpen() const override { return !_wire->serverClosed; }
    int send(std::span<const uint8_t> data) override
    {
        _wire->fromServer.insert(_wire->fromServer.end(), data.begin(), data.end());
        return static_cast<int>(data.size());
    }
    int receive(std::span<uint8_t> buffer) override { return readAvailable(buffer); }
    size_t available() const override { return _wire->toServer.size(); }
    int readAvailable(std::span<uint8_t> buffer) override
    {
        if (_wire->toServer.empty()) {
            return _wire->clientClosed ? -1 : 0;
        }
        // A few octets at a time, so frames arrive split.
        const size_t n = std::min<size_t>({buffer.size(), _wire->toServer.size(), 5});
        for (size_t i = 0; i < n; ++i) {
            buffer[i] = _wire->toServer.front();
            _wire->toServer.pop_front();
        }
        return static_cast<int>(n);
    }

private:
    std::shared_ptr<Wire> _wire;
};

class ScriptedListener final : public knx::platform::TcpListener {
public:
    explicit ScriptedListener(std::deque<std::shared_ptr<Wire>>* pending) : _pending(pending) {}
    knx::util::Result<void> open(uint16_t port) override
    {
        port_ = port;
        return knx::util::Result<void>::ok();
    }
    void close() override {}
    bool isOpen() const override { return true; }
    std::unique_ptr<knx::platform::TcpSocket> accept() override
    {
        if (_pending->empty()) return nullptr;
        auto wire = _pending->front();
        _pending->pop_front();
        return std::make_unique<ScriptedStream>(wire);
    }
    uint16_t port_{0};

private:
    std::deque<std::shared_ptr<Wire>>* _pending;
};

std::vector<uint8_t> frame(uint16_t service, size_t bodyBytes, uint8_t fill)
{
    const size_t total = 6 + bodyBytes;
    std::vector<uint8_t> out{0x06, 0x10, static_cast<uint8_t>(service >> 8), static_cast<uint8_t>(service),
                             static_cast<uint8_t>(total >> 8), static_cast<uint8_t>(total)};
    out.insert(out.end(), bodyBytes, fill);
    return out;
}

struct Fixture {
    std::deque<std::shared_ptr<Wire>> pending;
    std::vector<std::pair<uint8_t, std::vector<uint8_t>>> frames;
    std::vector<uint8_t> closed;
    bool inUse{false};
    uint32_t now{0};
    // Last, so it is destroyed first: closing its connections calls the handlers above.
    TcpServerEndpoint endpoint;

    Fixture()
    {
        endpoint.setClock([this]() { return now; });
        endpoint.setFrameHandler([this](uint8_t id, std::span<const uint8_t> f) {
            frames.emplace_back(id, std::vector<uint8_t>(f.begin(), f.end()));
        });
        endpoint.setClosedHandler([this](uint8_t id) { closed.push_back(id); });
        endpoint.setInUseQuery([this](uint8_t) { return inUse; });
        TEST_ASSERT_TRUE(endpoint.open(std::make_unique<ScriptedListener>(&pending), 3671).isOk());
    }

    std::shared_ptr<Wire> connect()
    {
        auto wire = std::make_shared<Wire>();
        pending.push_back(wire);
        endpoint.poll();
        return wire;
    }
};

void push(Wire& wire, const std::vector<uint8_t>& bytes)
{
    wire.toServer.insert(wire.toServer.end(), bytes.begin(), bytes.end());
}

} // namespace

void setUp(void) {}
void tearDown(void) {}

void test_frames_are_cut_out_of_the_stream_whatever_the_reads(void)
{
    Fixture f;
    auto wire = f.connect();
    const auto a = frame(0x0951, 40, 0xAA);
    const auto b = frame(0x0950, 3, 0xBB);
    push(*wire, a);
    push(*wire, b);
    f.endpoint.poll();
    TEST_ASSERT_EQUAL_UINT(2, f.frames.size());
    TEST_ASSERT_EQUAL_UINT8(1, f.frames[0].first);
    TEST_ASSERT_TRUE(f.frames[0].second == a);
    TEST_ASSERT_TRUE(f.frames[1].second == b);
}

void test_send_writes_on_the_connection(void)
{
    Fixture f;
    auto wire = f.connect();
    const auto a = frame(0x0952, 4, 0x11);
    TEST_ASSERT_TRUE(f.endpoint.send(1, a));
    TEST_ASSERT_TRUE(wire->fromServer == a);
    TEST_ASSERT_FALSE(f.endpoint.send(2, a));
}

void test_a_third_connection_is_not_created(void)
{
    Fixture f;
    auto first = f.connect();
    auto second = f.connect();
    auto third = f.connect();
    TEST_ASSERT_EQUAL_UINT(2, f.endpoint.connectionCount());
    TEST_ASSERT_TRUE(third->serverClosed);
    TEST_ASSERT_FALSE(first->serverClosed);
}

void test_a_stream_that_is_not_knxnetip_is_closed(void)
{
    Fixture f;
    auto wire = f.connect();
    push(*wire, {0x47, 0x45, 0x54, 0x20, 0x2F, 0x20, 0x48});  // "GET / H"
    f.endpoint.poll();
    TEST_ASSERT_TRUE(wire->serverClosed);
    TEST_ASSERT_EQUAL_UINT(1, f.closed.size());
    TEST_ASSERT_EQUAL_UINT(0, f.endpoint.connectionCount());
}

void test_the_client_closing_is_reported(void)
{
    Fixture f;
    auto wire = f.connect();
    wire->clientClosed = true;
    f.endpoint.poll();
    TEST_ASSERT_EQUAL_UINT(1, f.closed.size());
    TEST_ASSERT_EQUAL_UINT8(1, f.closed[0]);
}

void test_idle_connection_closes_after_10_s_unless_in_use(void)
{
    Fixture f;
    auto wire = f.connect();
    f.inUse = true;
    f.now += TcpServerEndpoint::kIdleTimeoutMs * 3;
    f.endpoint.poll();
    TEST_ASSERT_FALSE(wire->serverClosed);
    f.inUse = false;
    push(*wire, frame(0x0203, 8, 0));  // activity restarts the clock
    f.endpoint.poll();
    f.now += TcpServerEndpoint::kIdleTimeoutMs - 1;
    f.endpoint.poll();
    TEST_ASSERT_FALSE(wire->serverClosed);
    f.now += 1;
    f.endpoint.poll();
    TEST_ASSERT_TRUE(wire->serverClosed);
}

void test_close_ends_every_connection_and_tells_the_owner(void)
{
    Fixture f;
    auto a = f.connect();
    auto b = f.connect();
    f.endpoint.close();
    TEST_ASSERT_TRUE(a->serverClosed);
    TEST_ASSERT_TRUE(b->serverClosed);
    TEST_ASSERT_EQUAL_UINT(2, f.closed.size());
    TEST_ASSERT_FALSE(f.endpoint.isOpen());
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_frames_are_cut_out_of_the_stream_whatever_the_reads);
    RUN_TEST(test_send_writes_on_the_connection);
    RUN_TEST(test_a_third_connection_is_not_created);
    RUN_TEST(test_a_stream_that_is_not_knxnetip_is_closed);
    RUN_TEST(test_the_client_closing_is_reported);
    RUN_TEST(test_idle_connection_closes_after_10_s_unless_in_use);
    RUN_TEST(test_close_ends_every_connection_and_tells_the_owner);
    return UNITY_END();
}
