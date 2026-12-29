// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file test_data_secure_virtual_tp1.cpp
 * @brief KNX Data Secure end to end over the virtual TP1 bus
 *
 * The other Data Secure tests stop short of the medium: the S-AL known-answer
 * tests call SecureApplicationLayer directly, and test_bau_onwire drives a BAU
 * through a frame-level mock physical. This one runs a whole device the way a
 * TP1 firmware does -- BusAccessUnit on createTp1StackPort(), Tp1MacPhysical,
 * the bit-bang ISR core on the virtual bus, the data link RX task on a
 * VirtualPlatform fibre -- and talks to it in bit cells:
 *
 *  - a group telegram secured with the group key (S-A_Data, SCF 10h) reaches
 *    the group object, and the same telegram in plain is refused;
 *  - a management request secured with the Tool Key (A_PropertyValue_Read,
 *    SCF 90h) is answered with an A_PropertyValue_Response secured the same
 *    way, which the peer verifies and decrypts; the same request in plain is
 *    answered in plain.
 *
 * The peer's request is CCM-protected here with the stack's public block and
 * cipher primitives, not by the S-AL under test: the S-AL only ever answers
 * Tool Access, so using it for the request would test it against itself.
 */

#include "unity.h"

#include "knx/bau/bau.hpp"
#include "knx/datalink/frame_codec.hpp"
#include "knx/objects/object_persistence.hpp"
#include "knx/objects/security_interface_object.hpp"
#include "knx/physical/bitbang_medium_backend_adapter.hpp"
#include "knx/physical/tp1_mac_physical.hpp"
#include "knx/physical/virtual_tp1_bus_peer.hpp"
#include "knx/physical/virtual_tp1_test_runtime.hpp"
#include "knx/security/aes128_cbc_mac.hpp"
#include "knx/security/aes128_ctr.hpp"
#include "knx/security/data_secure.hpp"
#include "knx/security/secure_application_layer.hpp"

#include "../common/virtual_bitbang_tp1_driver.hpp"
#include "../common/virtual_platform_test_utils.hpp"
#include "../common/virtual_tp1_test_scheduler.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <vector>

using namespace knx;
using namespace knx::testsupport;

