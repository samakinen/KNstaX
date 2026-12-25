// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

#include "unity.h"

#include "knx/bau/bau.hpp"
#include "knx/datalink/frame_codec.hpp"
#include "knx/objects/object_persistence.hpp"
#include "knx/objects/security_interface_object.hpp"
#include "knx/physical/null_tp1_medium_backend.hpp"
#include "knx/physical/tp1_mac_physical.hpp"
#include "knx/platform/linux_platform.hpp"
#include "knx/product/commissioned_product.hpp"
#include "knx/product/commissioned_product_export.hpp"
#if KNX_SECURE_ENABLED && KNX_IP_TUNNELING
#include "knx/netip/ip_secure/secure_session.hpp"
#include "knx/netip/ip_secure/secure_session_bootstrap.hpp"
#include "knx/netip/ip_secure/secure_wrapper.hpp"
#include "knx/security/data_secure.hpp"
#endif
#include <chrono>
#include <thread>

#include <algorithm>
#include <array>
#include <filesystem>
#include <vector>
#include <memory>
#include <string>

using namespace knx;
using namespace knx::product;

namespace {

enum class CommissionedSurfacePort : uint16_t {
    RelayCommand = 7,
    RelayState = 11,
};

enum class CommissionedSurfaceParameter : uint16_t {
    DefaultRelayState = 5,
};

inline constexpr auto kCommissionedSurfaceParameters =
    params::parameterLayout(params::parameterBlock<CommissionedSurfaceParameter>(
        {.key = "device", .name = "Device"},
        params::param<CommissionedSurfaceParameter::DefaultRelayState, bool>(
            {.name = "Default relay state", .def = false, .key = "default_relay_state"})));

constexpr auto kCommissionedSurfaceProduct =
    makeCommissionedProduct<kCommissionedSurfaceParameters>(
        makeEndpointDefinition<CommissionedSurfacePort,
                               semantics::SwitchCommand<CommissionedSurfacePort::RelayCommand,
                                                        "relay_command">,
                               semantics::SwitchState<CommissionedSurfacePort::RelayState,
                                                      "relay_state">>(
            ProductIdentity{
                .productKey = "commissioned_surface",
                .productDisplayName = "Commissioned Surface",
                .manufacturerId = ManufacturerId(0x00FA),
                .medium = endpoint::Medium::TP1,
                .applicationNumber = 17,
                .applicationVersion = 1,
                .firmwareRevision = 1,
                .maxApduLength = knx::config::MAX_APDU_LENGTH,
            },
            PersistencePolicy{
                .namespacePrefix = "commissioned_surface",
                .schemaVersion = 3,
                .persistKnxState = true,
            }));

std::unique_ptr<physical::Tp1MediumBackend> makeNullBackend()
{
    return std::unique_ptr<physical::Tp1MediumBackend>(new physical::NullTp1MediumBackend());
}

/// Keeps every frame it is asked to send and confirms it at once, as a
/// transceiver that got an acknowledge would.
class RecordingTp1Backend final : public physical::Tp1MediumBackend {
public:
    explicit RecordingTp1Backend(std::vector<std::vector<uint8_t>>& sent) : _sent(sent) {}
    int failingInits{0};  ///< how many of the next init() calls fail
    util::Result<void> init(const physical::Tp1MediumConfig&) override
    {
        if (failingInits > 0) {
            --failingInits;
            return util::ErrorCode::OperationFailed;
        }
        _state = physical::Tp1MediumState::Idle;
        return util::Result<void>::ok();
    }
    void close() override { _state = physical::Tp1MediumState::Uninitialized; }
    util::Result<size_t> sendFrame(std::span<const uint8_t> frame) override
    {
        _sent.emplace_back(frame.begin(), frame.end());
        physical::Tp1RxEvent event;
        event.type = physical::Tp1RxEventType::TxAckResponse;
        event.ackClass = physical::Tp1AckClass::Ack;
        if (_callback) {
            _callback(event, _context);
        }
        return frame.size();
    }
    void setEventCallback(physical::Tp1EventCallback callback, void* context) override
    {
        _callback = std::move(callback);
        _context = context;
    }
    physical::Tp1MediumState getState() const override { return _state; }
    physical::Tp1CapabilityProfile getCapabilities() const override
    {
        physical::Tp1CapabilityProfile caps;
        caps.supportsDetailedTxConfirm = true;
        return caps;
    }
    util::Result<void> setBusMonitorMode(bool) override { return util::Result<void>::ok(); }
    util::Result<void> service() override { return util::Result<void>::ok(); }

private:
    std::vector<std::vector<uint8_t>>& _sent;
    physical::Tp1MediumState _state{physical::Tp1MediumState::Uninitialized};
    physical::Tp1EventCallback _callback{};
    void* _context{nullptr};
};

} // namespace

void setUp(void) {}
void tearDown(void) {}

void test_product_commissioned_surface_uses_public_commissioning_apis_by_default(void)
{
    platform::LinuxPlatform platform;
    bool relayState = false;
    bool faultSeen = false;

    auto result = startCommissionedProduct(
        platform,
        kCommissionedSurfaceProduct,
        makeCommissionedBindings(kCommissionedSurfaceProduct)
            .onCommand<CommissionedSurfacePort::RelayCommand>([&](bool on) {
                relayState = on;
            })
            .provideState<CommissionedSurfacePort::RelayState>([&]() {
                return relayState;
            })
            .onFault([&](FaultInfo info) {
                faultSeen = (info.code == FaultCode::InternalError)
                            && info.detail != nullptr
                            && std::string(info.detail) == "commissioned";
            }),
        makeNullBackend());

    TEST_ASSERT_TRUE(result.isOk());

    auto runtime = std::move(result.value());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(CommissionedTransportPath::Tp1MediumBackend),
                          static_cast<int>(runtime->transportPath()));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(CommissionedSupportTier::ProductGrade),
                          static_cast<int>(runtime->supportTier()));
    TEST_ASSERT_TRUE(runtime->isProductGradePath());
    TEST_ASSERT_EQUAL_STRING("commissioned_surface",
                             runtime->knxPersistenceIdentity().instanceKey.c_str());
    TEST_ASSERT_EQUAL_STRING("commissioned_surface",
                             runtime->knxPersistenceIdentity().storageNamespace.c_str());
    TEST_ASSERT_EQUAL_UINT16(3u, runtime->knxPersistenceIdentity().schemaVersion);
    TEST_ASSERT_TRUE(isInitialIndividualAddress(runtime->individualAddress()));
    const auto relayDefault = [&] {
        return runtime->parameters()
            .template block<CommissionedSurfaceParameter>()
            .template get<CommissionedSurfaceParameter::DefaultRelayState>();
    };
    TEST_ASSERT_FALSE(relayDefault());

    TEST_ASSERT_TRUE(runtime->template setParameter<CommissionedSurfaceParameter::DefaultRelayState>(true).isOk());
    TEST_ASSERT_TRUE(relayDefault());
    TEST_ASSERT_TRUE(runtime->applyCommissionedGroupAddresses(
        groupAddressBinding(CommissionedSurfacePort::RelayState, GroupAddress(2, 1, 9)))
                         .isOk());
    const auto publish = runtime->publish(CommissionedSurfacePort::RelayState, true);
    TEST_ASSERT_TRUE(publish.isError());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(util::ErrorCode::OperationNotReady),
                          static_cast<int>(publish.error()));
    TEST_ASSERT_EQUAL_UINT(0u, runtime->pendingBusActionCount());
    TEST_ASSERT_NULL(runtime->pendingBusActionAt(0u));

    runtime->reportFault({FaultCode::InternalError, "commissioned"});
    TEST_ASSERT_TRUE(faultSeen);
}

