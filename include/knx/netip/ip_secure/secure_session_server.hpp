// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

#pragma once

/**
 * @file secure_session_server.hpp
 * @brief The server side of KNXnet/IP Secure unicast sessions (03/08/09 §2.2.3).
 *
 * A client opens a session with SESSION_REQUEST (its ECDH public value X);
 * the server answers SESSION_RESPONSE with a new Secure Session Identifier, its
 * own fresh public value Y and a MAC under the Device Authentication Code. The
 * client then authenticates a user with SESSION_AUTHENTICATE inside a
 * SECURE_WRAPPER under the session key, SHA-256(ECDH(X, Y)) truncated to 128
 * bits, and the server answers SESSION_STATUS. From then on every KNXnet/IP
 * frame of the session travels in a SECURE_WRAPPER under that key.
 *
 * This class is the session state machine of §2.2.3.5.2 and nothing else. It
 * does not know the transport: the owner hands it each complete KNXnet/IP frame
 * received on a stream connection (TCP, §2.2.3.3: "secure unicast sessions
 * must use TCP and must not use UDP"), and gets back what to send on which
 * connection. The frames a session carries once authenticated are handed to
 * the owner's FrameHandler in plain, with the session they came through; the
 * owner answers through send(), which wraps them.
 *
 * Timing: an unauthenticated session lives 10 s, an authenticated one 60 s
 * after its last valid frame (timeoutAuthentication, timeoutSession). poll()
 * expires them; call it from the same task as handleFrame().
 */

#include "knx/config.hpp"
#include "knx/types.hpp"
#include "knx/util/inplace_function.hpp"
#include "knx/util/result.hpp"

#if KNX_SECURE_ENABLED

#include "knx/netip/ip_secure/secure_session.hpp"
#include "knx/netip/random_source.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace knx {
namespace netip {
namespace ip_secure {

class SecureSessionServer {
public:
    /// The stream connection a frame arrived on, as the owner numbers them.
    using ConnectionId = uint8_t;

    static constexpr size_t kMaxSessions = 2;
    static constexpr uint32_t kAuthenticationTimeoutMs = 10'000;
    static constexpr uint32_t kSessionTimeoutMs = 60'000;
    /// The largest KNXnet/IP frame a session carries.
    static constexpr size_t kMaxInnerFrame = 288;

    /// The management user (03/08/09 §2.3.1.4: "the first entry shall always
    /// be reserved for the Management Client granting full access").
    static constexpr uint8_t kManagementUser = 0x01;

    enum Status : uint8_t {
        kStatusAuthenticationSuccess = 0x00,
        kStatusAuthenticationFailed = 0x01,
        kStatusUnauthenticated = 0x02,
        kStatusTimeout = 0x03,
        kStatusKeepAlive = 0x04,
        kStatusClose = 0x05,
    };

    /// An authenticated session, as the frames it carries are attributed.
    struct SessionContext {
        ConnectionId connection{0};
        SessionId sessionId{SessionId::invalid()};
        UserId userId{UserId(0)};
    };

    using FrameSender = util::InplaceFunction<bool(ConnectionId, std::span<const uint8_t>),
                                              ::knx::config::callbackBytes(32)>;
    using FrameHandler = util::InplaceFunction<void(const SessionContext&, std::span<const uint8_t>),
                                               ::knx::config::callbackBytes(32)>;
    using SessionClosedHandler = util::InplaceFunction<void(const SessionContext&),
                                                       ::knx::config::callbackBytes(32)>;
    /// The Device Authentication Code in force (PID_DEVICE_AUTHENTICATION_CODE,
    /// ex factory the FDSK); false when the device has none, which refuses
    /// every session.
    using DeviceAuthenticationCodeSource =
        util::InplaceFunction<bool(SecureSession::DeviceAuthenticationCode&), ::knx::config::callbackBytes(32)>;
    /// The password hash of a user (PID_PASSWORD_HASHES); false when the user
    /// has none.
    using PasswordHashSource = util::InplaceFunction<bool(uint8_t userId, SecureSession::UserPasswordKey&),
                                                     ::knx::config::callbackBytes(32)>;
    using Clock = util::InplaceFunction<uint32_t(), ::knx::config::callbackBytes(16)>;

