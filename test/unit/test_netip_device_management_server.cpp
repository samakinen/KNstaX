// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file test_netip_device_management_server.cpp
 * @brief The KNXnet/IP Device Management server protocol (03/08/03), driven
 *        datagram by datagram with the socket replaced by a capture.
 */

#include "unity.h"

#include "knx/netip/device_management_server.hpp"

#include <cstdint>
#include <vector>

using namespace knx;
using netip::DeviceManagementServer;

namespace {

const IpAddress kClient = IpAddress::fromOctets(192, 168, 1, 50);
constexpr uint16_t kClientControlPort = 50000;
constexpr uint16_t kClientDataPort = 50001;
const IpAddress kDevice = IpAddress::fromOctets(192, 168, 1, 20);

struct Sent {
    IpAddress address;
    uint16_t port;
    std::vector<uint8_t> datagram;

    uint16_t service() const { return static_cast<uint16_t>((datagram[2] << 8) | datagram[3]); }
};

struct Fixture {
    DeviceManagementServer server;
    std::vector<Sent> sent;
    bool plainAllowed{true};
    int notified{0};
    uint32_t now{1000};

    Fixture()
    {
        server.setDatagramSender([this](IpAddress address, uint16_t port, std::span<const uint8_t> datagram) {
            sent.push_back(Sent{address, port, std::vector<uint8_t>(datagram.begin(), datagram.end())});
        });
        server.setPlainAccessCheck([this]() { return plainAllowed; });
        server.setRequestNotifier([this]() { ++notified; });
        server.setLocalEndpoint(kDevice, 3671);
        server.setClock([this]() { return now; });
    }