void test_product_commissioned_surface_honors_storage_namespace_override(void)
{
    platform::LinuxPlatform platform;
    bool relayState = true;

    auto result = startCommissionedProduct(
        platform,
        kCommissionedSurfaceProduct,
        makeCommissionedBindings(kCommissionedSurfaceProduct)
            .onCommand<CommissionedSurfacePort::RelayCommand>([&](bool on) {
                relayState = on;
            })
            .provideState<CommissionedSurfacePort::RelayState>([&]() {
                return relayState;
            }),
        CommissionedProductOptions{
            .persistence = {
                .instanceKey = "beta",
                .storageNamespace = "custom_commissioned_surface_beta",
            },
            .standaloneDemoIndividualAddress = IndividualAddress(1, 1, 43),
            .mediumBackend = makeNullBackend(),
            .restoreKnxStateOnBoot = true,
        });

    TEST_ASSERT_TRUE(result.isOk());

    auto runtime = std::move(result.value());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(CommissionedTransportPath::Tp1MediumBackend),
                          static_cast<int>(runtime->transportPath()));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(CommissionedSupportTier::ProductGrade),
                          static_cast<int>(runtime->supportTier()));
    TEST_ASSERT_TRUE(runtime->isProductGradePath());
    TEST_ASSERT_EQUAL_STRING("beta", runtime->knxPersistenceIdentity().instanceKey.c_str());
    TEST_ASSERT_EQUAL_STRING("custom_commissioned_surface_beta",
                             runtime->knxPersistenceIdentity().storageNamespace.c_str());
    TEST_ASSERT_EQUAL_UINT16(IndividualAddress(1, 1, 43).raw, runtime->individualAddress().raw);
    TEST_ASSERT_TRUE(runtime->applyCommissionedGroupAddress(CommissionedSurfacePort::RelayState,
                                                           GroupAddress(2, 1, 10))
                         .isOk());
    TEST_ASSERT_TRUE(runtime->publish(CommissionedSurfacePort::RelayState, true).isOk());
    const std::string namespaceView(runtime->knxPersistenceNamespace());
    TEST_ASSERT_EQUAL_STRING("custom_commissioned_surface_beta", namespaceView.c_str());
}

void test_product_commissioned_surface_starts_via_tp1_mac_physical(void)
{
    platform::LinuxPlatform platform;

    auto physical = std::make_unique<physical::Tp1MacPhysical>(
        std::unique_ptr<physical::Tp1MediumBackend>(new physical::NullTp1MediumBackend()));

    auto result = startCommissionedProduct(
        platform,
        kCommissionedSurfaceProduct,
        makeCommissionedBindings(kCommissionedSurfaceProduct),
        std::move(physical));

    // NullTp1MediumBackend always succeeds so Tp1MacPhysical init should succeed too.
    TEST_ASSERT_TRUE(result.isOk());

    auto runtime = std::move(result.value());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(CommissionedTransportPath::Tp1MacPhysical),
                          static_cast<int>(runtime->transportPath()));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(CommissionedSupportTier::AdvancedManual),
                          static_cast<int>(runtime->supportTier()));
    TEST_ASSERT_FALSE(runtime->isProductGradePath());
    TEST_ASSERT_TRUE(isInitialIndividualAddress(runtime->individualAddress()));
}

void test_product_commissioned_serial_number_comes_from_the_platform(void)
{
    // PID_SERIAL_NUMBER: manufacturer id, then the platform's unique number.
    platform::LinuxPlatform platform;
    const uint32_t unique = platform.uniqueSerialNumber();
    TEST_ASSERT_NOT_EQUAL(0u, unique);

    auto result = startCommissionedProduct(
        platform,
        kCommissionedSurfaceProduct,
        makeCommissionedBindings(kCommissionedSurfaceProduct),
        makeNullBackend());
    TEST_ASSERT_TRUE(result.isOk());
    auto runtime = std::move(result.value());

    const auto serial = runtime->deviceObject().getSerialNumber();
    const uint8_t expected[6] = {
        0x00, 0xFA,
        static_cast<uint8_t>(unique >> 24), static_cast<uint8_t>(unique >> 16),
        static_cast<uint8_t>(unique >> 8), static_cast<uint8_t>(unique),
    };
    TEST_ASSERT_EQUAL_UINT32(6u, serial.size());
    TEST_ASSERT_EQUAL_MEMORY(expected, serial.data(), 6);
}

// link() hands firmware the raw data link: the frame reaches the medium as the
// caller built it, with no transport or application layer in between, and
// sendFrame() returns once the medium has confirmed it.
void test_product_commissioned_link_sends_a_raw_frame_to_the_medium(void)
{
    platform::LinuxPlatform platform;
    std::vector<std::vector<uint8_t>> sent;
    auto result = startCommissionedProduct(
        platform,
        kCommissionedSurfaceProduct,
        makeCommissionedBindings(kCommissionedSurfaceProduct),
        std::unique_ptr<physical::Tp1MediumBackend>(new RecordingTp1Backend(sent)));
    TEST_ASSERT_TRUE(result.isOk());
    auto runtime = std::move(result.value());
    sent.clear();  // whatever the start-up sent

    datalink::LDataFrame frame;
    frame.source = IndividualAddress(1, 1, 4);
    frame.destination = GroupAddress(IndividualAddress(1, 1, 3).raw);
    frame.destinationType = AddressType::Individual;
    frame.priority = Priority::System;
    frame.hopCount = 6;
    const std::array<uint8_t, 2> deviceDescriptorRead{0x03, 0x00};
    frame.tpdu.assign(deviceDescriptorRead);

    TEST_ASSERT_TRUE(runtime->link().sendFrame(frame).isOk());

    TEST_ASSERT_EQUAL_UINT32(1u, sent.size());
    datalink::LDataFrame decoded;
    TEST_ASSERT_TRUE(datalink::FrameCodec::decodeFrame(sent[0], decoded).isOk());
    TEST_ASSERT_EQUAL_HEX16(IndividualAddress(1, 1, 4).raw, decoded.source.raw);
    TEST_ASSERT_EQUAL_HEX16(IndividualAddress(1, 1, 3).raw, decoded.destination.raw);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(AddressType::Individual), static_cast<int>(decoded.destinationType));
    TEST_ASSERT_EQUAL_UINT32(2u, decoded.tpdu.size());
    TEST_ASSERT_EQUAL_HEX8(0x03, decoded.tpdu[0]);
    TEST_ASSERT_EQUAL_HEX8(0x00, decoded.tpdu[1]);
}

// The product in memory of its own, on a bus driver that stays the caller's.
void test_product_commissioned_starts_in_provided_storage(void)
{
    platform::LinuxPlatform devicePlatform;
    std::vector<std::vector<uint8_t>> backendSent;
    RecordingTp1Backend backend(backendSent);
    CommissionedProductStorage<decltype(kCommissionedSurfaceProduct)> storage;
    TEST_ASSERT_FALSE(storage.used());

    auto started = startCommissionedProduct(
        storage, devicePlatform, kCommissionedSurfaceProduct,
        makeCommissionedBindings(kCommissionedSurfaceProduct), backend,
        CommissionedProductOptions{
            .persistence = {.storageNamespace = "commissioned_surface_static"},
            .standaloneDemoIndividualAddress = IndividualAddress(1, 1, 44),
        });
    TEST_ASSERT_TRUE(started.isOk());
    auto* const runtime = started.value();
    const auto* const memory = reinterpret_cast<const std::byte*>(&storage);
    TEST_ASSERT_TRUE(reinterpret_cast<const std::byte*>(runtime) >= memory
                     && reinterpret_cast<const std::byte*>(runtime + 1) <= memory + sizeof(storage));
    TEST_ASSERT_TRUE(runtime->isProductGradePath());
    TEST_ASSERT_EQUAL_UINT16(IndividualAddress(1, 1, 44).raw, runtime->individualAddress().raw);

    TEST_ASSERT_TRUE(runtime->applyCommissionedGroupAddress(CommissionedSurfacePort::RelayState,
                                                           GroupAddress(2, 1, 11)).isOk());
    backendSent.clear();
    TEST_ASSERT_TRUE(runtime->publish(CommissionedSurfacePort::RelayState, true).isOk());
    for (int i = 0; i < 20 && backendSent.empty(); ++i) {
        runtime->loop();
    }
    TEST_ASSERT_EQUAL_UINT32(1u, backendSent.size());

    // One start per storage.
    auto again = startCommissionedProduct(
        storage, devicePlatform, kCommissionedSurfaceProduct,
        makeCommissionedBindings(kCommissionedSurfaceProduct), backend);
    TEST_ASSERT_TRUE(again.error() == util::ErrorCode::ResourceUnavailable);

    // The storage never does this, for a device does not end. A test does, and
    // the platform waits for the device's receive task.
    std::destroy_at(runtime);
}