namespace {

constexpr IndividualAddress kDevice(1, 1, 10);
constexpr IndividualAddress kPeer(1, 1, 20);
constexpr GroupAddress kSecuredGroup(0, 1, 0);

const std::array<uint8_t, 6> kSerial{0x00, 0xFA, 0x12, 0x34, 0x56, 0x78};

const security::SecureApplicationLayer::Key kToolKey{
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
    0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f};
const security::SecureApplicationLayer::Key kGroupKey{
    0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17,
    0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f};

constexpr uint8_t kScfGroupData = 0x10;      // S-A_Data, CCM A+C
constexpr uint8_t kScfToolAccessData = 0x90; // S-A_Data, CCM A+C, Tool Access

physical::VirtualTp1TestRuntime* runtime = nullptr;
std::unique_ptr<physical::VirtualTp1BusPeer> busPeer;
VirtualBitBangTp1Driver* driver = nullptr;
std::unique_ptr<VirtualBitBangTp1Driver> ownedDriver;
std::unique_ptr<bau::BusAccessUnit> device;
std::unique_ptr<VirtualTp1TestScheduler> scheduler;
/// The device's owner task. A fibre, so that loop() can wait for the
/// acknowledgement of a frame it sends while the test plays the bus.
std::unique_ptr<testsupport::ScopedVirtualTask> owner;

std::vector<std::vector<uint8_t>> groupWrites;

void clearPersistenceStore() {
    std::error_code ec;
    (void)std::filesystem::remove_all(objects::persistenceNamespaceDir("knx_objects"), ec);
}

std::vector<uint8_t> withChecksum(std::vector<uint8_t> frame) {
    frame.push_back(datalink::FrameCodec::calculateChecksum(frame));
    return frame;
}

/// A TP1 L_Data frame carrying @p tpdu, low priority, hop count 6: standard
/// format when the TPDU fits (at most 16 octets), extended otherwise.
std::vector<uint8_t> tp1Frame(IndividualAddress source, uint16_t destination, bool group,
                              std::span<const uint8_t> tpdu) {
    std::vector<uint8_t> frame;
    const uint8_t length = static_cast<uint8_t>(tpdu.size() - 1u);
    if (tpdu.size() <= 16u) {
        frame = {0xBC,
                 static_cast<uint8_t>(source.raw >> 8), static_cast<uint8_t>(source.raw),
                 static_cast<uint8_t>(destination >> 8), static_cast<uint8_t>(destination),
                 static_cast<uint8_t>((group ? 0x80u : 0x00u) | 0x60u | length)};
    } else {
        frame = {0x3C,
                 static_cast<uint8_t>((group ? 0x80u : 0x00u) | 0x60u),
                 static_cast<uint8_t>(source.raw >> 8), static_cast<uint8_t>(source.raw),
                 static_cast<uint8_t>(destination >> 8), static_cast<uint8_t>(destination),
                 length};
    }
    frame.insert(frame.end(), tpdu.begin(), tpdu.end());
    return withChecksum(std::move(frame));
}

/// The TPDU of a TP1 frame the device sent (checksum stripped).
std::vector<uint8_t> tpduOf(const std::vector<uint8_t>& frame) {
    const bool standard = (frame[0] & 0x80u) != 0u;
    const size_t offset = standard ? 6u : 7u;
    TEST_ASSERT_TRUE(frame.size() > offset + 1u);
    return std::vector<uint8_t>(frame.begin() + static_cast<std::ptrdiff_t>(offset), frame.end() - 1);
}

/// Secure a plain TPDU the way a peer holding @p key does (03/03/07 §5.1):
/// 03 F1 | SCF | SeqNr(6) | ENC(APDU) | ENC(MAC). Connectionless, so TPCI 0.
/// An S-A_Sync_Request has the KNX serial number, @p serial, after the SeqNr.
std::vector<uint8_t> secureTpdu(const security::SecureApplicationLayer::Key& key,
                                uint8_t scf,
                                uint64_t sequence,
                                IndividualAddress source,
                                uint16_t destination,
                                bool group,
                                std::span<const uint8_t> plainTpdu,
                                std::span<const uint8_t> serial = {}) {
    security::SecureBlockContext ctx;
    ctx.srcIa = source;
    ctx.dstRaw = destination;
    ctx.atOctet = group ? 0x80 : 0x00;
    ctx.tpci6 = 0;

    std::array<uint8_t, 6> nonce{};
    security::writeSecureU48BE(std::span<uint8_t, 6>(nonce), sequence);

    std::array<uint8_t, 16> block0{};
    const bool confidential = (scf & 0x10u) != 0u;
    std::vector<uint8_t> associated{scf};
    associated.insert(associated.end(), serial.begin(), serial.end());
    const std::span<const uint8_t> payload = confidential ? plainTpdu : std::span<const uint8_t>{};
    if (!confidential) {
        associated.insert(associated.end(), plainTpdu.begin(), plainTpdu.end());
    }
    TEST_ASSERT_TRUE(security::buildSecureBlock0(ctx, nonce, payload.size(), block0).isOk());
    security::Aes128CbcMac::Block mac{};
    TEST_ASSERT_TRUE(security::Aes128CbcMac::compute(key, block0, associated, payload, mac).isOk());

    std::array<uint8_t, 16> counter0{};
    TEST_ASSERT_TRUE(security::buildSecureCounter0(ctx, nonce, counter0).isOk());
    std::vector<uint8_t> clear(mac.begin(), mac.begin() + 4);
    clear.insert(clear.end(), plainTpdu.begin(), plainTpdu.end());
    std::vector<uint8_t> enciphered(clear.size());
    TEST_ASSERT_TRUE(security::Aes128Ctr::crypt(key, counter0, clear, enciphered).isOk());

    std::vector<uint8_t> tpdu{security::DataSecureSession::APCI_SEC_HIGH,
                              security::DataSecureSession::APCI_SEC_LOW, scf};
    tpdu.insert(tpdu.end(), nonce.begin(), nonce.end());
    tpdu.insert(tpdu.end(), serial.begin(), serial.end());
    if (confidential) {
        tpdu.insert(tpdu.end(), enciphered.begin() + 4, enciphered.end());   // payload first
    } else {
        tpdu.insert(tpdu.end(), plainTpdu.begin(), plainTpdu.end());
    }
    tpdu.insert(tpdu.end(), enciphered.begin(), enciphered.begin() + 4); // then the MAC
    return tpdu;
}

/// Run the device -- its RX fibre and its owner fibre -- for @p ms of virtual
/// time, or until @p done.
template <typename Done>
bool runDeviceUntil(Done done, uint32_t ms = 500u) {
    for (uint32_t i = 0; i < ms; ++i) {
        if (done()) {
            return true;
        }
        runtime->advanceTimeMs(1u);
    }
    return done();
}

/// Put @p frame on the bus once the line has been idle long enough: the
/// device may still be sending the acknowledgement of the previous frame.
void inject(const std::vector<uint8_t>& frame) {
    runtime->advanceTimeMs(10u);
    TEST_ASSERT_TRUE(scheduler->injectRawFrame(frame));
}

/// Wait for the device's next frame, acknowledge it the way the addressed
/// peer would, and return it.
std::vector<uint8_t> takeAcknowledgedFrame() {
    driver->clearSentFrames();
    TEST_ASSERT_TRUE(runDeviceUntil([] { return driver->sentFrameCount() > 0u; }));
    std::vector<uint8_t> sent = driver->sentFrame(0);
    TEST_ASSERT_TRUE(scheduler->driveTxOutcomeForSentFrame(0u, VirtualTp1PeerResponse::Ack));
    (void)runDeviceUntil([] { return false; }, 20u);
    return sent;
}

} // namespace

void setUp(void) {
    clearPersistenceStore();
    groupWrites.clear();

    runtime = new physical::VirtualTp1TestRuntime();
    busPeer = std::make_unique<physical::VirtualTp1BusPeer>(runtime->bus());
    ownedDriver = std::make_unique<VirtualBitBangTp1Driver>(runtime->bus());
    driver = ownedDriver.get();

    auto macPhysical = std::make_unique<physical::Tp1MacPhysical>(
        std::make_unique<physical::BitBangMediumBackendAdapter>(*driver, *driver));
    macPhysical->setTimingPlatform(&runtime->platform());

    device = std::make_unique<bau::BusAccessUnit>(
        runtime->platform(), bau::createTp1StackPort(runtime->platform(), std::move(macPhysical)));
    device->setGroupObjectWriteCallback([](GroupObjectIndex, std::span<const uint8_t> data) {
        groupWrites.emplace_back(data.begin(), data.end());
    });
    device->setTimeSource([] { return runtime->platform().millis(); });
    TEST_ASSERT_TRUE(device->init(kDevice).isOk());

    device->deviceObject().setSerialNumber(kSerial);
    TEST_ASSERT_TRUE(device->addGroupObject(kSecuredGroup, application::dpt::Bit::descriptor,
                                            true, true, true, true).isValid());

    // The state ETS leaves behind after a secure download: Tool Key and group
    // key in force, Security Mode on.
    device->securityObject().setToolKey(kToolKey);
    device->securityObject().setGroupKey(kSecuredGroup, kGroupKey);
    device->securityObject().setSecurityMode(objects::SecurityMode::Enabled);

    scheduler = std::make_unique<VirtualTp1TestScheduler>(*runtime, *busPeer, *driver);
    owner = std::make_unique<testsupport::ScopedVirtualTask>(runtime->platform(), "owner", [] {
        for (;;) {
            device->loop();
            runtime->platform().taskDelay(1u);
        }
    });
    // Let both fibres reach their first wait and the bus settle.
    runtime->advanceTimeMs(10u);
    driver->clearSentFrames();
}

