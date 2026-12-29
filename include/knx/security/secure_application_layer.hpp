// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

#pragma once

#include "knx/config.hpp"
/**
 * @file secure_application_layer.hpp
 * @brief KNX Data Secure application layer (S-AL), 03/03/07 §5.
 *
 * Sits between the transport layer and the application layer and implements the
 * two secure services a device has to support:
 *
 *  - **S-A_Data** (§5.2): unwraps inbound secured APDUs and wraps outbound ones,
 *    on group addresses (group key), on point-to-point frames (Tool Key or the
 *    peer's P2P key) and on broadcast.
 *  - **S-A_Sync** (§5.3.2): answers the S-A_Sync_Request that a Configuration
 *    Client (ETS) sends when it does not know which sequence numbers this device
 *    expects and will use. Without an answer to it, secure commissioning cannot
 *    start at all — ETS just retries the request and reports the device as not
 *    responding.
 *
 * The layer is deliberately free of transport types: callers describe the
 * carrying frame with SecureFrameInfo, and outgoing frames (the sync response)
 * leave through a sink the caller installs.
 */

#include "knx/objects/security_interface_object.hpp"
#include "knx/security/data_secure.hpp"
#include "knx/types.hpp"
#include "knx/util/inplace_function.hpp"
#include "knx/util/result.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>

namespace knx {
namespace security {

/// S-AL service, low three bits of the SCF (03/03/07 Figure 106).
enum class SecureService : uint8_t {
    Data = 0,
    SyncRequest = 2,
    SyncResponse = 3,
};

/// Security Control Field (03/03/07 §5.2.1.2, Figure 106).
struct SecurityControlField {
    /// CCM with authentication only.
    static constexpr uint8_t kAlgorithmAuthOnly = 0;
    /// CCM with authentication and confidentiality.
    static constexpr uint8_t kAlgorithmAuthConf = 1;

    bool toolAccess{false};
    uint8_t algorithm{kAlgorithmAuthConf};
    bool systemBroadcast{false};
    SecureService service{SecureService::Data};

    [[nodiscard]] bool confidential() const noexcept { return algorithm == kAlgorithmAuthConf; }

    [[nodiscard]] uint8_t encode() const noexcept;

    /// Decode @p raw, or nullopt when it names a reserved algorithm or service.
    [[nodiscard]] static std::optional<SecurityControlField> decode(uint8_t raw) noexcept;
};

/// The carrying frame's identity, as bound into the CCM blocks.
struct SecureFrameInfo {
    IndividualAddress source{};
    uint16_t destination{0};
    AddressType destinationType{AddressType::Group};
    /// TPCI bits of the carrying TPDU: 0 when connectionless, 0x10 | SeqNo on
    /// a transport connection.
    uint8_t tpci6{0};
    /// True when the frame travels on an open T_Connect connection.
    bool connected{false};

    [[nodiscard]] bool isBroadcast() const noexcept {
        return destinationType == AddressType::Group && destination == 0;
    }
};

enum class SecureRxDisposition : uint8_t {
    Plain,      ///< Not a secure APDU — deliver unchanged.
    Unwrapped,  ///< Verified and decrypted — deliver the plain APDU.
    Consumed,   ///< Handled by the S-AL itself (sync) — do not deliver.
    Rejected,   ///< Failed a security check — drop.
};

struct SecureRxResult {
    SecureRxDisposition disposition{SecureRxDisposition::Plain};
    size_t plainLength{0};
    /// How the APDU was protected, for the Access Policies enforced further up
    /// (03/4/1 §6.2). Only meaningful for Unwrapped; a Plain frame keeps the
    /// all-false default, which is what "no permissions beyond Unlisted" means.
    RequestSecurity security{};
};

class SecureApplicationLayer {
    /// The request currently being answered. A device answers on the same
    /// protection it received (§5.5), and for a broadcast answer this is the
    /// only thing that identifies which peer — and therefore which key — the
    /// exchange belongs to.
    struct InboundContext {
        bool valid{false};
        bool secured{false};
        bool toolAccess{false};
        bool confidentiality{true};
        uint16_t peer{0};
    };

public:
    using Key = std::array<uint8_t, 16>;
    using SerialNumber = std::array<uint8_t, 6>;