// A device whose bus driver does not open is closed and stays in place: it
// answers as one that was not started, until stop() makes room for another.
void test_product_runtime_after_a_failed_start(void)
{
    platform::LinuxPlatform platform;
    std::vector<std::vector<uint8_t>> sent;
    RecordingTp1Backend backend(sent);
    backend.failingInits = 1;
    endpoint::EndpointRuntime<std::remove_cvref_t<decltype(kCommissionedSurfaceProduct.endpointDefinition)>> runtime(
        kCommissionedSurfaceProduct.endpointDefinition,
        endpoint::makeEndpointBindings(kCommissionedSurfaceProduct.endpointDefinition),
        endpoint::EndpointInstanceConfig{.persistenceNamespace = "commissioned_surface_retry"});

    TEST_ASSERT_TRUE(runtime.start(platform, backend).isError());
    TEST_ASSERT_TRUE(backend.getState() == physical::Tp1MediumState::Uninitialized);
    TEST_ASSERT_TRUE(runtime.publish(CommissionedSurfacePort::RelayState, true).isError());
    runtime.loop();
    TEST_ASSERT_TRUE(runtime.start(platform, backend).error() == util::ErrorCode::OperationNotReady);

    runtime.stop();
    TEST_ASSERT_TRUE(runtime.start(platform, backend).isOk());
    TEST_ASSERT_TRUE(runtime.start(platform, backend).isOk());  // already started
    TEST_ASSERT_TRUE(backend.getState() == physical::Tp1MediumState::Idle);
    runtime.stop();
}

void test_product_commissioned_surface_forwards_owner_work_hint_and_notification(void)
{
    using runtime_type = CommissionedProductRuntime<decltype(kCommissionedSurfaceProduct)>;

    bool relayState = true;
    unsigned int workAvailableCount = 0u;

    auto endpointBindings = endpoint::makeEndpointBindings(kCommissionedSurfaceProduct.endpointDefinition)
                              .provideState<CommissionedSurfacePort::RelayState>([&]() {
                                  return relayState;
                              });

    runtime_type runtime(
        kCommissionedSurfaceProduct,
        std::move(endpointBindings),
        detail::ParameterCallbacks<typename runtime_type::parameters_type>{},
        {},
        CommissionedProductOptions{
            .standaloneDemoIndividualAddress = IndividualAddress(1, 1, 44),
            .restoreKnxStateOnBoot = false,
        });

    runtime.setWorkAvailableCallback([&workAvailableCount]() {
        ++workAvailableCount;
    });

    auto hint = runtime.ownerWorkHint();
    TEST_ASSERT_FALSE(hint.hasImmediateWork());
    TEST_ASSERT_EQUAL_UINT(0u, hint.pendingLoopWorkItems);
    TEST_ASSERT_EQUAL_UINT(0u, hint.pendingDeferredWorkItems);

    TEST_ASSERT_TRUE(runtime.publish(CommissionedSurfacePort::RelayState, relayState).isOk());

    hint = runtime.ownerWorkHint();
    TEST_ASSERT_TRUE(hint.hasImmediateWork());
    TEST_ASSERT_TRUE(hint.shouldCallLoop());
    TEST_ASSERT_EQUAL_UINT(1u, hint.pendingLoopWorkItems);
    TEST_ASSERT_EQUAL_UINT(0u, hint.pendingDeferredWorkItems);
    TEST_ASSERT_EQUAL_UINT(1u, workAvailableCount);
    TEST_ASSERT_EQUAL_UINT(1u, runtime.pendingBusActionCount());
}

void test_product_commissioned_export_includes_parameters(void)
{
    constexpr auto exportDesc = makeCommissionedExportDescriptor(kCommissionedSurfaceProduct);

    // Two communication objects defined in the fixture
    TEST_ASSERT_EQUAL_UINT(2u, exportDesc.kCommunicationObjectCount);

    // One parameter defined in the fixture, exported with its block
    const std::string json = exportCommissionedProductToJson(kCommissionedSurfaceProduct);
    TEST_ASSERT_TRUE(json.find("\"parameterImage\":{\"size\":1,") != std::string::npos);
    TEST_ASSERT_TRUE(json.find("{\"id\":5,\"key\":\"default_relay_state\",\"name\":\"Default relay state\","
                               "\"valueKind\":1,\"sizeInBit\":8,\"offset\":0,\"default\":0}")
                     != std::string::npos);
}

void test_product_commissioned_security_off_by_default(void)
{
    // Default options must leave security disabled — no accidental secure mode.
    platform::LinuxPlatform platform;

    auto result = startCommissionedProduct(
        platform,
        kCommissionedSurfaceProduct,
        makeCommissionedBindings(kCommissionedSurfaceProduct),
        makeNullBackend());

    TEST_ASSERT_TRUE(result.isOk());
    auto runtime = std::move(result.value());

    TEST_ASSERT_FALSE(runtime->isSecurityEnabled());
    TEST_ASSERT_FALSE(runtime->hasEtsToolKey());
}

void test_product_commissioned_secure_options_wires_tool_key(void)
{
    // A factory Tool Key with Security Mode on at Factory Reset: both in
    // force on a fresh device.
    platform::LinuxPlatform platform;

    const std::array<uint8_t, 16> kToolKey = {
        0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08,
        0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x10,
    };

    auto result = startCommissionedProduct(
        platform,
        kCommissionedSurfaceProduct,
        makeCommissionedBindings(kCommissionedSurfaceProduct),
        CommissionedProductOptions{
            .mediumBackend = makeNullBackend(),
            .secure = SecureCommissioningOptions{
                .factoryToolKey = kToolKey,
                .securityModeAtFactoryReset = true,
            },
        });

    TEST_ASSERT_TRUE(result.isOk());
    auto runtime = std::move(result.value());

    TEST_ASSERT_TRUE(runtime->isSecurityEnabled());
    TEST_ASSERT_TRUE(runtime->hasEtsToolKey());
}

void test_product_commissioned_secure_options_enabled_no_key(void)
{
    // Security Mode without a factory Tool Key leaves the key unset — valid
    // for devices that receive keys via ETS later.
    platform::LinuxPlatform platform;

    auto result = startCommissionedProduct(
        platform,
        kCommissionedSurfaceProduct,
        makeCommissionedBindings(kCommissionedSurfaceProduct),
        CommissionedProductOptions{
            .mediumBackend = makeNullBackend(),
            .secure = SecureCommissioningOptions{
                .securityModeAtFactoryReset = true,
            },
        });

    TEST_ASSERT_TRUE(result.isOk());
    auto runtime = std::move(result.value());

    TEST_ASSERT_TRUE(runtime->isSecurityEnabled());
    TEST_ASSERT_FALSE(runtime->hasEtsToolKey());
}

void test_product_commissioned_apply_ets_tool_key_post_start(void)
{
    // applyEtsToolKey() must enable security mode and store the key after start.
    platform::LinuxPlatform platform;

    auto result = startCommissionedProduct(
        platform,
        kCommissionedSurfaceProduct,
        makeCommissionedBindings(kCommissionedSurfaceProduct),
        makeNullBackend());

    TEST_ASSERT_TRUE(result.isOk());
    auto runtime = std::move(result.value());

    TEST_ASSERT_FALSE(runtime->isSecurityEnabled());
    TEST_ASSERT_FALSE(runtime->hasEtsToolKey());

    const std::array<uint8_t, 16> kKey = {
        0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF, 0x00, 0x11,
        0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99,
    };

    TEST_ASSERT_TRUE(runtime->applyEtsToolKey(kKey).isOk());
    TEST_ASSERT_TRUE(runtime->isSecurityEnabled());
    TEST_ASSERT_TRUE(runtime->hasEtsToolKey());
}