void tearDown(void) {
    owner.reset();
    if (device) {
        device->close();
        device.reset();
    }
    scheduler.reset();
    ownedDriver.reset();
    driver = nullptr;
    busPeer.reset();
    delete runtime;
    runtime = nullptr;
    clearPersistenceStore();
}

// A group telegram secured with the group key arrives as bit cells, is
// acknowledged by the ISR, decrypted on the owner task and lands in the group
// object. With Security Mode on and a key for the address, the same write in
// plain must not.
void test_secured_group_write_over_virtual_tp1_reaches_the_group_object(void) {
    const std::vector<uint8_t> plainWrite{0x00, 0x81};  // A_GroupValue_Write, 1

    // Plain first: refused, because the address has a group key.
    inject(tp1Frame(kPeer, kSecuredGroup.raw, true, plainWrite));
    TEST_ASSERT_FALSE(runDeviceUntil([] { return !groupWrites.empty(); }, 100u));
    TEST_ASSERT_EQUAL_UINT32(1u, device->securityObject().failureCount(objects::SecurityFailure::AccessOrRole));

    const auto secured = secureTpdu(kGroupKey, kScfGroupData, 0x000000000020ULL, kPeer,
                                    kSecuredGroup.raw, true, plainWrite);
    TEST_ASSERT_EQUAL_UINT32(15u, static_cast<uint32_t>(secured.size()));  // standard frame
    inject(tp1Frame(kPeer, kSecuredGroup.raw, true, secured));

    TEST_ASSERT_TRUE(runDeviceUntil([] { return !groupWrites.empty(); }));
    TEST_ASSERT_EQUAL_UINT32(1u, static_cast<uint32_t>(groupWrites.size()));
    TEST_ASSERT_EQUAL_UINT32(1u, static_cast<uint32_t>(groupWrites[0].size()));
    TEST_ASSERT_EQUAL_HEX8(0x01, groupWrites[0][0]);

    // The sender's Last Valid SeqNr moved, so the same telegram again is a
    // replay and is dropped.
    TEST_ASSERT_EQUAL_UINT64(0x20u, device->securityObject().getPeerSequence(kPeer));
    inject(tp1Frame(kPeer, kSecuredGroup.raw, true, secured));
    TEST_ASSERT_FALSE(runDeviceUntil([] { return groupWrites.size() > 1u; }, 100u));
    // Dropped by the S-AL as a replay, not lost on the bus.
    // The same number again may be a repetition by the data link layer, so it is
    // no failure (03/03/07 §5.3); an older one is.
    TEST_ASSERT_EQUAL_UINT32(0u, device->securityObject().failureCount(objects::SecurityFailure::SequenceNumber));
    inject(tp1Frame(kPeer, kSecuredGroup.raw, true,
                    secureTpdu(kGroupKey, kScfGroupData, 0x1Fu, kPeer, kSecuredGroup.raw, true, plainWrite)));
    TEST_ASSERT_FALSE(runDeviceUntil([] { return groupWrites.size() > 1u; }, 100u));
    TEST_ASSERT_EQUAL_UINT32(1u, device->securityObject().failureCount(objects::SecurityFailure::SequenceNumber));

    // Neither authentication alone nor the Tool Key reaches a secured group.
    inject(tp1Frame(kPeer, kSecuredGroup.raw, true,
                    secureTpdu(kGroupKey, 0x00, 0x21u, kPeer, kSecuredGroup.raw, true, plainWrite)));
    inject(tp1Frame(kPeer, kSecuredGroup.raw, true,
                    secureTpdu(kToolKey, kScfToolAccessData, 0x22u, kPeer, kSecuredGroup.raw, true, plainWrite)));
    TEST_ASSERT_FALSE(runDeviceUntil([] { return groupWrites.size() > 1u; }, 100u));
    TEST_ASSERT_EQUAL_UINT32(3u, device->securityObject().failureCount(objects::SecurityFailure::AccessOrRole));
}