    /// Emits a ready-made TPDU. The S-AL uses it for the S-A_Sync_Response.
    using FrameSink = util::InplaceFunction<
        util::Result<void>(const SecureFrameInfo&, std::span<const uint8_t>), ::knx::config::callbackBytes(64)>;
    /// Milliseconds since boot; only used for the sync response rate limit.
    using Clock = util::InplaceFunction<uint32_t(), ::knx::config::callbackBytes(32)>;
    /// Fills the buffer with unpredictable octets (the S-A_Sync_Response Random).
    using RandomSource = util::InplaceFunction<void(std::span<uint8_t>), ::knx::config::callbackBytes(32)>;
    /// Answers "which TPCI will this outgoing frame carry?". Needed because the
    /// CCM blocks bind the TPCI, and a response sent on a transport connection
    /// carries *our* sequence number, not the request's.
    using TpciResolver = util::InplaceFunction<uint8_t(const SecureFrameInfo&), ::knx::config::callbackBytes(32)>;

    static constexpr size_t kChallengeSize = 6;
    static constexpr size_t kSequenceSize = 6;
    static constexpr size_t kMacSize = 4;
    static constexpr size_t kSyncRequestSize = 2 + 1 + kSequenceSize + 6 + kChallengeSize + kMacSize;
    static constexpr size_t kSyncResponseSize = 2 + 1 + kChallengeSize + 2 * kSequenceSize + kMacSize;

    SecureApplicationLayer(objects::SecurityInterfaceObject& securityObject,
                           Clock clock,
                           RandomSource randomSource);

    void setOwnAddress(const IndividualAddress& address) { _ownAddress = address; }
    void setSerialNumber(const SerialNumber& serialNumber) { _serialNumber = serialNumber; }
    void setFrameSink(FrameSink sink) { _sink = std::move(sink); }
    void setTpciResolver(TpciResolver resolver) { _tpciResolver = std::move(resolver); }

    /**
     * @brief Handle an inbound TPDU.
     *
     * @param plainOut receives the plain APDU when the result is Unwrapped.
     */
    SecureRxResult processIncoming(const SecureFrameInfo& info,
                                   std::span<const uint8_t> tpdu,
                                   std::span<uint8_t> plainOut);

    /**
     * @brief Secure an outbound TPDU if the destination calls for it.
     *
     * @return the secured length, or 0 when the frame must go out in plain.
     */
    util::Result<size_t> processOutgoing(const SecureFrameInfo& info,
                                         std::span<const uint8_t> plainTpdu,
                                         std::span<uint8_t> secureOut);

    /// Sends the S-A_Sync_Response that had to wait for the one-per-second
    /// limit, once it may go. Call periodically.
    void processBackgroundWork();

    /**
     * @brief While this exists, a broadcast is the device's own and leaves in
     *        plain, not as an answer protected like the last request.
     */
    class SpontaneousSend {
    public:
        explicit SpontaneousSend(SecureApplicationLayer& layer) : _layer(layer), _saved(layer._inbound)
        {
            layer._inbound = InboundContext{};
        }
        ~SpontaneousSend() { _layer._inbound = _saved; }
        SpontaneousSend(const SpontaneousSend&) = delete;
        SpontaneousSend& operator=(const SpontaneousSend&) = delete;

    private:
        SecureApplicationLayer& _layer;
        InboundContext _saved;
    };

private:
    /// What secured the last request from a peer, so the answer can match it.
    struct PeerContext {
        uint16_t address{0};
        bool valid{false};
        bool toolAccess{false};
        bool confidentiality{true};
    };
    static constexpr size_t kPeerContexts = 4;

    /// Can this device speak Data Secure at all, as opposed to being required
    /// to?
    ///
    /// The two are different states and conflating them strands a factory
    /// device. PID_SECURITY_MODE is ETS's to set and is off until it completes
    /// a secure download, but the FDSK is on the device from the factory, and
    /// ETS opens the very first exchange -- an S-A_Sync_Request -- already
    /// secured with it. A device that answers "security is disabled" to that
    /// cannot be commissioned securely at all.
    ///
    /// So the mode governs *enforcement*: whether unsecured access is refused.
    /// Whether a secured frame can be verified and answered depends only on
    /// holding a key. Nothing is weakened by the distinction -- a frame still
    /// has to authenticate against that key to be accepted.
    [[nodiscard]] bool securityUsable() const
    {
        return _securityObject.isSecurityEnabled() || _securityObject.hasToolKey();
    }

