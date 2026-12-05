// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

// The KNXnet/IP Secure session server (03/08/09 §2.2.3), driven by the
// client half of the handshake (SecureSessionBootstrap), so both sides are
// held to one reading of the MACs and keys.

#include "unity.h"

#include "knx/netip/ip_secure/secure_session_server.hpp"

#if KNX_SECURE_ENABLED

#include "knx/netip/ip_secure/secure_session.hpp"
#include "knx/netip/ip_secure/secure_session_bootstrap.hpp"
#include "knx/netip/ip_secure/secure_wrapper.hpp"
#include "knx/security/data_secure.hpp"

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

using knx::SessionId;
using knx::UserId;
using knx::netip::ip_secure::SecureSession;
using knx::netip::ip_secure::SecureSessionBootstrap;
using knx::netip::ip_secure::SecureSessionServer;
using knx::netip::ip_secure::SecureWrapper;

namespace {

/// "In ex-factory state ... the passwords set to the empty string (resulting
/// in the fixed hash E9C304B914A35175FD7D1C673AB52FE1)" (§2.3.1.4.3).
constexpr SecureSession::UserPasswordKey kEmptyPasswordHash{0xE9, 0xC3, 0x04, 0xB9, 0x14, 0xA3, 0x51, 0x75,
                                                            0xFD, 0x7D, 0x1C, 0x67, 0x3A, 0xB5, 0x2F, 0xE1};
constexpr SecureSession::DeviceAuthenticationCode kDeviceCode{0x10, 0x21, 0x32, 0x43, 0x54, 0x65, 0x76, 0x87,
                                                              0x98, 0xA9, 0xBA, 0xCB, 0xDC, 0xED, 0xFE, 0x0F};
constexpr std::array<uint8_t, 6> kServerSerial{0x00, 0xFA, 0x12, 0x34, 0x56, 0x78};
constexpr std::array<uint8_t, 6> kClientSerial{0x00, 0xFA, 0xAA, 0xBB, 0xCC, 0xDD};
constexpr uint8_t kConnection = 3;

/// A DESCRIPTION_REQUEST with a TCP route-back HPAI: any KNXnet/IP frame that
/// is neither SESSION_AUTHENTICATE nor SESSION_STATUS.
constexpr std::array<uint8_t, 14> kDescriptionRequest{0x06, 0x10, 0x02, 0x03, 0x00, 0x0E, 0x08,
                                                      0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

struct Sent {
    uint8_t connection;
    std::vector<uint8_t> bytes;
};

struct Fixture {
    SecureSessionServer server;
    std::vector<Sent> sent;
    std::vector<std::vector<uint8_t>> delivered;
    std::vector<SecureSessionServer::SessionContext> deliveredFrom;
    std::vector<SecureSessionServer::SessionContext> closed;
    uint32_t now{1000};
    uint8_t randomCounter{0x40};

    Fixture()
    {
        server.setClock([this]() { return now; });
        server.setSerialNumber(kServerSerial);
        server.setRandomSource([this](std::span<uint8_t> out) {
            for (auto& b : out) b = randomCounter++;
        });
        server.setDeviceAuthenticationCodeSource([](SecureSession::DeviceAuthenticationCode& code) {
            code = kDeviceCode;
            return true;
        });
        server.setPasswordHashSource([](uint8_t user, SecureSession::UserPasswordKey& hash) {
            if (user != SecureSessionServer::kManagementUser) return false;
            hash = kEmptyPasswordHash;
            return true;
        });
        server.setFrameSender([this](uint8_t connection, std::span<const uint8_t> bytes) {
            sent.push_back({connection, std::vector<uint8_t>(bytes.begin(), bytes.end())});
            return true;
        });
        server.setFrameHandler([this](const SecureSessionServer::SessionContext& context, std::span<const uint8_t> f) {
            deliveredFrom.push_back(context);
            delivered.emplace_back(f.begin(), f.end());
        });
        server.setSessionClosedHandler(
            [this](const SecureSessionServer::SessionContext& context) { closed.push_back(context); });
    }
};

/// The client of one session.
struct Client {
    knx::security::X25519::Scalar secret{};
    SecureSession::PublicKey publicKey{};
    SecureSessionBootstrap::NegotiatedSession session{};

    explicit Client(uint8_t seed)
    {
        for (size_t i = 0; i < secret.size(); ++i) secret[i] = static_cast<uint8_t>(seed + 7 * i);
        TEST_ASSERT_TRUE(SecureSessionBootstrap::deriveClientPublicKey(secret, publicKey).isOk());
    }

    std::array<uint8_t, SecureSession::kSessionRequestFrameLen> request() const
    {
        std::array<uint8_t, SecureSession::kSessionRequestFrameLen> frame{};
        TEST_ASSERT_TRUE(SecureSession::encodeSessionRequest(publicKey, frame).isOk());
        return frame;
    }

    /// Check the SESSION_RESPONSE and answer it; the result is the wrapped
    /// SESSION_AUTHENTICATE.
    std::vector<uint8_t> authenticate(std::span<const uint8_t> response, std::string_view password, uint8_t user)
    {
        std::array<uint8_t, 128> out{};
        const auto request = SecureSessionBootstrap::buildAuthenticateRequest(
            secret,
            std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(password.data()), password.size()),
            UserId(user), kClientSerial, 0, publicKey, response, out, &kDeviceCode);
        TEST_ASSERT_TRUE(request.isOk());
        session = request.value().session;
        return std::vector<uint8_t>(out.begin(), out.begin() + request.value().wrappedFrameLength);
    }

    std::vector<uint8_t> wrap(std::span<const uint8_t> inner, uint64_t sequence)
    {
        std::array<uint8_t, SecureWrapper::kSeqLen> seq{};
        knx::security::writeSecureU48BE(seq, sequence);
        std::array<uint8_t, 256> out{};
        const auto wrapped = SecureWrapper::wrap(session.wrapperKey, session.sessionId, seq, kClientSerial,
                                                 {0x00, 0x00}, {0x00, 0x00, 0xFF, 0x00}, inner, out);
        TEST_ASSERT_TRUE(wrapped.isOk());
        return std::vector<uint8_t>(out.begin(), out.begin() + wrapped.value());
    }

    /// The status a wrapped SESSION_STATUS from the server carries; -1 if it
    /// does not verify.
    int status(const std::vector<uint8_t>& frame) const
    {
        std::array<uint8_t, 64> scratch{};
        const auto decoded = SecureSessionBootstrap::decodeSessionStatus(session.wrapperKey, session.sessionId,
                                                                         frame, scratch);
        return decoded.isOk() ? decoded.value() : -1;
    }

    std::vector<uint8_t> statusFrame(uint8_t status, uint64_t sequence)
    {
        std::array<uint8_t, SecureSession::kSessionStatusFrameLen> plain{};
        TEST_ASSERT_TRUE(SecureSession::encodeSessionStatus(status, plain).isOk());
        return wrap(plain, sequence);
    }
};

/// Open and authenticate a session for the management user.
void openSession(Fixture& f, Client& client, uint8_t connection = kConnection)
{
    const auto request = client.request();
    TEST_ASSERT_TRUE(f.server.handleFrame(connection, request));
    TEST_ASSERT_FALSE(f.sent.empty());
    const auto response = f.sent.back().bytes;
    TEST_ASSERT_EQUAL_UINT(SecureSession::kSessionResponseFrameLen, response.size());
    const auto authenticate = client.authenticate(response, "", SecureSessionServer::kManagementUser);
    TEST_ASSERT_TRUE(f.server.handleFrame(connection, authenticate));
    TEST_ASSERT_EQUAL_INT(SecureSessionServer::kStatusAuthenticationSuccess, client.status(f.sent.back().bytes));
}

} // namespace