void test_product_commissioned_apply_ets_group_key_post_start(void)
{
    // applyEtsGroupKey() must not crash and return ok.
    platform::LinuxPlatform platform;

    auto result = startCommissionedProduct(
        platform,
        kCommissionedSurfaceProduct,
        makeCommissionedBindings(kCommissionedSurfaceProduct),
        makeNullBackend());

    TEST_ASSERT_TRUE(result.isOk());
    auto runtime = std::move(result.value());

    const std::array<uint8_t, 16> kGroupKey = {
        0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88,
        0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF, 0x00,
    };

    const auto r = runtime->applyEtsGroupKey(GroupAddress(1, 2, 3), kGroupKey);
    TEST_ASSERT_TRUE(r.isOk());
}

void test_product_commissioned_secure_options_yield_to_the_stored_tool_key(void)
{
    // SecureCommissioningOptions are the device's factory defaults: what ETS
    // downloaded and the device stored comes back over them at every start.
    // Applied after start(), as they used to be, they put the device back on
    // its factory key and Security Mode behind ETS's back on every boot.
    const std::array<uint8_t, 16> kFactoryKey = {
        0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08,
        0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x10,
    };
    const std::array<uint8_t, 16> kEtsKey = {
        0x4E, 0x51, 0xA5, 0xC0, 0xA1, 0xA0, 0x4A, 0xB8,
        0x74, 0xED, 0xDB, 0xC0, 0xF6, 0xF1, 0xE9, 0x7C,
    };
    const std::string kNamespace = "secure_defaults_surface";
    std::error_code ec;
    (void)std::filesystem::remove_all(objects::persistenceNamespaceDir(kNamespace), ec);

    {
        // A device ETS commissioned with Security Mode left off and its own
        // Tool Key, as the store holds it after the download.
        platform::LinuxPlatform platform;
        bau::BusAccessUnit device(platform, makeNullBackend());
        TEST_ASSERT_TRUE(device.init(IndividualAddress(1, 1, 45), kNamespace, 3).isOk());
        TEST_ASSERT_TRUE(device.writeProperty(
            InterfaceObjectType::security(), InterfaceObjectInstance(1),
            static_cast<application::PropertyID>(objects::SecurityProperty::ToolKey), 1,
            std::span<const uint8_t>(kEtsKey)).isOk());
        device.flushPendingPersistence();
        device.close();
    }

    platform::LinuxPlatform platform;
    auto result = startCommissionedProduct(
        platform,
        kCommissionedSurfaceProduct,
        makeCommissionedBindings(kCommissionedSurfaceProduct),
        CommissionedProductOptions{
            .persistence = {.storageNamespace = kNamespace},
            .mediumBackend = makeNullBackend(),
            .secure = SecureCommissioningOptions{
                .factoryToolKey = kFactoryKey,
                .securityModeAtFactoryReset = true,
            },
        });
    TEST_ASSERT_TRUE(result.isOk());
    auto runtime = std::move(result.value());

    TEST_ASSERT_TRUE(runtime->toolKeyInForceIs(kEtsKey));
    TEST_ASSERT_FALSE(runtime->toolKeyInForceIs(kFactoryKey));
    TEST_ASSERT_FALSE(runtime->isSecurityEnabled());

    runtime.reset();
    (void)std::filesystem::remove_all(objects::persistenceNamespaceDir(kNamespace), ec);
}

// What a Data Secure device ships as: the FDSK installed, Security Mode off
// until ETS turns it on. Three moments of its life, with the same options at
// every start: fresh, after an ETS secure download, after a Factory Reset.
namespace {

constexpr std::array<uint8_t, 16> kFdsk = {
    0x0F, 0x0E, 0x0D, 0x0C, 0x0B, 0x0A, 0x09, 0x08,
    0x07, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01, 0x00,
};
constexpr std::array<uint8_t, 16> kDownloadedToolKey = {
    0x4E, 0x51, 0xA5, 0xC0, 0xA1, 0xA0, 0x4A, 0xB8,
    0x74, 0xED, 0xDB, 0xC0, 0xF6, 0xF1, 0xE9, 0x7C,
};
const std::string kFdskNamespace = "secure_fdsk_surface";

auto startFdskProduct(platform::LinuxPlatform& platform, int* factoryResets = nullptr)
{
    auto bindings = makeCommissionedBindings(kCommissionedSurfaceProduct);
    if (factoryResets != nullptr) {
        bindings.onFactoryReset([factoryResets]() { ++*factoryResets; });
    }
    auto result = startCommissionedProduct(
        platform,
        kCommissionedSurfaceProduct,
        std::move(bindings),
        CommissionedProductOptions{
            .persistence = {.storageNamespace = kFdskNamespace},
            .mediumBackend = makeNullBackend(),
            .secure = SecureCommissioningOptions{.factoryToolKey = kFdsk},
        });
    TEST_ASSERT_TRUE(result.isOk());
    return std::move(result.value());
}

void eraseFdskStore()
{
    std::error_code ec;
    (void)std::filesystem::remove_all(objects::persistenceNamespaceDir(kFdskNamespace), ec);
}

} // namespace

void test_product_fdsk_fresh_device_has_the_fdsk_and_mode_off(void)
{
    eraseFdskStore();
    {
        platform::LinuxPlatform platform;
        auto runtime = startFdskProduct(platform);
        TEST_ASSERT_TRUE(runtime->toolKeyInForceIs(kFdsk));
        TEST_ASSERT_FALSE(runtime->isSecurityEnabled());
        TEST_ASSERT_TRUE(runtime->deviceCertificateStatus(kFdsk) == security::DeviceCertificateStatus::Valid);
    }
    eraseFdskStore();
}

void test_product_fdsk_yields_to_the_ets_download_across_restarts(void)
{
    eraseFdskStore();
    {
        platform::LinuxPlatform platform;
        auto runtime = startFdskProduct(platform);
        TEST_ASSERT_TRUE(runtime->toolKeyInForceIs(kFdsk));
    }
    {
        // The end of an ETS secure download, as it lands in the store: ETS's
        // own Tool Key and Security Mode on.
        platform::LinuxPlatform platform;
        bau::BusAccessUnit device(platform, makeNullBackend());
        TEST_ASSERT_TRUE(device.init(IndividualAddress(1, 1, 46), kFdskNamespace, 3).isOk());
        device.securityObject().setSecurityMode(objects::SecurityMode::Enabled);
        TEST_ASSERT_TRUE(device.writeProperty(
            InterfaceObjectType::security(), InterfaceObjectInstance(1),
            static_cast<application::PropertyID>(objects::SecurityProperty::ToolKey), 1,
            std::span<const uint8_t>(kDownloadedToolKey)).isOk());
        device.flushPendingPersistence();
        device.close();
    }
    for (int boot = 0; boot < 2; ++boot) {
        platform::LinuxPlatform platform;
        auto runtime = startFdskProduct(platform);
        TEST_ASSERT_TRUE(runtime->toolKeyInForceIs(kDownloadedToolKey));
        TEST_ASSERT_FALSE(runtime->toolKeyInForceIs(kFdsk));
        TEST_ASSERT_TRUE(runtime->isSecurityEnabled());
        TEST_ASSERT_TRUE(runtime->deviceCertificateStatus(kFdsk) ==
                         security::DeviceCertificateStatus::ToolKeyReplaced);
    }
    eraseFdskStore();
}