    bool feed(const std::vector<uint8_t>& datagram)
    {
        return server.handleDatagram(datagram, kClient, kClientControlPort);
    }
};

void appendHpai(std::vector<uint8_t>& out, uint8_t protocol, uint16_t port)
{
    out.insert(out.end(), {0x08, protocol, 192, 168, 1, 50, static_cast<uint8_t>(port >> 8),
                           static_cast<uint8_t>(port & 0xFF)});
}

std::vector<uint8_t> withHeader(uint16_t service, std::vector<uint8_t> body)
{
    const size_t total = body.size() + 6;
    std::vector<uint8_t> out{0x06, 0x10, static_cast<uint8_t>(service >> 8), static_cast<uint8_t>(service & 0xFF),
                             static_cast<uint8_t>(total >> 8), static_cast<uint8_t>(total & 0xFF)};
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

std::vector<uint8_t> connectRequest(uint8_t connectionType, uint8_t protocol = 0x01)
{
    std::vector<uint8_t> body;
    appendHpai(body, protocol, kClientControlPort);
    appendHpai(body, protocol, kClientDataPort);
    body.insert(body.end(), {0x02, connectionType});
    return withHeader(0x0205, body);
}

std::vector<uint8_t> channelRequest(uint16_t service, uint8_t channel)
{
    std::vector<uint8_t> body{channel, 0x00};
    appendHpai(body, 0x01, kClientControlPort);
    return withHeader(service, body);
}

std::vector<uint8_t> configurationRequest(uint8_t channel, uint8_t sequence, std::vector<uint8_t> cemi)
{
    std::vector<uint8_t> body{0x04, channel, sequence, 0x00};
    body.insert(body.end(), cemi.begin(), cemi.end());
    return withHeader(0x0310, body);
}

std::vector<uint8_t> configurationAck(uint8_t channel, uint8_t sequence, uint8_t status = 0x00)
{
    return withHeader(0x0311, {0x04, channel, sequence, status});
}

const std::vector<uint8_t> kPropRead{0xFC, 0x00, 0x00, 0x01, 0x0B, 0x10, 0x01};
const std::vector<uint8_t> kPropReadCon{0xFB, 0x00, 0x00, 0x01, 0x0B, 0x10, 0x01, 0x00, 0xFA, 0, 0, 0, 1};

uint8_t connect(Fixture& f)
{
    TEST_ASSERT_TRUE(f.feed(connectRequest(0x03)));
    TEST_ASSERT_EQUAL_UINT32(1, f.sent.size());
    const auto& response = f.sent.back();
    TEST_ASSERT_EQUAL_HEX16(0x0206, response.service());
    TEST_ASSERT_EQUAL_HEX8(0x00, response.datagram[7]);
    const uint8_t channel = response.datagram[6];
    f.sent.clear();
    return channel;
}

} // namespace

void setUp(void) {}
void tearDown(void) {}

void test_connect_answers_with_the_device_hpai_and_the_two_octet_crd(void)
{
    Fixture f;
    TEST_ASSERT_TRUE(f.feed(connectRequest(0x03)));
    TEST_ASSERT_EQUAL_UINT32(1, f.sent.size());
    const auto& response = f.sent[0];
    TEST_ASSERT_TRUE(response.address == kClient);
    TEST_ASSERT_EQUAL_UINT16(kClientControlPort, response.port);
    const std::vector<uint8_t> expected{0x06, 0x10, 0x02, 0x06, 0x00, 0x12, 0x01, 0x00,
                                        0x08, 0x01, 192,  168,  1,    20,   0x0E, 0x57,
                                        0x02, 0x03};
    TEST_ASSERT_EQUAL_UINT32(expected.size(), response.datagram.size());
    TEST_ASSERT_EQUAL_MEMORY(expected.data(), response.datagram.data(), expected.size());
    TEST_ASSERT_EQUAL_UINT32(1, f.server.activeConnectionCount());
}

void test_other_connection_types_are_refused(void)
{
    Fixture f;
    TEST_ASSERT_TRUE(f.feed(connectRequest(0x04)));
    TEST_ASSERT_EQUAL_UINT32(1, f.sent.size());
    TEST_ASSERT_EQUAL_HEX8(0x22, f.sent[0].datagram[7]);  // E_CONNECTION_TYPE
    TEST_ASSERT_EQUAL_UINT32(0, f.server.activeConnectionCount());
}

void test_plain_connection_refused_while_the_family_is_secured(void)
{
    Fixture f;
    f.plainAllowed = false;
    TEST_ASSERT_TRUE(f.feed(connectRequest(0x03)));
    TEST_ASSERT_EQUAL_UINT32(1, f.sent.size());
    TEST_ASSERT_NOT_EQUAL(0x00, f.sent[0].datagram[7]);
    TEST_ASSERT_EQUAL_UINT32(0, f.server.activeConnectionCount());
}

void test_a_tcp_hpai_over_udp_is_ignored(void)
{
    Fixture f;
    TEST_ASSERT_TRUE(f.feed(connectRequest(0x03, 0x02)));
    TEST_ASSERT_EQUAL_UINT32(0, f.sent.size());
    TEST_ASSERT_EQUAL_UINT32(0, f.server.activeConnectionCount());
}

void test_no_more_connections_than_slots(void)
{
    Fixture f;
    for (size_t i = 0; i < DeviceManagementServer::kMaxConnections; ++i) {
        (void)connect(f);
    }
    TEST_ASSERT_TRUE(f.feed(connectRequest(0x03)));
    TEST_ASSERT_EQUAL_HEX8(0x24, f.sent.back().datagram[7]);  // E_NO_MORE_CONNECTIONS
}

void test_request_is_acknowledged_and_queued_for_the_stack(void)
{
    Fixture f;
    const uint8_t channel = connect(f);
    TEST_ASSERT_TRUE(f.feed(configurationRequest(channel, 0, kPropRead)));
    TEST_ASSERT_EQUAL_UINT32(1, f.sent.size());
    const std::vector<uint8_t> ack{0x06, 0x10, 0x03, 0x11, 0x00, 0x0A, 0x04, channel, 0x00, 0x00};
    TEST_ASSERT_EQUAL_MEMORY(ack.data(), f.sent[0].datagram.data(), ack.size());
    TEST_ASSERT_EQUAL_UINT16(kClientDataPort, f.sent[0].port);
    TEST_ASSERT_EQUAL_INT(1, f.notified);

    DeviceManagementServer::Request request;
    TEST_ASSERT_TRUE(f.server.takeRequest(request));
    TEST_ASSERT_EQUAL_UINT8(channel, request.channelId.value());
    TEST_ASSERT_EQUAL_UINT32(kPropRead.size(), request.cemi.size());
    TEST_ASSERT_EQUAL_MEMORY(kPropRead.data(), request.cemi.data(), kPropRead.size());
    TEST_ASSERT_FALSE(f.server.takeRequest(request));
}

void test_repeated_request_is_acknowledged_again_but_not_processed_twice(void)
{
    Fixture f;
    const uint8_t channel = connect(f);
    TEST_ASSERT_TRUE(f.feed(configurationRequest(channel, 0, kPropRead)));
    TEST_ASSERT_TRUE(f.feed(configurationRequest(channel, 0, kPropRead)));
    TEST_ASSERT_EQUAL_UINT32(2, f.sent.size());
    TEST_ASSERT_EQUAL_HEX16(0x0311, f.sent[1].service());

    DeviceManagementServer::Request request;
    TEST_ASSERT_TRUE(f.server.takeRequest(request));
    TEST_ASSERT_FALSE(f.server.takeRequest(request));
}

void test_unexpected_sequence_is_discarded_without_ack(void)
{
    Fixture f;
    const uint8_t channel = connect(f);
    TEST_ASSERT_TRUE(f.feed(configurationRequest(channel, 5, kPropRead)));
    TEST_ASSERT_EQUAL_UINT32(0, f.sent.size());
    DeviceManagementServer::Request request;
    TEST_ASSERT_FALSE(f.server.takeRequest(request));
}

void test_request_on_an_unknown_channel_is_dropped(void)
{
    Fixture f;
    TEST_ASSERT_TRUE(f.feed(configurationRequest(9, 0, kPropRead)));
    TEST_ASSERT_EQUAL_UINT32(0, f.sent.size());
}

void test_confirmation_goes_out_in_a_request_of_the_server_and_waits_for_its_ack(void)
{
    Fixture f;
    const uint8_t channel = connect(f);
    TEST_ASSERT_TRUE(f.server.submitResponse(ChannelId(channel), kPropReadCon).isOk());
    TEST_ASSERT_TRUE(f.server.submitResponse(ChannelId(channel), kPropReadCon).isOk());
    TEST_ASSERT_EQUAL_UINT32(1, f.sent.size());  // the second waits for the first ACK
    const auto& first = f.sent[0];
    TEST_ASSERT_EQUAL_HEX16(0x0310, first.service());
    TEST_ASSERT_EQUAL_UINT16(kClientDataPort, first.port);
    TEST_ASSERT_EQUAL_HEX8(channel, first.datagram[7]);
    TEST_ASSERT_EQUAL_HEX8(0x00, first.datagram[8]);  // sequence
    TEST_ASSERT_EQUAL_MEMORY(kPropReadCon.data(), first.datagram.data() + 10, kPropReadCon.size());

    TEST_ASSERT_TRUE(f.feed(configurationAck(channel, 0)));
    TEST_ASSERT_EQUAL_UINT32(2, f.sent.size());
    TEST_ASSERT_EQUAL_HEX8(0x01, f.sent[1].datagram[8]);  // next sequence
}

void test_unacknowledged_confirmation_is_repeated_then_the_connection_closed(void)
{
    Fixture f;
    const uint8_t channel = connect(f);
    TEST_ASSERT_TRUE(f.server.submitResponse(ChannelId(channel), kPropReadCon).isOk());
    for (uint8_t i = 0; i < DeviceManagementServer::kRepetitions; ++i) {
        f.now += DeviceManagementServer::kRequestTimeoutMs;
        f.server.poll();
        TEST_ASSERT_EQUAL_UINT32(2u + i, f.sent.size());
        TEST_ASSERT_EQUAL_HEX16(0x0310, f.sent.back().service());
        TEST_ASSERT_EQUAL_HEX8(0x00, f.sent.back().datagram[8]);  // same sequence
    }
    f.now += DeviceManagementServer::kRequestTimeoutMs;
    f.server.poll();
    TEST_ASSERT_EQUAL_HEX16(0x0209, f.sent.back().service());  // DISCONNECT_REQUEST
    TEST_ASSERT_EQUAL_UINT16(kClientControlPort, f.sent.back().port);
    TEST_ASSERT_EQUAL_UINT32(0, f.server.activeConnectionCount());
}

void test_heartbeat_keeps_the_connection_and_silence_ends_it(void)
{
    Fixture f;
    const uint8_t channel = connect(f);
    f.now += DeviceManagementServer::kConnectionAliveTimeoutMs - 1000;
    TEST_ASSERT_TRUE(f.feed(channelRequest(0x0207, channel)));
    TEST_ASSERT_EQUAL_HEX16(0x0208, f.sent.back().service());
    TEST_ASSERT_EQUAL_HEX8(0x00, f.sent.back().datagram[7]);
    f.now += 2000;
    f.server.poll();
    TEST_ASSERT_EQUAL_UINT32(1, f.server.activeConnectionCount());

    f.now += DeviceManagementServer::kConnectionAliveTimeoutMs;
    f.server.poll();
    TEST_ASSERT_EQUAL_UINT32(0, f.server.activeConnectionCount());
    TEST_ASSERT_EQUAL_HEX16(0x0209, f.sent.back().service());
}

void test_heartbeat_for_an_unknown_channel_is_connection_id_error(void)
{
    Fixture f;
    TEST_ASSERT_TRUE(f.feed(channelRequest(0x0207, 7)));
    TEST_ASSERT_EQUAL_HEX16(0x0208, f.sent.back().service());
    TEST_ASSERT_EQUAL_HEX8(0x21, f.sent.back().datagram[7]);  // E_CONNECTION_ID
}

void test_client_disconnect_closes_and_drops_unanswered_requests(void)
{
    Fixture f;
    const uint8_t channel = connect(f);
    TEST_ASSERT_TRUE(f.feed(configurationRequest(channel, 0, kPropRead)));
    TEST_ASSERT_TRUE(f.feed(channelRequest(0x0209, channel)));
    TEST_ASSERT_EQUAL_HEX16(0x020A, f.sent.back().service());
    TEST_ASSERT_EQUAL_HEX8(0x00, f.sent.back().datagram[7]);
    TEST_ASSERT_EQUAL_UINT32(0, f.server.activeConnectionCount());
    DeviceManagementServer::Request request;
    TEST_ASSERT_FALSE(f.server.takeRequest(request));
    TEST_ASSERT_TRUE(f.server.submitResponse(ChannelId(channel), kPropReadCon).isError());
}

void test_other_services_are_left_to_the_caller(void)
{
    Fixture f;
    // SEARCH_REQUEST
    std::vector<uint8_t> body;
    appendHpai(body, 0x01, kClientControlPort);
    TEST_ASSERT_FALSE(f.feed(withHeader(0x0201, body)));
    TEST_ASSERT_EQUAL_UINT32(0, f.sent.size());
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_connect_answers_with_the_device_hpai_and_the_two_octet_crd);
    RUN_TEST(test_other_connection_types_are_refused);
    RUN_TEST(test_plain_connection_refused_while_the_family_is_secured);
    RUN_TEST(test_a_tcp_hpai_over_udp_is_ignored);
    RUN_TEST(test_no_more_connections_than_slots);
    RUN_TEST(test_request_is_acknowledged_and_queued_for_the_stack);
    RUN_TEST(test_repeated_request_is_acknowledged_again_but_not_processed_twice);
    RUN_TEST(test_unexpected_sequence_is_discarded_without_ack);
    RUN_TEST(test_request_on_an_unknown_channel_is_dropped);
    RUN_TEST(test_confirmation_goes_out_in_a_request_of_the_server_and_waits_for_its_ack);
    RUN_TEST(test_unacknowledged_confirmation_is_repeated_then_the_connection_closed);
    RUN_TEST(test_heartbeat_keeps_the_connection_and_silence_ends_it);
    RUN_TEST(test_heartbeat_for_an_unknown_channel_is_connection_id_error);
    RUN_TEST(test_client_disconnect_closes_and_drops_unanswered_requests);
    RUN_TEST(test_other_services_are_left_to_the_caller);
    return UNITY_END();
}