void setUp(void) {}
void tearDown(void) {}

void test_empty_password_hash_is_the_one_the_standard_gives(void)
{
    SecureSession::UserPasswordKey derived{};
    TEST_ASSERT_TRUE(SecureSession::deriveUserPasswordKeyLatin1({}, derived).isOk());
    TEST_ASSERT_EQUAL_MEMORY(kEmptyPasswordHash.data(), derived.data(), derived.size());
}

void test_handshake_authenticates_the_management_user(void)
{
    Fixture f;
    Client client(0x11);
    openSession(f, client);
    TEST_ASSERT_EQUAL_UINT(1, f.server.sessionCount());
    // The client checked the SESSION_RESPONSE MAC against the Device
    // Authentication Code (buildAuthenticateRequest with &kDeviceCode).
    TEST_ASSERT_TRUE(client.session.sessionId.isValid());
}

void test_response_is_refused_by_a_client_with_another_device_code(void)
{
    Fixture f;
    Client client(0x12);
    TEST_ASSERT_TRUE(f.server.handleFrame(kConnection, client.request()));
    SecureSession::DeviceAuthenticationCode other = kDeviceCode;
    other[0] ^= 0x01;
    std::array<uint8_t, 128> out{};
    const auto request = SecureSessionBootstrap::buildAuthenticateRequest(
        client.secret, {}, UserId(1), kClientSerial, 0, client.publicKey, f.sent.back().bytes, out, &other);
    TEST_ASSERT_TRUE(request.isError());
}