    [[nodiscard]] SecureBlockContext blockContext(const SecureFrameInfo& info) const;

    [[nodiscard]] util::Result<Key> selectKey(const SecureFrameInfo& info,
                                              const IndividualAddress& peer,
                                              bool toolAccess) const;

    /// CCM decrypt-and-verify. @p aTail follows the SCF in the associated data.
    util::Result<void> ccmDecrypt(const Key& key,
                                  const SecureBlockContext& ctx,
                                  std::span<const uint8_t, 6> nonce,
                                  uint8_t scf,
                                  std::span<const uint8_t> aTail,
                                  std::span<const uint8_t> cipher,
                                  std::span<const uint8_t, kMacSize> mac,
                                  std::span<uint8_t> plainOut);

    /// CCM encrypt-and-authenticate, appending the MAC to @p cipherOut.
    util::Result<void> ccmEncrypt(const Key& key,
                                  const SecureBlockContext& ctx,
                                  std::span<const uint8_t, 6> nonce,
                                  uint8_t scf,
                                  std::span<const uint8_t> aTail,
                                  std::span<const uint8_t> plain,
                                  std::span<uint8_t> cipherOut);

    /// The MAC of an S-A_Data with authentication only (§5.1.3.4), which
    /// carries @p plain unencrypted.
    util::Result<void> authenticationMac(const Key& key,
                                         const SecureBlockContext& ctx,
                                         std::span<const uint8_t, 6> nonce,
                                         uint8_t scf,
                                         std::span<const uint8_t> plain,
                                         std::span<uint8_t, kMacSize> macOut);
    /// Its check; copies @p plain out when the MAC is right.
    util::Result<void> verifyAuthenticated(const Key& key,
                                           const SecureBlockContext& ctx,
                                           std::span<const uint8_t, 6> nonce,
                                           uint8_t scf,
                                           std::span<const uint8_t> plain,
                                           std::span<const uint8_t, kMacSize> mac,
                                           std::span<uint8_t> plainOut);

    /// 03/03/07 §5.4: a wrong MAC or a length no secure frame has. Senders
    /// ETS did not list are ignored without a trace (§5.2.1.1).
    void registerCryptoFailure(const SecureFrameInfo& info, bool toolAccess, uint64_t sequence);

    SecureRxResult handleData(const SecureFrameInfo& info,
                              const SecurityControlField& scf,
                              std::span<const uint8_t> tpdu,
                              std::span<uint8_t> plainOut);

    SecureRxResult handleSyncRequest(const SecureFrameInfo& info,
                                     const SecurityControlField& scf,
                                     std::span<const uint8_t> tpdu);

    /// A verified S-A_Sync_Request, as much of it as the answer needs.
    struct SyncRequest {
        SecureFrameInfo info{};
        SecurityControlField scf{};
        uint64_t sequence{0};  ///< SeqNrlocal, the next number the peer will use
        std::array<uint8_t, kChallengeSize> challenge{};
    };
    void respondToSync(const SyncRequest& request);

    void rememberPeer(const IndividualAddress& peer, bool toolAccess, bool confidentiality);
    [[nodiscard]] const PeerContext* findPeer(const IndividualAddress& peer) const;

    InboundContext _inbound{};

    objects::SecurityInterfaceObject& _securityObject;
    Clock _clock;
    RandomSource _randomSource;

    FrameSink _sink{};
    TpciResolver _tpciResolver{};
    IndividualAddress _ownAddress{};
    SerialNumber _serialNumber{};

    std::array<PeerContext, kPeerContexts> _peers{};
    size_t _nextPeerSlot{0};

    /// millis() of the last S-A_Sync_Response; §5.3.2 requires at most one per
    /// second.
    uint32_t _lastSyncResponseMs{0};
    bool _syncResponded{false};
    /// The latest request that came sooner than that. ETS asks again within
    /// half a second when it reconnects, and without an answer it goes on with
    /// a number of its own, which this device may have to refuse as too old.
    std::optional<SyncRequest> _waitingSync{};
};

} // namespace security
} // namespace knx