// ETS reads a property under the Tool Key; the device answers on the same
// protection, and the answer goes out over the bus as an extended frame that
// the peer can verify and decrypt.
void test_secured_management_request_over_virtual_tp1_gets_a_secured_answer(void) {
    // A_PropertyValue_Read: Device Object (index 0), PID_SERIAL_NUMBER (11),
    // one element from index 1. Connectionless T_Data_Individual.
    const std::vector<uint8_t> plainRead{0x03, 0xD5, 0x00, 0x0B, 0x10, 0x01};

    // In plain it is refused, in plain: an answer mirrors the request (§5.5).
    inject(tp1Frame(kPeer, kDevice.raw, false, plainRead));
    const auto plainAnswer = tpduOf(takeAcknowledgedFrame());
    TEST_ASSERT_EQUAL_HEX8(0x03, plainAnswer[0]);
    TEST_ASSERT_EQUAL_HEX8(0xD6, plainAnswer[1]);  // A_PropertyValue_Response, not 03 F1
    TEST_ASSERT_EQUAL_UINT32(6u, static_cast<uint32_t>(plainAnswer.size()));  // no data

    const auto secured = secureTpdu(kToolKey, kScfToolAccessData, 0x000000000010ULL, kPeer,
                                    kDevice.raw, false, plainRead);
    TEST_ASSERT_EQUAL_UINT32(19u, static_cast<uint32_t>(secured.size()));  // extended frame
    inject(tp1Frame(kPeer, kDevice.raw, false, secured));
    const std::vector<uint8_t> sent = takeAcknowledgedFrame();

    // Addressed to the peer, from the device, individually.
    const bool standard = (sent[0] & 0x80u) != 0u;
    TEST_ASSERT_FALSE(standard);  // 6 + 6 octets of serial do not fit a standard frame once secured
    TEST_ASSERT_EQUAL_HEX8(0x00, sent[1] & 0x80u);
    TEST_ASSERT_EQUAL_HEX16(kDevice.raw, static_cast<uint16_t>((sent[2] << 8) | sent[3]));
    TEST_ASSERT_EQUAL_HEX16(kPeer.raw, static_cast<uint16_t>((sent[4] << 8) | sent[5]));
    TEST_ASSERT_EQUAL_HEX8(datalink::FrameCodec::calculateChecksum(
                               std::vector<uint8_t>(sent.begin(), sent.end() - 1)),
                           sent.back());

    const auto tpdu = tpduOf(sent);
    TEST_ASSERT_EQUAL_HEX8(0x03, tpdu[0]);  // Secure APCI
    TEST_ASSERT_EQUAL_HEX8(0xF1, tpdu[1]);
    TEST_ASSERT_EQUAL_HEX8(kScfToolAccessData, tpdu[2]);

    // The peer side: an S-AL holding the same Tool Key verifies and decrypts.
    objects::SecurityInterfaceObject peerSecurity;
    peerSecurity.setToolKey(kToolKey);
    peerSecurity.setSecurityMode(objects::SecurityMode::Enabled);
    security::SecureApplicationLayer peer(peerSecurity, [] { return 1000u; },
                                          [](std::span<uint8_t> out) { std::memset(out.data(), 0x55, out.size()); });
    peer.setOwnAddress(kPeer);

    security::SecureFrameInfo info;
    info.source = kDevice;
    info.destination = kPeer.raw;
    info.destinationType = AddressType::Individual;
    info.tpci6 = 0;
    std::array<uint8_t, 64> plain{};
    const auto result = peer.processIncoming(info, tpdu, plain);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(security::SecureRxDisposition::Unwrapped),
                          static_cast<int>(result.disposition));
    TEST_ASSERT_TRUE(result.security.toolAccess);

    // A_PropertyValue_Response: same object, PID, count and index, then the
    // serial number.
    const std::vector<uint8_t> expected{0x03, 0xD6, 0x00, 0x0B, 0x10, 0x01,
                                        kSerial[0], kSerial[1], kSerial[2],
                                        kSerial[3], kSerial[4], kSerial[5]};
    TEST_ASSERT_EQUAL_UINT32(static_cast<uint32_t>(expected.size()),
                             static_cast<uint32_t>(result.plainLength));
    for (size_t i = 0; i < expected.size(); ++i) {
        TEST_ASSERT_EQUAL_HEX8(expected[i], plain[i]);
    }

    // The request's sequence number is now the device's Tool Access SeqNr, so
    // the request cannot be replayed.
    TEST_ASSERT_EQUAL_UINT64(0x10u, device->securityObject().getToolAccessSequence());
}