void test_product_fdsk_returns_after_a_factory_reset(void)
{
    eraseFdskStore();
    {
        platform::LinuxPlatform platform;
        bau::BusAccessUnit device(platform, makeNullBackend());
        TEST_ASSERT_TRUE(device.init(IndividualAddress(1, 1, 46), kFdskNamespace, 3).isOk());
        device.securityObject().setSecurityMode(objects::SecurityMode::Enabled);
        TEST_ASSERT_TRUE(device.writeProperty(
            InterfaceObjectType::security(), InterfaceObjectInstance(1),
            static_cast<application::PropertyID>(objects::SecurityProperty::ToolKey), 1,
            std::span<const uint8_t>(kDownloadedToolKey)).isOk());
        device.flushPendingPersistence();
        device.close();
    }
    // Erasing the stored state also returns to the FDSK (a product must not
    // do it, since it loses the Sequence Number Sending: factoryReset() is the
    // device's factory reset, below); a KNX Master Reset 02h leaves the
    // factory state stored instead, covered in test_ets_connected_session.
    eraseFdskStore();
    {
        platform::LinuxPlatform platform;
        auto runtime = startFdskProduct(platform);
        TEST_ASSERT_TRUE(runtime->toolKeyInForceIs(kFdsk));
        TEST_ASSERT_FALSE(runtime->isSecurityEnabled());
    }
    eraseFdskStore();
}

// The transmitting objects a project left unlinked are reported until the
// project links them; a reserved transmit policy stays the inert default.
void test_product_reports_unlinked_objects_and_reserves_policies(void)
{
    const std::string ns = "unlinked_surface";
    std::error_code ec;
    (void)std::filesystem::remove_all(objects::persistenceNamespaceDir(ns), ec);
    {
        platform::LinuxPlatform platform;
        auto result = startCommissionedProduct(
            platform,
            kCommissionedSurfaceProduct,
            makeCommissionedBindings(kCommissionedSurfaceProduct),
            CommissionedProductOptions{
                .persistence = {.storageNamespace = ns},
                .mediumBackend = makeNullBackend(),
            });
        TEST_ASSERT_TRUE(result.isOk());
        auto runtime = std::move(result.value());

        std::vector<uint16_t> unlinked;
        std::vector<std::string> names;
        const auto collect = [&](auto logicalId, uint16_t, std::string_view name) {
            unlinked.push_back(static_cast<uint16_t>(logicalId));
            names.emplace_back(name);
        };
        unsigned count = runtime->forEachUnlinkedTransmitObject(collect);
        TEST_ASSERT_EQUAL_UINT32(unlinked.size(), count);
        const auto relayState = static_cast<uint16_t>(CommissionedSurfacePort::RelayState);
        const auto at = std::find(unlinked.begin(), unlinked.end(), relayState);
        TEST_ASSERT_TRUE(at != unlinked.end());
        TEST_ASSERT_FALSE(names[static_cast<size_t>(at - unlinked.begin())].empty());

        TEST_ASSERT_TRUE(runtime->applyCommissionedGroupAddress(CommissionedSurfacePort::RelayState,
                                                               GroupAddress(2, 1, 10)).isOk());
        unlinked.clear();
        names.clear();
        count = runtime->forEachUnlinkedTransmitObject(collect);
        TEST_ASSERT_EQUAL_UINT32(unlinked.size(), count);
        TEST_ASSERT_TRUE(std::find(unlinked.begin(), unlinked.end(), relayState) == unlinked.end());

        TEST_ASSERT_TRUE(runtime->reserveTransmitPolicy(CommissionedSurfacePort::RelayState).isOk());
        TEST_ASSERT_EQUAL_UINT32(0u,
            runtime->transmitPolicy<CommissionedSurfacePort::RelayState>().value().cyclicIntervalMs);
        application::GroupObjectTransmitPolicy policy{};
        policy.cyclicIntervalMs = 60000u;
        TEST_ASSERT_TRUE(runtime->setTransmitPolicy(CommissionedSurfacePort::RelayState, policy).isOk());
        TEST_ASSERT_EQUAL_UINT32(60000u,
            runtime->transmitPolicy<CommissionedSurfacePort::RelayState>().value().cyclicIntervalMs);
    }
    (void)std::filesystem::remove_all(objects::persistenceNamespaceDir(ns), ec);
}

// The factory reset a product offers on the device (a long press of the
// programming button): ETS's Master Reset 02h without the bus, then a
// restart. Unlike erasing the store, it keeps what a Master Reset keeps.
namespace {
class RestartRecordingPlatform : public platform::LinuxPlatform {
public:
    void restart() override { ++restarts; }
    int restarts{0};
};
} // namespace

void test_product_factory_reset_on_the_device(void)
{
    eraseFdskStore();
    {
        // Addressed and secured by ETS.
        platform::LinuxPlatform platform;
        bau::BusAccessUnit device(platform, makeNullBackend());
        TEST_ASSERT_TRUE(device.init(IndividualAddress(1, 1, 46), kFdskNamespace, 3).isOk());
        device.securityObject().setSecurityMode(objects::SecurityMode::Enabled);
        TEST_ASSERT_TRUE(device.writeProperty(
            InterfaceObjectType::security(), InterfaceObjectInstance(1),
            static_cast<application::PropertyID>(objects::SecurityProperty::ToolKey), 1,
            std::span<const uint8_t>(kDownloadedToolKey)).isOk());
        device.flushPendingPersistence();
        device.close();
    }
    {
        RestartRecordingPlatform platform;
        int factoryResets = 0;
        auto runtime = startFdskProduct(platform, &factoryResets);
        TEST_ASSERT_TRUE(runtime->toolKeyInForceIs(kDownloadedToolKey));
        TEST_ASSERT_TRUE(runtime->factoryReset().isOk());
        TEST_ASSERT_EQUAL_INT(1, factoryResets);  // the product's own state went too, before the restart
        TEST_ASSERT_EQUAL_INT(1, platform.restarts);
    }
    {
        // What the restart boots into: ex-factory, the FDSK back in force.
        platform::LinuxPlatform platform;
        auto runtime = startFdskProduct(platform);
        TEST_ASSERT_TRUE(runtime->toolKeyInForceIs(kFdsk));
        TEST_ASSERT_FALSE(runtime->isSecurityEnabled());
    }
    eraseFdskStore();
}

void test_product_commissioned_security_helpers_refuse_before_start(void)
{
    // They act on the started device. Before start() they used to return ok
    // having done nothing; the values a device starts with are
    // SecureCommissioningOptions.
    using runtime_type = CommissionedProductRuntime<decltype(kCommissionedSurfaceProduct)>;
    auto endpointBindings = endpoint::makeEndpointBindings(kCommissionedSurfaceProduct.endpointDefinition);
    runtime_type runtime(
        kCommissionedSurfaceProduct,
        std::move(endpointBindings),
        detail::ParameterCallbacks<typename runtime_type::parameters_type>{},
        {},
        CommissionedProductOptions{});

    const std::array<uint8_t, 16> kKey{};
    const auto notReady = static_cast<int>(util::ErrorCode::OperationNotReady);
    TEST_ASSERT_EQUAL_INT(notReady, static_cast<int>(runtime.applyEtsToolKey(kKey).error()));
    TEST_ASSERT_EQUAL_INT(notReady, static_cast<int>(runtime.installFactoryToolKey(kKey).error()));
    TEST_ASSERT_EQUAL_INT(notReady, static_cast<int>(runtime.enableSecurityMode().error()));
    TEST_ASSERT_EQUAL_INT(notReady, static_cast<int>(runtime.factoryReset().error()));
    TEST_ASSERT_EQUAL_INT(notReady,
                          static_cast<int>(runtime.applyEtsGroupKey(GroupAddress(1, 2, 3), kKey).error()));
}

// ──────────────────────────────────────────────────────────────────────────────
// IP managed transport path tests
// ──────────────────────────────────────────────────────────────────────────────

#if KNX_IP_TUNNELING
void test_product_commissioned_ip_tunneling_zero_host_returns_invalid_parameter(void)
{
    // IpTunnelingOptions with a zero host must be rejected before any network
    // activity — safe to run without an actual gateway.
    platform::LinuxPlatform platform;

    auto result = startCommissionedProduct(
        platform,
        kCommissionedSurfaceProduct,
        makeCommissionedBindings(kCommissionedSurfaceProduct),
        IpTunnelingOptions{
            .host = IpAddress(0),
        });

    TEST_ASSERT_TRUE(result.isError());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(util::ErrorCode::InvalidParameter),
                          static_cast<int>(result.error()));
}
#endif  // KNX_IP_TUNNELING