void test_wrong_password_fails_and_ends_the_session(void)
{
    Fixture f;
    Client client(0x13);
    TEST_ASSERT_TRUE(f.server.handleFrame(kConnection, client.request()));
    const auto authenticate = client.authenticate(f.sent.back().bytes, "wrong", SecureSessionServer::kManagementUser);
    TEST_ASSERT_TRUE(f.server.handleFrame(kConnection, authenticate));
    TEST_ASSERT_EQUAL_INT(SecureSessionServer::kStatusAuthenticationFailed, client.status(f.sent.back().bytes));
    TEST_ASSERT_EQUAL_UINT(0, f.server.sessionCount());
    TEST_ASSERT_TRUE(f.closed.empty());  // never authenticated: nothing to close
}

void test_user_without_a_password_hash_and_reserved_users_fail(void)
{
    for (const uint8_t user : {uint8_t{0x02}, uint8_t{0x80}, uint8_t{0xFF}}) {
        Fixture f;
        Client client(0x14);
        TEST_ASSERT_TRUE(f.server.handleFrame(kConnection, client.request()));
        const auto authenticate = client.authenticate(f.sent.back().bytes, "", user);
        TEST_ASSERT_TRUE(f.server.handleFrame(kConnection, authenticate));
        TEST_ASSERT_EQUAL_INT(SecureSessionServer::kStatusAuthenticationFailed, client.status(f.sent.back().bytes));
        TEST_ASSERT_EQUAL_UINT(0, f.server.sessionCount());
    }
}

void test_frames_before_authentication_end_the_session_unauthenticated(void)
{
    Fixture f;
    Client client(0x15);
    TEST_ASSERT_TRUE(f.server.handleFrame(kConnection, client.request()));
    (void)client.authenticate(f.sent.back().bytes, "", 1);  // derive the key; do not send it
    TEST_ASSERT_TRUE(f.server.handleFrame(kConnection, client.wrap(kDescriptionRequest, 1)));
    TEST_ASSERT_EQUAL_INT(SecureSessionServer::kStatusUnauthenticated, client.status(f.sent.back().bytes));
    TEST_ASSERT_EQUAL_UINT(0, f.server.sessionCount());
    TEST_ASSERT_TRUE(f.delivered.empty());
}

void test_authenticated_frames_reach_the_owner_and_answers_go_back_wrapped(void)
{
    Fixture f;
    Client client(0x16);
    openSession(f, client);
    TEST_ASSERT_TRUE(f.server.handleFrame(kConnection, client.wrap(kDescriptionRequest, 1)));
    TEST_ASSERT_EQUAL_UINT(1, f.delivered.size());
    TEST_ASSERT_EQUAL_MEMORY(kDescriptionRequest.data(), f.delivered[0].data(), kDescriptionRequest.size());
    TEST_ASSERT_EQUAL_UINT8(1, f.deliveredFrom[0].userId.value());
    TEST_ASSERT_EQUAL_UINT8(kConnection, f.deliveredFrom[0].connection);

    TEST_ASSERT_TRUE(f.server.send(f.deliveredFrom[0], kDescriptionRequest).isOk());
    std::array<uint8_t, 64> plain{};
    const auto unwrapped =
        SecureWrapper::unwrapAndVerify(client.session.wrapperKey, client.session.sessionId, f.sent.back().bytes, plain);
    TEST_ASSERT_TRUE(unwrapped.isOk());
    TEST_ASSERT_EQUAL_UINT(kDescriptionRequest.size(), unwrapped.value());
    TEST_ASSERT_EQUAL_MEMORY(kDescriptionRequest.data(), plain.data(), kDescriptionRequest.size());
    // The server's sequence counts up from 0: the status was 0, this is 1.
    TEST_ASSERT_EQUAL_UINT64(1, SecureWrapper::sequenceOf(f.sent.back().bytes));
}