// With Security Mode on, a management write without the Tool Key is not carried
// out and gets the negative answer of its service (03/04/01 §6.2.2.1.3.3), as
// in the KNX Data Secure conformance tests; a tool must not take the device for
// dead. Each request here would succeed, or be answered, on an open device.
void test_plain_management_writes_get_the_negative_answer_of_their_service(void) {
    using Tpdu = std::vector<uint8_t>;
    struct Case {
        const char* what;
        Tpdu request;
        Tpdu answer;
    };
    const Case cases[] = {
        {"property value", {0x03, 0xD7, 0x00, 0x36, 0x10, 0x01, 0x01}, {0x03, 0xD6, 0x00, 0x36, 0x00, 0x01}},
#if KNX_FEATURE_PROPERTY_EXT
        {"extended property value",  // 3.8.7: PID_LOAD_STATE_CONTROL
         {0x01, 0xCE, 0x00, 0x11, 0x00, 0x10, 0x05, 0x01, 0x00, 0x01, 0, 0, 0, 0, 0, 0},
         {0x01, 0xCF, 0x00, 0x11, 0x00, 0x10, 0x05, 0x00, 0x00, 0x01, 0xFC}},
#endif
#if KNX_FEATURE_PROPERTY_EXT && KNX_FEATURE_FUNCTION_PROPERTIES
        {"extended function property",  // 3.8.8.4: PID_SECURITY_MODE off
         {0x01, 0xD4, 0x00, 0x11, 0x00, 0x10, 0x33, 0x00, 0x00, 0x00},
         {0x01, 0xD6, 0x00, 0x11, 0x00, 0x10, 0x33, 0xFC}},
#endif
#if KNX_FEATURE_FUNCTION_PROPERTIES
        {"function property", {0x02, 0xC7, 0x03, 0x05, 0x00, 0x00}, {0x02, 0xC9, 0x03, 0x05}},
#endif
#if KNX_FEATURE_MEMORY_EXT
        {"extended memory",  // 3.7.2.8
         {0x01, 0xFB, 0x06, 0x00, 0x03, 0xE0, 1, 2, 3, 4, 5, 6},
         {0x01, 0xFC, 0xFC, 0x00, 0x03, 0xE0}},
#endif
        // 3.7.2.9: access denied, except that an unknown erase code is
        // reported as unknown.
        {"master reset, confirmed restart", {0x03, 0x81, 0x01, 0x00}, {0x03, 0xA1, 0x01, 0x00, 0x00}},
        {"master reset, factory reset", {0x03, 0x81, 0x02, 0x00}, {0x03, 0xA1, 0x01, 0x00, 0x00}},
        {"master reset, unknown code", {0x03, 0x81, 0xFE, 0x00}, {0x03, 0xA1, 0x02, 0x00, 0x00}},
    };
    for (const Case& c : cases) {
        inject(tp1Frame(kPeer, kDevice.raw, false, c.request));
        const Tpdu answer = tpduOf(takeAcknowledgedFrame());
        if (answer != c.answer) {
            std::printf("wrong answer to: %s\n", c.what);
        }
        TEST_ASSERT_TRUE(answer == c.answer);
    }
    TEST_ASSERT_FALSE(device->deviceObject().getProgMode());
    TEST_ASSERT_TRUE(device->securityObject().isSecurityEnabled());

    // The same write under the Tool Key is carried out.
    const Tpdu write{0x03, 0xD7, 0x00, 0x36, 0x10, 0x01, 0x01};
    inject(tp1Frame(kPeer, kDevice.raw, false,
                    secureTpdu(kToolKey, kScfToolAccessData, 0x10u, kPeer, kDevice.raw, false, write)));
    TEST_ASSERT_EQUAL_HEX8(0xF1, tpduOf(takeAcknowledgedFrame())[1]);
    TEST_ASSERT_TRUE(device->deviceObject().getProgMode());
}

/// The device's answer to @p request in plain.
std::vector<uint8_t> plainAnswerTo(const std::vector<uint8_t>& request) {
    inject(tp1Frame(kPeer, kDevice.raw, false, request));
    return tpduOf(takeAcknowledgedFrame());
}