void test_product_commissioned_ip_routing_zero_multicast_returns_invalid_parameter(void)
{
    // IpRoutingOptions with a zero multicast group must be rejected before
    // any network activity.
    platform::LinuxPlatform platform;

    auto result = startCommissionedProduct(
        platform,
        kCommissionedSurfaceProduct,
        makeCommissionedBindings(kCommissionedSurfaceProduct),
        IpRoutingOptions{
            .multicastGroup = IpAddress(0),
        });

    TEST_ASSERT_TRUE(result.isError());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(util::ErrorCode::InvalidParameter),
                          static_cast<int>(result.error()));
}

#if KNX_IP_TUNNELING
void test_product_commissioned_ip_tunneling_managed_sets_functional_tier(void)
{
    // When IpTunnelingOptions passes validation (non-zero host), the runtime
    // starts with IpTunnelingManaged path and Functional support tier.
    // The BAU may fail to connect on the test host; that is acceptable —
    // this test only verifies the pre-connection validation and error path.
    platform::LinuxPlatform platform;

    // Use a non-routable address (TEST-NET-1, RFC 5737) so the socket open
    // attempt fails quickly without blocking or modifying live network state.
    const IpAddress kTestGateway = IpAddress::fromString("192.0.2.1");

    auto result = startCommissionedProduct(
        platform,
        kCommissionedSurfaceProduct,
        makeCommissionedBindings(kCommissionedSurfaceProduct),
        IpTunnelingOptions{
            .host = kTestGateway,
            .port = NetIpPort(3671),
        });

    // The result is either ok (if the platform socket layer succeeds without
    // blocking) or an error other than InvalidParameter (validation passed).
    if (result.isError()) {
        TEST_ASSERT_NOT_EQUAL(static_cast<int>(util::ErrorCode::InvalidParameter),
                              static_cast<int>(result.error()));
    } else {
        auto runtime = std::move(result.value());
        TEST_ASSERT_EQUAL_INT(
            static_cast<int>(CommissionedTransportPath::IpTunnelingManaged),
            static_cast<int>(runtime->transportPath()));
        TEST_ASSERT_EQUAL_INT(
            static_cast<int>(CommissionedSupportTier::Functional),
            static_cast<int>(runtime->supportTier()));
        TEST_ASSERT_FALSE(runtime->isProductGradePath());
    }
}
#endif  // KNX_IP_TUNNELING

void test_product_commissioned_ip_routing_managed_sets_functional_tier(void)
{
    // When IpRoutingOptions passes validation (non-zero multicast group), the
    // runtime starts with IpRoutingManaged path and Functional support tier.
    platform::LinuxPlatform platform;

    // Use a valid KNX multicast group.  The routing socket may fail to join
    // on the test host; that is acceptable.
    const IpAddress kKnxMulticast = IpAddress::fromString("224.0.23.12");

    auto result = startCommissionedProduct(
        platform,
        kCommissionedSurfaceProduct,
        makeCommissionedBindings(kCommissionedSurfaceProduct),
        IpRoutingOptions{
            .multicastGroup = kKnxMulticast,
            .port = NetIpPort(3671),
        });

    if (result.isError()) {
        TEST_ASSERT_NOT_EQUAL(static_cast<int>(util::ErrorCode::InvalidParameter),
                              static_cast<int>(result.error()));
    } else {
        auto runtime = std::move(result.value());
        TEST_ASSERT_EQUAL_INT(
            static_cast<int>(CommissionedTransportPath::IpRoutingManaged),
            static_cast<int>(runtime->transportPath()));
        TEST_ASSERT_EQUAL_INT(
            static_cast<int>(CommissionedSupportTier::Functional),
            static_cast<int>(runtime->supportTier()));
        TEST_ASSERT_FALSE(runtime->isProductGradePath());
    }
}

// KNXnet/IP Device Management end to end, over real UDP on the loopback: a
// client opens a connection (type 03h) on the routing socket, reads a property
// with M_PropRead.req and gets the M_PropRead.con back in a
// DEVICE_CONFIGURATION_REQUEST of the device (03/08/03 §2.3.2, §4.2.5).
void test_product_commissioned_ip_routing_serves_device_management(void)
{
    platform::LinuxPlatform platform;
    constexpr uint16_t kPort = 23671;

    auto result = startCommissionedProduct(
        platform,
        kCommissionedSurfaceProduct,
        makeCommissionedBindings(kCommissionedSurfaceProduct),
        IpRoutingOptions{
            .multicastGroup = IpAddress::fromString("224.0.23.12"),
            .port = NetIpPort(kPort),
        });
    if (result.isError()) {
        TEST_FAIL_MESSAGE("routing socket not available on this host");
    }
    auto runtime = std::move(result.value());

    auto client = platform.network()->createUdpSocket();
    TEST_ASSERT_NOT_NULL(client.get());
    TEST_ASSERT_TRUE(client->open(0).isOk());
    const IpAddress device = IpAddress::fromOctets(127, 0, 0, 1);
    const uint16_t clientPort = client->localPort();

    std::array<uint8_t, 600> buffer{};
    const auto await = [&](uint16_t service) -> std::vector<uint8_t> {
        for (int i = 0; i < 400; ++i) {
            runtime->loop();
            auto readable = client->waitReadable(5);
            if (readable.isOk() && readable.value()) {
                IpAddress from(0);
                uint16_t fromPort = 0;
                const int length = client->receive(buffer, from, fromPort);
                if (length >= 6 && static_cast<uint16_t>((buffer[2] << 8) | buffer[3]) == service) {
                    return {buffer.begin(), buffer.begin() + length};
                }
            }
        }
        return {};
    };
    const auto hpai = [&](std::vector<uint8_t>& out) {
        // Route Back: answer to where the datagram came from.
        out.insert(out.end(), {0x08, 0x01, 0, 0, 0, 0, 0, 0});
    };

    std::vector<uint8_t> connect{0x06, 0x10, 0x02, 0x05, 0x00, 0x18};
    hpai(connect);
    hpai(connect);
    connect.insert(connect.end(), {0x02, 0x03});
    TEST_ASSERT_EQUAL_INT(static_cast<int>(connect.size()), client->send(device, kPort, connect));
    const auto connected = await(0x0206);
    TEST_ASSERT_EQUAL_UINT32(18, connected.size());
    TEST_ASSERT_EQUAL_HEX8(0x00, connected[7]);
    TEST_ASSERT_EQUAL_HEX8(0x02, connected[16]);
    TEST_ASSERT_EQUAL_HEX8(0x03, connected[17]);
    const uint8_t channel = connected[6];

    // M_PropRead.req: Device Object, PID_OBJECT_TYPE, one element.
    const std::vector<uint8_t> read{0x06, 0x10, 0x03, 0x10, 0x00, 0x11, 0x04, channel, 0x00, 0x00,
                                    0xFC, 0x00, 0x00, 0x01, 0x01, 0x10, 0x01};
    TEST_ASSERT_EQUAL_INT(static_cast<int>(read.size()), client->send(device, kPort, read));
    const auto ack = await(0x0311);
    TEST_ASSERT_EQUAL_UINT32(10, ack.size());
    TEST_ASSERT_EQUAL_HEX8(0x00, ack[9]);

    const auto confirmation = await(0x0310);
    const std::vector<uint8_t> expected{0x04, channel, 0x00, 0x00, 0xFB, 0x00, 0x00, 0x01, 0x01, 0x10, 0x01, 0x00, 0x00};
    TEST_ASSERT_EQUAL_UINT32(6 + expected.size(), confirmation.size());
    TEST_ASSERT_EQUAL_MEMORY(expected.data(), confirmation.data() + 6, expected.size());

    const std::vector<uint8_t> confirmAck{0x06, 0x10, 0x03, 0x11, 0x00, 0x0A, 0x04, channel, 0x00, 0x00};
    TEST_ASSERT_EQUAL_INT(static_cast<int>(confirmAck.size()), client->send(device, kPort, confirmAck));

    std::vector<uint8_t> disconnect{0x06, 0x10, 0x02, 0x09, 0x00, 0x10, channel, 0x00};
    hpai(disconnect);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(disconnect.size()), client->send(device, kPort, disconnect));
    const auto disconnected = await(0x020A);
    TEST_ASSERT_EQUAL_UINT32(8, disconnected.size());
    TEST_ASSERT_EQUAL_HEX8(0x00, disconnected[7]);
}