    SecureSessionServer() = default;
    ~SecureSessionServer();
    SecureSessionServer(const SecureSessionServer&) = delete;
    SecureSessionServer& operator=(const SecureSessionServer&) = delete;

    void setFrameSender(FrameSender sender) { _send = std::move(sender); }
    void setFrameHandler(FrameHandler handler) { _deliver = std::move(handler); }
    void setSessionClosedHandler(SessionClosedHandler handler) { _closed = std::move(handler); }
    void setDeviceAuthenticationCodeSource(DeviceAuthenticationCodeSource source) { _deviceCode = std::move(source); }
    void setPasswordHashSource(PasswordHashSource source) { _passwordHash = std::move(source); }
    /// Key material: a cryptographic source (the platform RNG), not the
    /// routing fallback.
    void setRandomSource(RandomBytesSource source) { _random = std::move(source); }
    void setClock(Clock clock) { _clock = std::move(clock); }
    /// The serial number this server puts in the security information of the
    /// frames it sends.
    void setSerialNumber(const std::array<uint8_t, 6>& serial) { _serial = serial; }

    /// Offer one complete KNXnet/IP frame received on @p connection. Returns
    /// true when it was a session frame (SESSION_REQUEST or SECURE_WRAPPER),
    /// whatever became of it; false for anything else, which the owner
    /// handles as plain KNXnet/IP.
    bool handleFrame(ConnectionId connection, std::span<const uint8_t> frame);

    /// Wrap @p frame for the session in @p context and send it.
    util::Result<void> send(const SessionContext& context, std::span<const uint8_t> frame);

    /// The stream connection closed: its sessions end without a word
    /// (03/08/02 §6.5.1.2).
    void connectionClosed(ConnectionId connection);

    /// Expire sessions whose timer ran out.
    void poll();

    /// End every session with STATUS_CLOSE.
    void closeAll();

    size_t sessionCount() const;
    bool hasSessionOn(ConnectionId connection) const;

private:
    enum class State : uint8_t { Idle, Unauthenticated, Authenticated };

    struct Session {
        State state{State::Idle};
        ConnectionId connection{0};
        SessionId id{SessionId::invalid()};
        uint8_t userId{0};
        SecureSession::SessionKey key{};
        /// X ^ Y, all SESSION_AUTHENTICATE needs of the two public values.
        std::array<uint8_t, SecureSession::kPublicKeyLen> clientXorServer{};
        /// The client's X, to recompute the SESSION_AUTHENTICATE MAC.
        SecureSession::PublicKey clientPublic{};
        SecureSession::PublicKey serverPublic{};
        uint64_t sendSequence{0};
        uint64_t lastReceivedSequence{0};
        bool received{false};
        uint32_t timerStartMs{0};
        uint32_t timeoutMs{0};
    };

    uint32_t now() const;
    Session* find(ConnectionId connection, SessionId id);
    SessionId allocateSessionId() const;
    void handleSessionRequest(ConnectionId connection, std::span<const uint8_t> frame);
    void handleWrapper(ConnectionId connection, std::span<const uint8_t> frame);
    void handleAuthenticate(Session& session, std::span<const uint8_t> inner);
    bool authenticates(const Session& session, std::span<const uint8_t> inner) const;
    void sendStatus(Session& session, uint8_t status);
    /// End @p session, telling the owner when it was authenticated, and
    /// erase its key.
    void release(Session& session);
    util::Result<void> sendWrapped(Session& session, std::span<const uint8_t> inner);

    std::array<Session, kMaxSessions> _sessions{};
    std::array<uint8_t, 6> _serial{};
    std::array<uint8_t, kMaxInnerFrame> _plain{};
    std::array<uint8_t, kMaxInnerFrame + 38> _wrapped{};
    mutable uint16_t _nextSessionId{1};

    FrameSender _send{};
    FrameHandler _deliver{};
    SessionClosedHandler _closed{};
    DeviceAuthenticationCodeSource _deviceCode{};
    PasswordHashSource _passwordHash{};
    RandomBytesSource _random{};
    Clock _clock{};
};

} // namespace ip_secure
} // namespace netip
} // namespace knx

#endif // KNX_SECURE_ENABLED