void test_replayed_or_older_frames_are_discarded(void)
{
    Fixture f;
    Client client(0x17);
    openSession(f, client);
    const auto frame = client.wrap(kDescriptionRequest, 5);
    TEST_ASSERT_TRUE(f.server.handleFrame(kConnection, frame));
    TEST_ASSERT_TRUE(f.server.handleFrame(kConnection, frame));
    TEST_ASSERT_TRUE(f.server.handleFrame(kConnection, client.wrap(kDescriptionRequest, 4)));
    TEST_ASSERT_EQUAL_UINT(1, f.delivered.size());
    // Gaps are fine (§2.2.3.3).
    TEST_ASSERT_TRUE(f.server.handleFrame(kConnection, client.wrap(kDescriptionRequest, 9)));
    TEST_ASSERT_EQUAL_UINT(2, f.delivered.size());
}

void test_tampered_or_foreign_wrappers_are_discarded(void)
{
    Fixture f;
    Client client(0x18);
    openSession(f, client);
    auto frame = client.wrap(kDescriptionRequest, 1);
    frame[frame.size() - 1] ^= 0x01;
    const size_t sentBefore = f.sent.size();
    TEST_ASSERT_TRUE(f.server.handleFrame(kConnection, frame));
    // Another TCP connection has no such session (03/08/02 §6.5.1.2).
    TEST_ASSERT_TRUE(f.server.handleFrame(kConnection + 1, client.wrap(kDescriptionRequest, 2)));
    TEST_ASSERT_TRUE(f.delivered.empty());
    TEST_ASSERT_EQUAL_UINT(sentBefore, f.sent.size());
    TEST_ASSERT_EQUAL_UINT(1, f.server.sessionCount());
}

void test_session_request_must_be_46_octets_with_a_tcp_route_back_hpai(void)
{
    Fixture f;
    Client client(0x19);
    auto request = client.request();
    request[7] = 0x01;  // UDP
    TEST_ASSERT_TRUE(f.server.handleFrame(kConnection, request));
    TEST_ASSERT_TRUE(f.sent.empty());
    const auto valid = client.request();
    std::vector<uint8_t> longer(valid.begin(), valid.end());
    longer.push_back(0);
    longer[5] = static_cast<uint8_t>(longer.size());
    TEST_ASSERT_TRUE(f.server.handleFrame(kConnection, longer));
    TEST_ASSERT_TRUE(f.sent.empty());
    TEST_ASSERT_EQUAL_UINT(0, f.server.sessionCount());
}

void test_plain_frames_are_left_to_the_owner(void)
{
    Fixture f;
    TEST_ASSERT_FALSE(f.server.handleFrame(kConnection, kDescriptionRequest));
}

void test_unauthenticated_session_times_out_after_10_s(void)
{
    Fixture f;
    Client client(0x1A);
    TEST_ASSERT_TRUE(f.server.handleFrame(kConnection, client.request()));
    (void)client.authenticate(f.sent.back().bytes, "", 1);
    f.now += SecureSessionServer::kAuthenticationTimeoutMs - 1;
    f.server.poll();
    TEST_ASSERT_EQUAL_UINT(1, f.server.sessionCount());
    f.now += 1;
    f.server.poll();
    TEST_ASSERT_EQUAL_UINT(0, f.server.sessionCount());
    TEST_ASSERT_EQUAL_INT(SecureSessionServer::kStatusTimeout, client.status(f.sent.back().bytes));
}