#if KNX_SECURE_ENABLED && KNX_IP_TUNNELING
// Device Management over TCP in a KNXnet/IP Secure session (03/08/09 §2.2.3),
// end to end over the loopback: the session is opened with the FDSK as the
// Device Authentication Code and the management user's ex-factory (empty)
// password, a Device Management connection is opened inside it and a
// property read.
void test_product_commissioned_ip_routing_serves_device_management_in_a_secure_session(void)
{
    using netip::ip_secure::SecureSession;
    using netip::ip_secure::SecureSessionBootstrap;
    using netip::ip_secure::SecureWrapper;

    platform::LinuxPlatform platform;
    constexpr uint16_t kPort = 23672;
    const std::array<uint8_t, 16> fdsk{0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17,
                                       0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F};

    auto result = startCommissionedProduct(
        platform,
        kCommissionedSurfaceProduct,
        makeCommissionedBindings(kCommissionedSurfaceProduct),
        IpRoutingOptions{
            .multicastGroup = IpAddress::fromString("224.0.23.12"),
            .port = NetIpPort(kPort),
            .secure = SecureCommissioningOptions{.factoryToolKey = fdsk},
        });
    if (result.isError()) {
        TEST_FAIL_MESSAGE("routing socket not available on this host");
    }
    auto runtime = std::move(result.value());

    auto client = platform.network()->createTcpSocket();
    TEST_ASSERT_NOT_NULL(client.get());
    TEST_ASSERT_TRUE(client->connect(IpAddress::fromOctets(127, 0, 0, 1), kPort).isOk());

    std::vector<uint8_t> pending;
    const auto await = [&](uint16_t service) -> std::vector<uint8_t> {
        for (int i = 0; i < 400; ++i) {
            runtime->loop();
            while (client->available() > 0) {
                std::array<uint8_t, 256> chunk{};
                const int n = client->receive(chunk);
                if (n <= 0) break;
                pending.insert(pending.end(), chunk.begin(), chunk.begin() + n);
            }
            if (pending.size() >= 6) {
                const size_t total = static_cast<size_t>((pending[4] << 8) | pending[5]);
                if (pending.size() >= total) {
                    std::vector<uint8_t> frame(pending.begin(), pending.begin() + static_cast<std::ptrdiff_t>(total));
                    pending.erase(pending.begin(), pending.begin() + static_cast<std::ptrdiff_t>(total));
                    if (static_cast<uint16_t>((frame[2] << 8) | frame[3]) == service) {
                        return frame;
                    }
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return {};
    };

    knx::security::X25519::Scalar secret{};
    for (size_t i = 0; i < secret.size(); ++i) secret[i] = static_cast<uint8_t>(0x30 + i);
    SecureSession::PublicKey publicKey{};
    TEST_ASSERT_TRUE(SecureSessionBootstrap::deriveClientPublicKey(secret, publicKey).isOk());
    std::array<uint8_t, SecureSession::kSessionRequestFrameLen> request{};
    TEST_ASSERT_TRUE(SecureSession::encodeSessionRequest(publicKey, request).isOk());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(request.size()), client->send(request));
    const auto response = await(0x0952);
    TEST_ASSERT_EQUAL_UINT32(SecureSession::kSessionResponseFrameLen, response.size());

    // The FDSK authenticates the device; the empty password the client.
    const std::array<uint8_t, 6> clientSerial{0x00, 0xFA, 0x01, 0x02, 0x03, 0x04};
    const SecureSession::DeviceAuthenticationCode deviceCode = fdsk;
    std::array<uint8_t, 128> wrapped{};
    const auto authenticate = SecureSessionBootstrap::buildAuthenticateRequest(
        secret, {}, UserId(1), clientSerial, 0, publicKey, response, wrapped, &deviceCode);
    TEST_ASSERT_TRUE(authenticate.isOk());
    const auto session = authenticate.value().session;
    TEST_ASSERT_EQUAL_INT(static_cast<int>(authenticate.value().wrappedFrameLength),
                          client->send(std::span<const uint8_t>(wrapped.data(), authenticate.value().wrappedFrameLength)));
    std::array<uint8_t, 256> plain{};
    const auto status = SecureSessionBootstrap::decodeSessionStatus(session.wrapperKey, session.sessionId,
                                                                     await(0x0950), plain);
    TEST_ASSERT_TRUE(status.isOk());
    TEST_ASSERT_EQUAL_HEX8(0x00, status.value());  // STATUS_AUTHENTICATION_SUCCESS

    uint64_t sequence = 1;
    const auto sendWrapped = [&](const std::vector<uint8_t>& inner) {
        std::array<uint8_t, SecureWrapper::kSeqLen> seq{};
        knx::security::writeSecureU48BE(seq, sequence++);
        std::array<uint8_t, 256> out{};
        const auto length = SecureWrapper::wrap(session.wrapperKey, session.sessionId, seq, clientSerial,
                                                {0x00, 0x00}, {0x00, 0x00, 0xFF, 0x00}, inner, out);
        TEST_ASSERT_TRUE(length.isOk());
        TEST_ASSERT_EQUAL_INT(static_cast<int>(length.value()),
                              client->send(std::span<const uint8_t>(out.data(), length.value())));
    };
    const auto receiveWrapped = [&]() -> std::vector<uint8_t> {
        const auto frame = await(0x0950);
        const auto length = SecureWrapper::unwrapAndVerify(session.wrapperKey, session.sessionId, frame, plain);
        TEST_ASSERT_TRUE(length.isOk());
        return {plain.begin(), plain.begin() + static_cast<std::ptrdiff_t>(length.value())};
    };

    // CONNECT_REQUEST, Device Management, both HPAIs TCP route back.
    sendWrapped({0x06, 0x10, 0x02, 0x05, 0x00, 0x18, 0x08, 0x02, 0, 0, 0, 0, 0, 0,
                 0x08, 0x02, 0, 0, 0, 0, 0, 0, 0x02, 0x03});
    const auto connected = receiveWrapped();
    TEST_ASSERT_EQUAL_UINT32(18, connected.size());
    TEST_ASSERT_EQUAL_HEX16(0x0206, static_cast<uint16_t>((connected[2] << 8) | connected[3]));
    TEST_ASSERT_EQUAL_HEX8(0x00, connected[7]);
    TEST_ASSERT_EQUAL_HEX8(0x02, connected[9]);  // TCP HPAI
    const uint8_t channel = connected[6];

    // M_PropRead.req: Device Object, PID_OBJECT_TYPE. Over TCP no ACK
    // precedes the confirmation.
    sendWrapped({0x06, 0x10, 0x03, 0x10, 0x00, 0x11, 0x04, channel, 0x00, 0x00,
                 0xFC, 0x00, 0x00, 0x01, 0x01, 0x10, 0x01});
    const auto confirmation = receiveWrapped();
    const std::vector<uint8_t> expected{0x06, 0x10, 0x03, 0x10, 0x00, 0x13, 0x04, channel, 0x00, 0x00,
                                        0xFB, 0x00, 0x00, 0x01, 0x01, 0x10, 0x01, 0x00, 0x00};
    TEST_ASSERT_EQUAL_UINT32(expected.size(), confirmation.size());
    TEST_ASSERT_EQUAL_MEMORY(expected.data(), confirmation.data(), expected.size());

    // The management user may write PID_DEVICE_AUTHENTICATION_CODE.
    std::vector<uint8_t> write{0x06, 0x10, 0x03, 0x10, 0x00, 0x21, 0x04, channel, 0x01, 0x00,
                               0xF6, 0x00, 0x0B, 0x01, 0x5C, 0x10, 0x01};
    write.insert(write.end(), 16, 0x77);
    sendWrapped(write);
    const auto written = receiveWrapped();
    TEST_ASSERT_EQUAL_UINT32(17, written.size());
    TEST_ASSERT_EQUAL_HEX8(0xF5, written[10]);
    TEST_ASSERT_EQUAL_HEX8(0x10, written[15]);  // NoE 1: written

    client->close();
}
#endif

void test_product_commissioned_support_tier_values(void)
{
    // Verify tier classification for all transport path enum values.
    using TP = CommissionedTransportPath;
    using ST = CommissionedSupportTier;

    TEST_ASSERT_EQUAL_INT(static_cast<int>(ST::ProductGrade),
                          static_cast<int>(supportTierForTransportPath(TP::Tp1MediumBackend)));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ST::Functional),
                          static_cast<int>(supportTierForTransportPath(TP::IpTunnelingManaged)));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ST::Functional),
                          static_cast<int>(supportTierForTransportPath(TP::IpRoutingManaged)));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ST::AdvancedManual),
                          static_cast<int>(supportTierForTransportPath(TP::Tp1MacPhysical)));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ST::AdvancedManual),
                          static_cast<int>(supportTierForTransportPath(TP::IpTunneling)));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ST::AdvancedManual),
                          static_cast<int>(supportTierForTransportPath(TP::IpRouting)));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ST::AdvancedManual),
                          static_cast<int>(supportTierForTransportPath(TP::NotStarted)));
}