// Most reads are 3FF/0CC: in Security Mode they need A+C (AN193). The vectors
// are those of the Data Secure conformance tests.
void test_plain_reads_get_the_negative_answer_of_their_service(void) {
    using Tpdu = std::vector<uint8_t>;
    struct Case {
        const char* what;
        Tpdu request;
        Tpdu answer;
    };
    const Case cases[] = {
        {"device descriptor 0", {0x03, 0x00}, {0x03, 0x40, 0xFF, 0xFF}},  // 3.7.2.6
        {"device descriptor 2", {0x03, 0x02}, {0x03, 0x7F}},
        {"property value", {0x03, 0xD5, 0x00, 0x0B, 0x10, 0x01}, {0x03, 0xD6, 0x00, 0x0B, 0x00, 0x01}},
        {"property description by PID",
         {0x03, 0xD8, 0x00, 0x0B, 0x00}, {0x03, 0xD9, 0x00, 0x0B, 0x00, 0x00, 0x00, 0x00, 0x00}},
        {"property description by index",
         {0x03, 0xD8, 0x00, 0x00, 0x01}, {0x03, 0xD9, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00}},
        {"memory", {0x02, 0x01, 0x03, 0xE0}, {0x02, 0x40, 0x03, 0xE0}},
#if KNX_FEATURE_MEMORY_EXT
        {"extended memory",  // 3.7.2.8
         {0x01, 0xFD, 0x06, 0x00, 0x03, 0xE0}, {0x01, 0xFE, 0xFC, 0x00, 0x03, 0xE0}},
#endif
#if KNX_FEATURE_PROPERTY_EXT
        {"extended property value",  // 3.8.7.1: PID_LOAD_STATE_CONTROL
         {0x01, 0xCC, 0x00, 0x11, 0x00, 0x10, 0x05, 0x01, 0x00, 0x01},
         {0x01, 0xCD, 0x00, 0x11, 0x00, 0x10, 0x05, 0x00, 0x00, 0x01, 0xFC}},
        {"extended property description",  // 3.8.1.3: PID_OBJECT_TYPE
         {0x01, 0xD2, 0x00, 0x11, 0x00, 0x10, 0x01, 0x00, 0x00},
         {0x01, 0xD3, 0x00, 0x11, 0x00, 0x10, 0x01, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
#endif
#if KNX_FEATURE_PROPERTY_EXT && KNX_FEATURE_FUNCTION_PROPERTIES
        {"extended function property state",  // 3.8.8.4: PID_SECURITY_MODE
         {0x01, 0xD5, 0x00, 0x11, 0x00, 0x10, 0x33, 0x00, 0x00},
         {0x01, 0xD6, 0x00, 0x11, 0x00, 0x10, 0x33, 0xFC}},
#endif
    };
    for (const Case& c : cases) {
        const Tpdu answer = plainAnswerTo(c.request);
        if (answer != c.answer) {
            std::printf("wrong answer to: %s\n", c.what);
        }
        TEST_ASSERT_TRUE(answer == c.answer);
    }

    // PID_MAX_APDU_LENGTH is 3FF/1FF: value and description stay readable.
    TEST_ASSERT_EQUAL_UINT32(8u, static_cast<uint32_t>(
        plainAnswerTo({0x03, 0xD5, 0x00, 0x38, 0x10, 0x01}).size()));
    TEST_ASSERT_EQUAL_HEX8(0x01, plainAnswerTo({0x03, 0xD8, 0x00, 0x38, 0x00})[7]);  // max_nr_of_elem

    // With Security Mode off the same requests are served.
    device->securityObject().setSecurityMode(objects::SecurityMode::Disabled);
    TEST_ASSERT_FALSE(plainAnswerTo({0x03, 0x00}) == (Tpdu{0x03, 0x40, 0xFF, 0xFF}));
    TEST_ASSERT_EQUAL_UINT32(12u, static_cast<uint32_t>(
        plainAnswerTo({0x03, 0xD5, 0x00, 0x0B, 0x10, 0x01}).size()));
    TEST_ASSERT_EQUAL_HEX8(0x01, plainAnswerTo({0x03, 0xD8, 0x00, 0x00, 0x01})[7]);
}

// "There shall be no negative confirmation" where the policy is defined at
// service level, and none exists for the unconfirmed services.
void test_plain_writes_without_a_negative_answer_are_ignored(void) {
    const std::vector<uint8_t> requests[] = {
        {0x03, 0x80},                                // A_Restart, Basic Restart
        {0x03, 0x83, 0x01, 0x00},                    // Master Reset with a reserved bit set
        {0x03, 0x81},                                // Master Reset without its erase code
        {0x01, 0x80, 0x01},                          // A_ADC_Read (3FF/00C at service level)
        {0x03, 0xD7, 0x00},                          // A_PropertyValue_Write, truncated
        {0x02, 0x81, 0x03, 0xE0, 0x55},              // A_Memory_Write with Verify Mode off
#if KNX_FEATURE_PROPERTY_EXT
        {0x01, 0xD0, 0x00, 0x00, 0x00, 0x10, 0x36, 0x01, 0x00, 0x01, 0x01},  // _WriteUnCon
#endif
    };
    for (const auto& request : requests) {
        driver->clearSentFrames();
        inject(tp1Frame(kPeer, kDevice.raw, false, request));
        TEST_ASSERT_FALSE(runDeviceUntil([] { return driver->sentFrameCount() > 0u; }, 100u));
    }
    TEST_ASSERT_FALSE(device->deviceObject().getProgMode());

    // With Verify Mode on A_Memory_Write is confirmed, so the refusal is too.
    device->deviceObject().setDeviceControl(0x04u);
    inject(tp1Frame(kPeer, kDevice.raw, false, requests[5]));
    const std::vector<uint8_t> expected{0x02, 0x40, 0x03, 0xE0};
    TEST_ASSERT_TRUE(tpduOf(takeAcknowledgedFrame()) == expected);
}

// ETS synchronises again within half a second when it reconnects. The limit of
// one answer per second delays the second answer, but does not lose it.
void test_two_sync_requests_within_a_second_both_get_an_answer(void) {
    constexpr uint8_t kScfToolSyncRequest = 0x92;
    constexpr uint8_t kScfToolSyncResponse = 0x93;
    const std::array<uint8_t, 6> noSerial{};
    const auto request = [&](uint64_t sequence, uint8_t challenge) {
        const std::array<uint8_t, 6> octets{challenge, 2, 3, 4, 5, 6};
        inject(tp1Frame(kPeer, kDevice.raw, false,
                        secureTpdu(kToolKey, kScfToolSyncRequest, sequence, kPeer, kDevice.raw, false, octets, noSerial)));
    };
    request(0x10u, 1u);
    TEST_ASSERT_EQUAL_HEX8(kScfToolSyncResponse, tpduOf(takeAcknowledgedFrame())[2]);

    request(0x20u, 7u);
    driver->clearSentFrames();
    TEST_ASSERT_FALSE(runDeviceUntil([] { return driver->sentFrameCount() > 0u; }, 700u));
    TEST_ASSERT_EQUAL_HEX8(kScfToolSyncResponse, tpduOf(takeAcknowledgedFrame())[2]);
    TEST_ASSERT_EQUAL_UINT64(0x1Fu, device->securityObject().getToolAccessSequence());
}

#if KNX_FEATURE_PROPERTY_EXT && KNX_FEATURE_FUNCTION_PROPERTIES
using Tpdu = std::vector<uint8_t>;
constexpr uint8_t kScfToolAuthOnly = 0x80;
uint64_t toolSequence = 0;

void sendUnderToolKey(const Tpdu& plain, uint8_t scf, uint64_t sequence,
                      const security::SecureApplicationLayer::Key& key = kToolKey) {
    inject(tp1Frame(kPeer, kDevice.raw, false, secureTpdu(key, scf, sequence, kPeer, kDevice.raw, false, plain)));
}

/// The device's answer to @p request under the Tool Key, verified and in
/// plain; its protection must be that of the request.
Tpdu toolAnswerTo(const Tpdu& request, uint8_t scf = kScfToolAccessData) {
    sendUnderToolKey(request, scf, ++toolSequence);
    const auto tpdu = tpduOf(takeAcknowledgedFrame());
    TEST_ASSERT_EQUAL_HEX8(0xF1, tpdu[1]);
    TEST_ASSERT_EQUAL_HEX8(scf, tpdu[2]);
    objects::SecurityInterfaceObject peerSecurity;
    peerSecurity.setToolKey(kToolKey);
    security::SecureApplicationLayer peer(peerSecurity, [] { return 1000u; }, [](std::span<uint8_t>) {});
    security::SecureFrameInfo info;
    info.source = kDevice;
    info.destination = kPeer.raw;
    info.destinationType = AddressType::Individual;
    std::array<uint8_t, 64> plain{};
    const auto result = peer.processIncoming(info, tpdu, plain);
    TEST_ASSERT_TRUE(result.disposition == security::SecureRxDisposition::Unwrapped);
    return Tpdu(plain.begin(), plain.begin() + static_cast<std::ptrdiff_t>(result.plainLength));
}

/// Nothing may be sent for @p ms.
void expectSilence(uint32_t ms = 150u) {
    driver->clearSentFrames();
    TEST_ASSERT_FALSE(runDeviceUntil([] { return driver->sentFrameCount() > 0u; }, ms));
}

void expectAnswer(const char* what, const Tpdu& answer, const Tpdu& expected) {
    if (answer != expected) {
        std::printf("%s: got", what);
        for (const uint8_t octet : answer) std::printf(" %02X", octet);
        std::printf("\n");
    }
    TEST_ASSERT_TRUE(answer == expected);
}

/// PID_SECURITY_FAILURES_LOG, extended service @p apci (D4 command, D5 read).
Tpdu logRequest(uint8_t apci, const Tpdu& data) {
    Tpdu request{0x01, apci, 0x00, 0x11, 0x00, 0x10, 0x37};
    request.insert(request.end(), data.begin(), data.end());
    return request;
}
Tpdu logAnswer(const Tpdu& data) { return logRequest(0xD6, data); }

const Tpdu kReadSendingSequence{0x01, 0xCC, 0x00, 0x11, 0x00, 0x10, 0x3B, 0x01, 0x00, 0x00};

// Data Secure conformance tests 3.8.12.7 and 3.8.12.8: one failure of each
// kind, the log that results, and what the log answers to bad requests.
void test_security_failures_log_as_in_the_conformance_tests(void) {
    toolSequence = 0x100;
    expectAnswer("clear", toolAnswerTo(logRequest(0xD4, {0x00, 0x00, 0x00})), logAnswer({0x00, 0x00}));
    expectAnswer("no failure yet", toolAnswerTo(logRequest(0xD5, {0x00, 0x01, 0x00})), logAnswer({0xF8, 0x01}));

    const security::SecureApplicationLayer::Key wrongKey{};
    sendUnderToolKey(logRequest(0xD5, {0x00, 0x00}), kScfToolAccessData, ++toolSequence, wrongKey);
    expectSilence();
    // A instead of A+C.
    expectAnswer("authentication only", toolAnswerTo(kReadSendingSequence, kScfToolAuthOnly),
                 {0x01, 0xCD, 0x00, 0x11, 0x00, 0x10, 0x3B, 0x00, 0x00, 0x00, 0xFC});
    sendUnderToolKey(logRequest(0xD5, {0x00, 0x00, 0x00}), kScfToolAccessData, 0u);
    expectSilence();

    const Tpdu counters = logAnswer({0x00, 0x00, 0x00, 0, 0, 0, 1, 0, 1, 0, 1});
    const Tpdu latest = logAnswer({0x00, 0x01, 0x00, static_cast<uint8_t>(kPeer.raw >> 8),
                                   static_cast<uint8_t>(kPeer.raw), 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x02});
    expectAnswer("counters", toolAnswerTo(logRequest(0xD5, {0x00, 0x00, 0x00})), counters);
    expectAnswer("latest", toolAnswerTo(logRequest(0xD5, {0x00, 0x01, 0x00})), latest);

    expectAnswer("read, unknown service", toolAnswerTo(logRequest(0xD5, {0x00, 0x05, 0x00})), logAnswer({0xF2, 0x05}));
    expectAnswer("read, wrong info", toolAnswerTo(logRequest(0xD5, {0x00, 0x00, 0x11})), logAnswer({0xF8, 0x00}));
    expectAnswer("read, unknown index", toolAnswerTo(logRequest(0xD5, {0x00, 0x01, 0x08})), logAnswer({0xF8, 0x01}));
    expectAnswer("read, too short", toolAnswerTo(logRequest(0xD5, {0x00})), logAnswer({0xF8, 0x00}));
    expectAnswer("command, unknown service", toolAnswerTo(logRequest(0xD4, {0x00, 0x05, 0x00})), logAnswer({0xF2, 0x05}));
    expectAnswer("command, wrong info", toolAnswerTo(logRequest(0xD4, {0x00, 0x00, 0x11})), logAnswer({0xF8, 0x00}));
    expectAnswer("command, too short", toolAnswerTo(logRequest(0xD4, {0x00})), logAnswer({0xF8, 0x00}));

    // None of them is a security failure.
    expectAnswer("counters after", toolAnswerTo(logRequest(0xD5, {0x00, 0x00, 0x00})), counters);
    expectAnswer("latest after", toolAnswerTo(logRequest(0xD5, {0x00, 0x01, 0x00})), latest);

    // Every plain request the Access Policies refuse counts, once each.
    (void)plainAnswerTo(logRequest(0xD5, {0x00, 0x00, 0x00}));
    (void)plainAnswerTo({0x03, 0x00});
    TEST_ASSERT_EQUAL_UINT32(3u, device->securityObject().failureCount(objects::SecurityFailure::AccessOrRole));
}

Tpdu extWrite(uint8_t pid, uint8_t value) { return {0x01, 0xCE, 0x00, 0x11, 0x00, 0x10, pid, 0x01, 0x00, 0x01, value}; }
Tpdu extWritten(uint8_t pid) { return {0x01, 0xCF, 0x00, 0x11, 0x00, 0x10, pid, 0x01, 0x00, 0x01, 0x00}; }
Tpdu extRead(uint8_t pid) { return {0x01, 0xCC, 0x00, 0x11, 0x00, 0x10, pid, 0x01, 0x00, 0x01}; }
Tpdu extValue(uint8_t pid, uint8_t value) { return {0x01, 0xCD, 0x00, 0x11, 0x00, 0x10, pid, 0x01, 0x00, 0x01, value}; }

void provokeSequenceError() { sendUnderToolKey(extRead(0x3A), kScfToolAccessData, 1u); }

// Conformance test 3.8.14.1, with Security Mode on and then off: failures are
// flagged always and broadcast, in plain, while PID_SECURITY_REPORT_CONTROL is
// on; only a tool takes the flag back.
void test_security_report_as_in_the_conformance_tests(void) {
    toolSequence = 0x100;
    for (const uint8_t mode : {uint8_t{1}, uint8_t{0}}) {
        device->securityObject().setSecurityMode(mode != 0u ? objects::SecurityMode::Enabled
                                                            : objects::SecurityMode::Disabled);
        expectAnswer("off at first", toolAnswerTo(extRead(0x3A)), extValue(0x3A, 0));
        expectAnswer("control on", toolAnswerTo(extWrite(0x3A, 1)), extWritten(0x3A));
        expectAnswer("control reads on", toolAnswerTo(extRead(0x3A)), extValue(0x3A, 1));

        driver->clearSentFrames();
        provokeSequenceError();
        TEST_ASSERT_TRUE(runDeviceUntil([] { return driver->sentFrameCount() > 0u; }));
        const auto report = driver->sentFrame(0);
        TEST_ASSERT_EQUAL_HEX8(0xB8, report[0] & 0xFCu);  // urgent
        TEST_ASSERT_EQUAL_HEX8(0x00, report[3] | report[4]);  // broadcast
        TEST_ASSERT_EQUAL_HEX8(0xE6, report[5]);
        expectAnswer("report", tpduOf(report), {0x03, 0xDB, 0x00, 0x11, 0x39, 0x00, 0x01});
        (void)runDeviceUntil([] { return false; }, 50u);

        // A burst is one more report, a second after the last.
        for (int i = 0; i < 5; ++i) {
            provokeSequenceError();
        }
        driver->clearSentFrames();
        (void)runDeviceUntil([] { return false; }, 2500u);
        // Nobody acknowledges here, so the data link layer repeats each one;
        // a repetition has the repeat flag (b5) of its control field cleared.
        uint32_t reports = 0;
        for (size_t i = 0; i < driver->sentFrameCount(); ++i) {
            reports += (driver->sentFrame(i)[0] & 0x20u) != 0u ? 1u : 0u;
        }
        TEST_ASSERT_EQUAL_UINT32(1u, reports);

        expectAnswer("report cleared", toolAnswerTo(extWrite(0x39, 0)), extWritten(0x39));
        expectAnswer("report reads clear", toolAnswerTo(extRead(0x39)), extValue(0x39, 0));
        expectAnswer("control off", toolAnswerTo(extWrite(0x3A, 0)), extWritten(0x3A));
        provokeSequenceError();
        expectSilence(1500u);
        expectAnswer("still flagged", toolAnswerTo(extRead(0x39)), extValue(0x39, 1));
    }
}

// 15F/04C: with Security Mode off the Tool may switch it on with
// authentication alone, and then not off again.
void test_security_mode_takes_authentication_alone_only_while_off(void) {
    toolSequence = 0x100;
    device->securityObject().setSecurityMode(objects::SecurityMode::Disabled);
    const Tpdu on{0x01, 0xD4, 0x00, 0x11, 0x00, 0x10, 0x33, 0x00, 0x00, 0x01};
    const Tpdu off{0x01, 0xD4, 0x00, 0x11, 0x00, 0x10, 0x33, 0x00, 0x00, 0x00};
    expectAnswer("plain", plainAnswerTo(on), {0x01, 0xD6, 0x00, 0x11, 0x00, 0x10, 0x33, 0xFC});
    TEST_ASSERT_FALSE(device->securityObject().isSecurityEnabled());
    expectAnswer("on", toolAnswerTo(on, kScfToolAuthOnly), {0x01, 0xD6, 0x00, 0x11, 0x00, 0x10, 0x33, 0x00, 0x00});
    TEST_ASSERT_TRUE(device->securityObject().isSecurityEnabled());
    expectAnswer("off", toolAnswerTo(off, kScfToolAuthOnly), {0x01, 0xD6, 0x00, 0x11, 0x00, 0x10, 0x33, 0xFC});
    TEST_ASSERT_TRUE(device->securityObject().isSecurityEnabled());
    TEST_ASSERT_EQUAL_UINT32(2u, device->securityObject().failureCount(objects::SecurityFailure::AccessOrRole));
}
#endif

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_secured_group_write_over_virtual_tp1_reaches_the_group_object);
    RUN_TEST(test_secured_management_request_over_virtual_tp1_gets_a_secured_answer);
    RUN_TEST(test_plain_management_writes_get_the_negative_answer_of_their_service);
    RUN_TEST(test_plain_reads_get_the_negative_answer_of_their_service);
    RUN_TEST(test_plain_writes_without_a_negative_answer_are_ignored);
    RUN_TEST(test_two_sync_requests_within_a_second_both_get_an_answer);
#if KNX_FEATURE_PROPERTY_EXT && KNX_FEATURE_FUNCTION_PROPERTIES
    RUN_TEST(test_security_failures_log_as_in_the_conformance_tests);
    RUN_TEST(test_security_report_as_in_the_conformance_tests);
    RUN_TEST(test_security_mode_takes_authentication_alone_only_while_off);
#endif
    return UNITY_END();
}
