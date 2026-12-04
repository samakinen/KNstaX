// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

#include "knx/netip/ip_secure/secure_session_server.hpp"

#if KNX_SECURE_ENABLED

#include "knx/netip/ip_secure/secure_wrapper.hpp"
#include "knx/security/data_secure.hpp"
#include "knx/security/x25519.hpp"
#include "knx/util/log.hpp"
#include "knx/util/timing_utils.hpp"

#include <algorithm>

namespace knx {
namespace netip {
namespace ip_secure {

namespace {

constexpr const char* TAG = "SecureSessionServer";

constexpr size_t kHeaderLen = SecureSession::kHeaderLen;
/// SESSION_REQUEST: header, TCP HPAI, X (§2.2.3.6.4: "a fixed length of 46
/// octets").
constexpr size_t kSessionRequestLen = 46;
/// The control endpoint HPAI of a SESSION_REQUEST must be TCP route back.
constexpr std::array<uint8_t, 8> kTcpRouteBack{0x08, 0x02, 0, 0, 0, 0, 0, 0};
/// Unicast security information: tag 0, Ctr0 suffix 00 00 FF 00.
constexpr std::array<uint8_t, SecureWrapper::kTagLen> kUnicastTag{0x00, 0x00};
constexpr std::array<uint8_t, 4> kUnicastCounterSuffix{0x00, 0x00, 0xFF, 0x00};
constexpr uint64_t kSequenceMask = 0xFFFF'FFFF'FFFFULL;

uint16_t serviceOf(std::span<const uint8_t> frame)
{
    return static_cast<uint16_t>((frame[2] << 8) | frame[3]);
}

/// A KNXnet/IP header that is well formed and agrees with the frame length.
bool headerValid(std::span<const uint8_t> frame)
{
    if (frame.size() < kHeaderLen || frame[0] != kHeaderLen || frame[1] != SecureSession::kVersion) {
        return false;
    }
    return static_cast<size_t>((frame[4] << 8) | frame[5]) == frame.size();
}

template <size_t N>
void wipe(std::array<uint8_t, N>& bytes)
{
    volatile uint8_t* p = bytes.data();
    for (size_t i = 0; i < N; ++i) {
        p[i] = 0;
    }
}

} // namespace

SecureSessionServer::~SecureSessionServer()
{
    for (auto& session : _sessions) {
        wipe(session.key);
    }
}

uint32_t SecureSessionServer::now() const
{
    return _clock ? _clock() : util::nowMs(nullptr);
}

SecureSessionServer::Session* SecureSessionServer::find(ConnectionId connection, SessionId id)
{
    for (auto& session : _sessions) {
        if (session.state != State::Idle && session.connection == connection && session.id == id) {
            return &session;
        }
    }
    return nullptr;
}

SessionId SecureSessionServer::allocateSessionId() const
{
    // Unique among the open sessions; 0 is reserved for multicast (§2.2.3.7.2).
    for (uint32_t attempt = 0; attempt < 0x10000u; ++attempt) {
        const uint16_t candidate = _nextSessionId;
        _nextSessionId = static_cast<uint16_t>(_nextSessionId + 1u);
        if (_nextSessionId == 0) {
            _nextSessionId = 1;
        }
        if (candidate == 0) {
            continue;
        }
        const bool inUse = std::any_of(_sessions.begin(), _sessions.end(), [candidate](const Session& s) {
            return s.state != State::Idle && s.id.value() == candidate;
        });
        if (!inUse) {
            return SessionId(candidate);
        }
    }
    return SessionId::invalid();
}

bool SecureSessionServer::handleFrame(ConnectionId connection, std::span<const uint8_t> frame)
{
    if (frame.size() < kHeaderLen) {
        return false;
    }
    const uint16_t service = serviceOf(frame);
    if (service == SecureSession::kServiceTypeSessionRequest.value()) {
        handleSessionRequest(connection, frame);
        return true;
    }
    if (service == SecureWrapper::kServiceTypeSecureWrapper.value()) {
        handleWrapper(connection, frame);
        return true;
    }
    return false;
}

void SecureSessionServer::handleSessionRequest(ConnectionId connection, std::span<const uint8_t> frame)
{
    // §2.2.3.6.4: exactly 46 octets, received over TCP with a TCP route-back
    // HPAI; anything else is discarded.
    if (frame.size() != kSessionRequestLen || !headerValid(frame)
        || !std::equal(kTcpRouteBack.begin(), kTcpRouteBack.end(), frame.begin() + kHeaderLen)) {
        KNX_LOGW(TAG, "SESSION_REQUEST discarded: not 46 octets with a TCP route-back HPAI");
        return;
    }
    if (!_random || !_deviceCode || !_send) {
        KNX_LOGW(TAG, "SESSION_REQUEST discarded: server not configured");
        return;
    }
    Session* session = nullptr;
    for (auto& candidate : _sessions) {
        if (candidate.state == State::Idle) {
            session = &candidate;
            break;
        }
    }
    const SessionId id = allocateSessionId();
    if (session == nullptr || !id.isValid()) {
        KNX_LOGW(TAG, "SESSION_REQUEST discarded: no free session");
        return;
    }

    // A0: a new ECDH secret per session (§2.2.3.6.3), so a replayed request
    // never yields a known key.
    knx::security::X25519::Scalar secret{};
    _random(std::span<uint8_t>(secret));
    knx::security::X25519::PublicKey serverPublic{};
    SecureSession::PublicKey clientPublic{};
    std::copy_n(frame.begin() + kHeaderLen + kTcpRouteBack.size(), clientPublic.size(), clientPublic.begin());
    SecureSession::SessionKey key{};
    const bool derived = knx::security::X25519::publicFromPrivate(secret, serverPublic).isOk()
        && SecureSession::deriveSessionKey(secret, clientPublic, key).isOk();
    wipe(secret);
    if (!derived) {
        wipe(key);
        KNX_LOGW(TAG, "SESSION_REQUEST discarded: key agreement failed");
        return;
    }

    *session = Session{};
    session->state = State::Unauthenticated;
    session->connection = connection;
    session->id = id;
    session->key = key;
    wipe(key);
    session->clientPublic = clientPublic;
    std::copy(serverPublic.begin(), serverPublic.end(), session->serverPublic.begin());
    for (size_t i = 0; i < SecureSession::kPublicKeyLen; ++i) {
        session->clientXorServer[i] = static_cast<uint8_t>(clientPublic[i] ^ serverPublic[i]);
    }
    session->timerStartMs = now();
    session->timeoutMs = kAuthenticationTimeoutMs;

    SecureSession::DeviceAuthenticationCode deviceCode{};
    if (!_deviceCode(deviceCode)) {
        KNX_LOGW(TAG, "SESSION_REQUEST discarded: no Device Authentication Code");
        release(*session);
        return;
    }
    SecureSession::MessageAuthenticationCode mac{};
    std::array<uint8_t, SecureSession::kSessionResponseFrameLen> response{};
    const bool encoded =
        SecureSession::computeSessionResponseMac(deviceCode, id, clientPublic, session->serverPublic, mac).isOk()
        && SecureSession::encodeSessionResponse(id, session->serverPublic, mac, response).isOk();
    wipe(deviceCode);
    if (!encoded || !_send(connection, response)) {
        KNX_LOGW(TAG, "SESSION_RESPONSE not sent");
        release(*session);
        return;
    }
    KNX_LOGI(TAG, "Secure session %u opened on connection %u", id.value(), connection);
}

void SecureSessionServer::handleWrapper(ConnectionId connection, std::span<const uint8_t> frame)
{
    if (!headerValid(frame) || frame.size() < SecureWrapper::kOverhead + kHeaderLen) {
        return;
    }
    const SessionId id(static_cast<uint16_t>((frame[6] << 8) | frame[7]));
    Session* session = find(connection, id);
    if (session == nullptr) {
        return;  // "a disconnected session identifier ... shall be discarded"
    }
    if (frame.size() - SecureWrapper::kOverhead > _plain.size()) {
        return;
    }
    SecureWrapper::Key key{};
    std::copy(session->key.begin(), session->key.end(), key.begin());
    const auto unwrapped = SecureWrapper::unwrapAndVerify(key, id, frame, _plain);
    wipe(key);
    if (unwrapped.isError()) {
        return;  // not decrypted or not authenticated: discarded
    }
    // §2.2.3.3: discarded unless newer than the last frame received.
    const uint64_t sequence = SecureWrapper::sequenceOf(frame);
    if (session->received && sequence <= session->lastReceivedSequence) {
        return;
    }
    session->received = true;
    session->lastReceivedSequence = sequence;

    const std::span<const uint8_t> inner(_plain.data(), unwrapped.value());
    if (!headerValid(inner)) {
        return;
    }
    const uint16_t service = serviceOf(inner);

    if (service == SecureSession::kServiceTypeSessionAuthenticate.value()) {
        handleAuthenticate(*session, inner);
        return;
    }
    if (service == SecureSession::kServiceTypeSessionStatus.value()) {
        if (inner.size() != SecureSession::kSessionStatusFrameLen) {
            return;
        }
        const uint8_t status = inner[6];
        if (status == kStatusClose) {
            // E03: A3 in either state.
            sendStatus(*session, kStatusClose);
            release(*session);
        } else if (status == kStatusKeepAlive) {
            if (session->state == State::Authenticated) {
                session->timerStartMs = now();  // E04: A4
            } else {
                sendStatus(*session, kStatusUnauthenticated);  // E04 before authentication: A6
                release(*session);
            }
        }
        return;
    }
    // E05.
    if (session->state != State::Authenticated) {
        sendStatus(*session, kStatusUnauthenticated);  // A6
        release(*session);
        return;
    }
    session->timerStartMs = now();  // A4
    if (_deliver) {
        const SessionContext context{session->connection, session->id, UserId(session->userId)};
        _deliver(context, inner);
    }
}

bool SecureSessionServer::authenticates(const Session& session, std::span<const uint8_t> inner) const
{
    // User IDs 80h-FFh are reserved and 00h is no user; a user without a
    // password hash cannot authenticate (§2.4.1).
    const uint8_t userId = inner[7];
    if (userId == 0 || userId >= 0x80 || inner[6] != 0x00 || !_passwordHash) {
        return false;
    }
    SecureSession::UserPasswordKey passwordHash{};
    if (!_passwordHash(userId, passwordHash)) {
        return false;
    }
    std::array<uint8_t, SecureSession::kSessionAuthenticateFrameLen> expected{};
    const bool computed = SecureSession::encodeSessionAuthenticate(passwordHash, UserId(userId),
                                                                   session.clientPublic, session.serverPublic,
                                                                   expected)
                              .isOk();
    wipe(passwordHash);
    if (!computed) {
        return false;
    }
    uint8_t difference = 0;
    for (size_t i = 0; i < expected.size(); ++i) {
        difference = static_cast<uint8_t>(difference | (expected[i] ^ inner[i]));
    }
    return difference == 0;
}

void SecureSessionServer::handleAuthenticate(Session& session, std::span<const uint8_t> inner)
{
    // §2.2.3.8.5: exactly 24 octets, otherwise discarded.
    if (inner.size() != SecureSession::kSessionAuthenticateFrameLen) {
        return;
    }
    if (session.state == State::Unauthenticated && authenticates(session, inner)) {
        session.state = State::Authenticated;  // E01: A1
        session.userId = inner[7];
        session.timerStartMs = now();
        session.timeoutMs = kSessionTimeoutMs;
        sendStatus(session, kStatusAuthenticationSuccess);
        KNX_LOGI(TAG, "Secure session %u authenticated for user %u", session.id.value(), session.userId);
        return;
    }
    // E02, or a second SESSION_AUTHENTICATE once authenticated: A2.
    KNX_LOGW(TAG, "Secure session %u: authentication failed for user %u", session.id.value(), inner[7]);
    sendStatus(session, kStatusAuthenticationFailed);
    release(session);
}

void SecureSessionServer::sendStatus(Session& session, uint8_t status)
{
    std::array<uint8_t, SecureSession::kSessionStatusFrameLen> frame{};
    if (SecureSession::encodeSessionStatus(status, frame).isOk()) {
        (void)sendWrapped(session, frame);
    }
}

util::Result<void> SecureSessionServer::sendWrapped(Session& session, std::span<const uint8_t> inner)
{
    if (!_send) {
        return util::ErrorCode::NotInitialized;
    }
    std::array<uint8_t, SecureWrapper::kSeqLen> sequence{};
    knx::security::writeSecureU48BE(sequence, session.sendSequence & kSequenceMask);
    SecureWrapper::Key key{};
    std::copy(session.key.begin(), session.key.end(), key.begin());
    const auto wrapped = SecureWrapper::wrap(key, session.id, sequence, _serial, kUnicastTag, kUnicastCounterSuffix,
                                             inner, _wrapped);
    wipe(key);
    if (wrapped.isError()) {
        return wrapped.error();
    }
    session.sendSequence = (session.sendSequence + 1u) & kSequenceMask;
    if (!_send(session.connection, std::span<const uint8_t>(_wrapped.data(), wrapped.value()))) {
        return util::ErrorCode::TransmissionFailed;
    }
    return util::Result<void>::ok();
}

util::Result<void> SecureSessionServer::send(const SessionContext& context, std::span<const uint8_t> frame)
{
    Session* session = find(context.connection, context.sessionId);
    if (session == nullptr || session->state != State::Authenticated) {
        return util::ErrorCode::OperationNotReady;
    }
    return sendWrapped(*session, frame);
}

void SecureSessionServer::release(Session& session)
{
    const bool authenticated = session.state == State::Authenticated;
    const SessionContext context{session.connection, session.id, UserId(session.userId)};
    wipe(session.key);
    session = Session{};
    if (authenticated && _closed) {
        _closed(context);  // its connections close without a word (§2.4.2)
    }
}

void SecureSessionServer::connectionClosed(ConnectionId connection)
{
    for (auto& session : _sessions) {
        if (session.state != State::Idle && session.connection == connection) {
            release(session);
        }
    }
}

void SecureSessionServer::poll()
{
    const uint32_t nowMs = now();
    for (auto& session : _sessions) {
        if (session.state != State::Idle && nowMs - session.timerStartMs >= session.timeoutMs) {
            // E06: A5.
            KNX_LOGW(TAG, "Secure session %u timed out", session.id.value());
            sendStatus(session, kStatusTimeout);
            release(session);
        }
    }
}

void SecureSessionServer::closeAll()
{
    for (auto& session : _sessions) {
        if (session.state != State::Idle) {
            sendStatus(session, kStatusClose);
            release(session);
        }
    }
}

size_t SecureSessionServer::sessionCount() const
{
    return static_cast<size_t>(std::count_if(_sessions.begin(), _sessions.end(),
                                             [](const Session& s) { return s.state != State::Idle; }));
}

bool SecureSessionServer::hasSessionOn(ConnectionId connection) const
{
    return std::any_of(_sessions.begin(), _sessions.end(), [connection](const Session& s) {
        return s.state != State::Idle && s.connection == connection;
    });
}

} // namespace ip_secure
} // namespace netip
} // namespace knx

#endif // KNX_SECURE_ENABLED