#if KNX_FEATURE_PRODUCT_INTERFACE_OBJECTS
namespace {

/// One property besides its type; which persistence slot it says is up to the test.
class Counter final : public objects::ProductInterfaceObject {
public:
    explicit Counter(uint8_t slot) : _slot(slot) {}
    uint16_t value{7};

    InterfaceObjectType objectType() const override { return InterfaceObjectType(50'002); }
    objects::KernelBinding kernelBinding() const override
    {
        return {kProperties.data(), kProperties.size(), {const_cast<Counter*>(this)}};
    }
    uint8_t persistenceSlot() const override { return _slot; }

private:
    static const std::array<objects::PropertyHandler, 2> kProperties;
    uint8_t _slot;
};

constexpr objects::ScalarPropertyData<Counter, uint16_t> kCounterValue{
    [](const Counter& c) { return util::Result<uint16_t>(c.value); },
    [](Counter& c, const uint16_t& v) { c.value = v; return util::Result<void>::ok(); }};

constexpr std::array<objects::PropertyHandler, 2> Counter::kProperties{
    objects::objectTypeProperty<50'002>(),
    objects::persistedProperty(objects::ScalarProperty<Counter, uint16_t>::make(
        static_cast<application::PropertyID>(201), application::PropertyDataType::UnsignedInt,
        objects::PropertyCapability::ReadWrite, &kCounterValue))};

}  // namespace

void test_product_commissioned_starts_with_its_own_interface_objects(void)
{
    platform::LinuxPlatform platform;
    Counter first(0);
    Counter second(1);
    second.value = 9;
    auto started = startCommissionedProduct(
        platform, kCommissionedSurfaceProduct,
        makeCommissionedBindings(kCommissionedSurfaceProduct).addInterfaceObject(first).addInterfaceObject(second),
        std::unique_ptr<physical::Tp1MediumBackend>(new physical::NullTp1MediumBackend()));
    TEST_ASSERT_TRUE(started.isOk());
}

void test_product_commissioned_start_fails_with_a_wrong_interface_object(void)
{
    platform::LinuxPlatform platform;
    const auto start = [&platform](auto&&... objects) {
        auto bindings = makeCommissionedBindings(kCommissionedSurfaceProduct);
        (bindings.addInterfaceObject(objects), ...);
        return startCommissionedProduct(
                   platform, kCommissionedSurfaceProduct, std::move(bindings),
                   std::unique_ptr<physical::Tp1MediumBackend>(new physical::NullTp1MediumBackend()))
            .error();
    };
    Counter first(3);
    Counter sameSlot(3);
    TEST_ASSERT_TRUE(start(first, sameSlot) == util::ErrorCode::InvalidParameter);

    // One more than there is room for, and more than that.
    std::vector<std::unique_ptr<Counter>> many;
    auto bindings = makeCommissionedBindings(kCommissionedSurfaceProduct);
    for (int i = 0; i < config::PRODUCT_INTERFACE_OBJECTS + 3; ++i) {
        many.push_back(std::make_unique<Counter>(static_cast<uint8_t>(i)));
        bindings.addInterfaceObject(*many.back());
    }
    const auto result = startCommissionedProduct(
        platform, kCommissionedSurfaceProduct, std::move(bindings),
        std::unique_ptr<physical::Tp1MediumBackend>(new physical::NullTp1MediumBackend()));
    TEST_ASSERT_TRUE(result.error() == util::ErrorCode::ResourceUnavailable);
}
#endif

int main(void)
{
    UNITY_BEGIN();
#if KNX_FEATURE_PRODUCT_INTERFACE_OBJECTS
    RUN_TEST(test_product_commissioned_starts_with_its_own_interface_objects);
    RUN_TEST(test_product_commissioned_start_fails_with_a_wrong_interface_object);
#endif
    RUN_TEST(test_product_commissioned_surface_uses_public_commissioning_apis_by_default);
    RUN_TEST(test_product_commissioned_surface_honors_storage_namespace_override);
    RUN_TEST(test_product_commissioned_surface_starts_via_tp1_mac_physical);
    RUN_TEST(test_product_commissioned_serial_number_comes_from_the_platform);
    RUN_TEST(test_product_commissioned_link_sends_a_raw_frame_to_the_medium);
    RUN_TEST(test_product_commissioned_starts_in_provided_storage);
    RUN_TEST(test_product_runtime_after_a_failed_start);
    RUN_TEST(test_product_commissioned_surface_forwards_owner_work_hint_and_notification);
    RUN_TEST(test_product_commissioned_export_includes_parameters);
    RUN_TEST(test_product_commissioned_security_off_by_default);
    RUN_TEST(test_product_commissioned_secure_options_wires_tool_key);
    RUN_TEST(test_product_commissioned_secure_options_enabled_no_key);
    RUN_TEST(test_product_commissioned_apply_ets_tool_key_post_start);
    RUN_TEST(test_product_commissioned_apply_ets_group_key_post_start);
    RUN_TEST(test_product_commissioned_secure_options_yield_to_the_stored_tool_key);
    RUN_TEST(test_product_fdsk_fresh_device_has_the_fdsk_and_mode_off);
    RUN_TEST(test_product_fdsk_yields_to_the_ets_download_across_restarts);
    RUN_TEST(test_product_fdsk_returns_after_a_factory_reset);
    RUN_TEST(test_product_reports_unlinked_objects_and_reserves_policies);
    RUN_TEST(test_product_factory_reset_on_the_device);
    RUN_TEST(test_product_commissioned_security_helpers_refuse_before_start);
    RUN_TEST(test_product_commissioned_support_tier_values);
#if KNX_IP_TUNNELING
    RUN_TEST(test_product_commissioned_ip_tunneling_zero_host_returns_invalid_parameter);
#endif
    RUN_TEST(test_product_commissioned_ip_routing_zero_multicast_returns_invalid_parameter);
#if KNX_IP_TUNNELING
    RUN_TEST(test_product_commissioned_ip_tunneling_managed_sets_functional_tier);
#endif
    RUN_TEST(test_product_commissioned_ip_routing_managed_sets_functional_tier);
    RUN_TEST(test_product_commissioned_ip_routing_serves_device_management);
#if KNX_SECURE_ENABLED && KNX_IP_TUNNELING
    RUN_TEST(test_product_commissioned_ip_routing_serves_device_management_in_a_secure_session);
#endif
    return UNITY_END();
}