void test_authenticated_session_lives_60_s_after_its_last_frame_and_keepalive_extends_it(void)
{
    Fixture f;
    Client client(0x1B);
    openSession(f, client);
    f.now += 50'000;
    TEST_ASSERT_TRUE(f.server.handleFrame(kConnection, client.statusFrame(SecureSessionServer::kStatusKeepAlive, 1)));
    f.now += 50'000;
    f.server.poll();
    TEST_ASSERT_EQUAL_UINT(1, f.server.sessionCount());
    f.now += 10'000;
    f.server.poll();
    TEST_ASSERT_EQUAL_UINT(0, f.server.sessionCount());
    TEST_ASSERT_EQUAL_INT(SecureSessionServer::kStatusTimeout, client.status(f.sent.back().bytes));
    TEST_ASSERT_EQUAL_UINT(1, f.closed.size());
}

void test_close_is_answered_with_close_and_ends_the_session(void)
{
    Fixture f;
    Client client(0x1C);
    openSession(f, client);
    TEST_ASSERT_TRUE(f.server.handleFrame(kConnection, client.statusFrame(SecureSessionServer::kStatusClose, 1)));
    TEST_ASSERT_EQUAL_INT(SecureSessionServer::kStatusClose, client.status(f.sent.back().bytes));
    TEST_ASSERT_EQUAL_UINT(0, f.server.sessionCount());
    TEST_ASSERT_EQUAL_UINT(1, f.closed.size());
    TEST_ASSERT_EQUAL_UINT16(client.session.sessionId.value(), f.closed[0].sessionId.value());
}

void test_tcp_close_ends_its_sessions_silently(void)
{
    Fixture f;
    Client first(0x1D);
    Client second(0x2D);
    openSession(f, first, 1);
    openSession(f, second, 2);
    TEST_ASSERT_NOT_EQUAL(first.session.sessionId.value(), second.session.sessionId.value());
    const size_t sentBefore = f.sent.size();
    f.server.connectionClosed(1);
    TEST_ASSERT_EQUAL_UINT(sentBefore, f.sent.size());
    TEST_ASSERT_FALSE(f.server.hasSessionOn(1));
    TEST_ASSERT_TRUE(f.server.hasSessionOn(2));
    TEST_ASSERT_EQUAL_UINT(1, f.closed.size());
}

void test_no_free_session_discards_the_request(void)
{
    Fixture f;
    Client a(0x21), b(0x22), c(0x23);
    TEST_ASSERT_TRUE(f.server.handleFrame(1, a.request()));
    TEST_ASSERT_TRUE(f.server.handleFrame(1, b.request()));
    const size_t sentBefore = f.sent.size();
    TEST_ASSERT_TRUE(f.server.handleFrame(1, c.request()));
    TEST_ASSERT_EQUAL_UINT(sentBefore, f.sent.size());
    TEST_ASSERT_EQUAL_UINT(SecureSessionServer::kMaxSessions, f.server.sessionCount());
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_empty_password_hash_is_the_one_the_standard_gives);
    RUN_TEST(test_handshake_authenticates_the_management_user);
    RUN_TEST(test_response_is_refused_by_a_client_with_another_device_code);
    RUN_TEST(test_wrong_password_fails_and_ends_the_session);
    RUN_TEST(test_user_without_a_password_hash_and_reserved_users_fail);
    RUN_TEST(test_frames_before_authentication_end_the_session_unauthenticated);
    RUN_TEST(test_authenticated_frames_reach_the_owner_and_answers_go_back_wrapped);
    RUN_TEST(test_replayed_or_older_frames_are_discarded);
    RUN_TEST(test_tampered_or_foreign_wrappers_are_discarded);
    RUN_TEST(test_session_request_must_be_46_octets_with_a_tcp_route_back_hpai);
    RUN_TEST(test_plain_frames_are_left_to_the_owner);
    RUN_TEST(test_unauthenticated_session_times_out_after_10_s);
    RUN_TEST(test_authenticated_session_lives_60_s_after_its_last_frame_and_keepalive_extends_it);
    RUN_TEST(test_close_is_answered_with_close_and_ends_the_session);
    RUN_TEST(test_tcp_close_ends_its_sessions_silently);
    RUN_TEST(test_no_free_session_discards_the_request);
    return UNITY_END();
}

#else

int main(void)
{
    return 0;
}

#endif
