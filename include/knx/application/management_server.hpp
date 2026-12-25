// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file management_server.hpp
 * @brief The device's management server: the point-to-point and broadcast
 *        management services of 03/03/07 and their responses.
 *
 * ApplicationLayer decodes a request, applies the communication-mode filter
 * and the Access Policy, and hands it here with a RequestContext saying how it
 * arrived. The server decodes the service's own fields, runs the service
 * object, and encodes the answer back through the ASendPipeline — on the
 * transport connection when the request came on one.
 */

#pragma once

#include "knx/types.hpp"
#include "knx/application/a_send_pipeline.hpp"
#include "knx/application/apci_services.hpp"
#include "knx/application/address_space.hpp"
#include "knx/application/authorization_service.hpp"
#include "knx/application/device_descriptor.hpp"
#include "knx/application/device_descriptor_service.hpp"
#include "knx/application/function_property_services.hpp"
#include "knx/application/memory_service.hpp"
#include "knx/application/network_parameter_service.hpp"
#include "knx/application/property_ext_services.hpp"
#include "knx/application/property_services.hpp"
#include "knx/application/restart_service.hpp"
#include "knx/config.hpp"
#include "knx/util/fixed_vector.hpp"
#include "knx/util/inplace_function.hpp"
#include "knx/util/result.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>

namespace knx {
namespace application {

/**
 * @brief Application layer frame structure
 */
struct ADataFrame {
    IndividualAddress source;      ///< Source individual address
    GroupAddress destination;      ///< Destination address (group or individual)
    APCIService service;            ///< APCI service code
    std::span<const uint8_t> data; ///< Service data, in the receive buffer: valid while the frame is handled
    AddressType destinationType;    ///< Destination address type
    /// Low 6 bits of the APCI. Most services leave them zero, but some encode a
    /// parameter there — A_Restart puts restart_type in bit 0 — and masking to
    /// the service group would otherwise discard it.
    uint8_t apciData{0};
    /// How the carrying frame was secured, taken from the transport frame.
    /// The Access Policies of 03/4/1 §6.2 are decided on this.
    RequestSecurity security{};
};

/**
 * @brief How the request being served arrived.
 *
 * Decides how its answers leave: a request that came on the transport
 * connection (T_Data_Connected) is answered on it; every other one —
 * including a connectionless T_Data_Individual received while a connection
 * is open — is answered connectionless. The security decides every Access
 * Policy question the services ask about it.
 */
struct RequestContext {
    IndividualAddress source{0};
    bool connected{false};
    RequestSecurity security{};

    PointToPointMode responseMode() const {
        return connected ? PointToPointMode::Connected : PointToPointMode::Connectionless;
    }
};

class ManagementServer {
public:
    using IndividualAddressUpdateCallback = util::InplaceFunction<void(const IndividualAddress&), ::knx::config::callbackBytes(32)>;

    /**
     * @brief Reads this device's AD converter (03/03/07 §3.5.2).
     *
     * @param channel  channel_nr from the request (6 bits).
     * @param readCount number of consecutive conversions to sum.
     * @return the summed value, or nullopt for "wrong channel number" / a
     *         summation the device cannot produce — which §3.5.2 says is
     *         answered with read_count = 0 rather than with silence.
     *
     * Left unset, every channel answers "not available". That is still an
     * answer: A_ADC_Read arrives on a transport connection, and a management
     * client that gets nothing sits in its timeout and then tears the
     * connection down.
     */
    using AdcReadProvider =
        util::InplaceFunction<std::optional<uint16_t>(uint8_t channel, uint8_t readCount), ::knx::config::callbackBytes(32)>;

    /**
     * @brief Device Resources some management services act on but this server
     *        does not own; the BAU, which holds the interface objects, fills
     *        them in.
     */
    struct Hooks {
        /// Performs Erase Codes 02h…07h of a Master Reset (see RestartService).
        /// The authorisation keys are this server's and are reset here first.
        RestartService::MasterResetCallback masterReset;
        /// PID_DEVICE_CONTROL bit 2, which makes A_Memory_Write confirmed.
        MemoryService::VerifyModeProvider verifyMode;
        /// The authorisation key table changed (A_Key_Write, or a Master
        /// Reset); the owner of persistent storage saves it.
        AuthorizationService::KeyTableChangedCallback authorizationKeysChanged;
    };

    explicit ManagementServer(ASendPipeline& send);

    // The service objects hold callbacks capturing `this`.
    ManagementServer(const ManagementServer&) = delete;
    ManagementServer& operator=(const ManagementServer&) = delete;
    ManagementServer(ManagementServer&&) = delete;
    ManagementServer& operator=(ManagementServer&&) = delete;

    /// (Re)creates the service objects and wires their responses. Settings
    /// made through the setters below survive it; the service objects' own
    /// configuration does not.
    void init();

    /// Sends what was deferred: the answer to NM_Read_SerialNumber_By_-
    /// ProgrammingMode, which waits a random 0..1 s (03/05/02 §2.17.1.4).
    /// @p nowMs is the stack's monotonic clock.
    void processBackgroundWork(uint32_t nowMs);

    /**
     * @brief Serve one request.
     *
     * @return false when @p frame is not a management service; the caller
     *         passes it on (to the group runtime) instead.
     */
    bool handle(const ADataFrame& frame, const RequestContext& context);

    /**
     * @brief Answer a request the Access Policies do not admit, without running it.
     *
     * 03/04/01 §6.2.2.1.3.3: where the policy is defined at data level "the
     * normal error handling for the service shall apply", so the client gets
     * the negative response of that service. Where it is defined at service
     * level (03/03/07 Table 11), or the service has no response, "there shall
     * be no negative confirmation" and nothing is sent.
     */
    void refuse(const ADataFrame& frame, const RequestContext& context);

    /// 03/03/07 §3.5.7: "A current access level shall be valid until the
    /// connection is released".
    void connectionClosed(const IndividualAddress& partner);

    void setProgrammingModeEnabled(bool enabled) { _programmingModeEnabled = enabled; }
    bool programmingModeEnabled() const { return _programmingModeEnabled; }
    void setServiceResponseSendOptions(const SendOptions& options) { _serviceResponseSendOptions = options; }
    void setIndividualAddressUpdateCallback(IndividualAddressUpdateCallback callback) {
        _individualAddressUpdateCallback = std::move(callback);
    }
    void setMemoryWriteAccessLevel(uint8_t level) { _memoryWriteAccessLevel = level; }
    void setAdcReadProvider(AdcReadProvider provider) { _adcReadProvider = std::move(provider); }
    void setHooks(Hooks hooks);

    /**
     * @brief A Master Reset asked for on the device itself, not over the bus
     *        (a factory reset button, say).
     *
     * Does what an A_Restart Master Reset with @p eraseCode does, except the
     * restart: the caller restarts afterwards. Physical access stands in for
     * the highest access level, so Erase Codes 02h and 07h reset every
     * authorisation key (03/05/02 §3.7.1.2.3.2.3 resets from the requester's
     * level up). No authorisation check and no response.
     */
    util::Result<void> localMasterReset(EraseCode eraseCode);

    /// Whether the Tool, secured with the Tool Key (A+C), may make this
    /// property access: the Access Policies that admit nobody still refuse.
    bool permitsToolPropertyAccess(uint16_t objectType, uint16_t propertyId, bool write) const
    {
        return isPropertyAccessPermitted(objectType, propertyId, write, RequestSecurity{true, true, true});
    }

    using SecurityModeProvider = util::InplaceFunction<bool(), ::knx::config::callbackBytes(32)>;

    /// The PID_SECURITY_MODE source of the Access Policies; off without one.
    void setSecurityModeProvider(SecurityModeProvider provider) { _securityModeProvider = std::move(provider); }
    bool securityModeEnabled() const { return _securityModeProvider && _securityModeProvider(); }

    using AccessFailureCallback = util::InplaceFunction<void(const IndividualAddress& source), ::knx::config::callbackBytes(32)>;

    /// Told once per request the Access Policies refused, for the Security
    /// Failures Log (03/04/01 §6.3).
    void setAccessFailureCallback(AccessFailureCallback callback) { _accessFailureCallback = std::move(callback); }

#if KNX_SECURE_ENABLED
    /// Broadcast PID_SECURITY_REPORT with DMP_InterfaceObjectInfoReport_RCl.
    util::Result<void> sendSecurityReport(uint8_t report);
#endif

    /**
     * Whether a plain request from a partner that has not authorised may make
     * this property access: the Access Policy for an unsecured request, and
     * the level such a partner has (03/03/07 §3.5.7: level 0 while no key is
     * set, the free level after) against the property's @p requiredLevel.
     */
    bool permitsAnonymousPropertyAccess(uint16_t objectType, uint16_t propertyId, bool write,
                                        uint8_t requiredLevel) const;

    /// Where the property services find the interface objects. @p backend
    /// outlives this, or is replaced by nullptr.
    void setPropertyBackend(PropertyBackend* backend) { _propertyGateway.setBackend(backend); }
#if KNX_FEATURE_FUNCTION_PROPERTIES
    /// Answers A_FunctionProperty* and A_FunctionPropertyExt*: ETS uses them to
    /// switch KNX Data Secure on.
    void setFunctionPropertyHandler(FunctionPropertyHandler handler)
    {
        _propertyGateway.setFunctionPropertyHandler(std::move(handler));
    }
#endif
    /**
     * @brief Map @p storage at @p region for A_Memory_* and A_MemoryExtended_*
     * @return ok; NotInitialized before init(); InvalidParameter when @p storage
     *         is shorter than the region; ResourceUnavailable when
     *         KNX_MEMORY_REGIONS regions are mapped; OperationFailed when it
     *         overlaps a region already mapped. A region that was not mapped is
     *         answered like any unmapped address.
     */
    util::Result<void> registerMemoryRegion(const MemoryRegion& region, std::span<uint8_t> storage,
                                            MemoryWriteGuard writeGuard = {});

    DeviceDescriptorService& deviceDescriptorService() { return _services->deviceDescriptor; }
    PropertyServices& propertyServices() { return _services->property; }
#if KNX_FEATURE_PROPERTY_EXT
    PropertyExtServices& propertyExtServices() { return _services->propertyExt; }
#endif
    MemoryService& memoryService() { return _services->memory; }
    AuthorizationService& authorizationService() { return _services->authorization; }
    RestartService& restartService() { return _services->restart; }
    NetworkParameterService& networkParameterService() { return _services->networkParameter; }
    AddressSpace& addressSpace() { return _services->addressSpace; }

private:
    void wireServiceCallbacks();
    void wireAccessPolicy();
    /// Runs the handler for @p frame's service; false when there is none.
    bool dispatch(const ADataFrame& frame);
    /// The answer of refuse(), on the request's own path.
    void sendRefusal(const ADataFrame& frame);

    /// The request being served, while handle() runs; nullptr otherwise. The
    /// service objects report their answers through callbacks that carry only
    /// the destination, so this is how those answers learn how to leave.
    const RequestContext* _activeRequest{nullptr};
    PointToPointMode responseMode() const;
    RequestSecurity requestSecurity() const;
    SecurityModeProvider _securityModeProvider{};
    AccessFailureCallback _accessFailureCallback{};
    /// Set by the policy while a request is served; see handle().
    bool _accessRefused{false};
    void reportAccessFailure(const IndividualAddress& source);

    /// A management server response, sent with the service response options
    /// on the active request's path. A failed send is logged: nothing retries it.
    util::Result<void> sendResponse(IndividualAddress destination, APCIService service,
                                    std::span<const uint8_t> data);
    void sendServiceResponse(IndividualAddress destination, APCIService service, std::span<const uint8_t> data);
    util::Result<void> sendBroadcast(APCIService service, std::span<const uint8_t> data);
    void broadcastServiceResponse(APCIService service, std::span<const uint8_t> data);

    /// Access Policy gate for the properties of one interface object, used by
    /// the four property services once they have resolved what is addressed.
    bool isPropertyAccessPermitted(uint16_t objectType, uint16_t propertyId, bool write,
                                   const RequestSecurity& security) const;

    void changeOwnAddress(const IndividualAddress& newAddress);

    void handleDeviceDescriptorRead(const ADataFrame& frame);
    void handlePropertyValueRead(const ADataFrame& frame);
    void handlePropertyValueWrite(const ADataFrame& frame);
    void handlePropertyDescriptionRead(const ADataFrame& frame);
#if KNX_FEATURE_FUNCTION_PROPERTIES
    void handleFunctionProperty(const ADataFrame& frame);
#endif
    void handleIndividualAddressSerialNumberRead(const ADataFrame& frame);
    void handleIndividualAddressSerialNumberWrite(const ADataFrame& frame);
    void handleDomainAddressSerialNumberRead(const ADataFrame& frame);
    void handleDomainAddressSerialNumberWrite(const ADataFrame& frame);
#if KNX_FEATURE_NETWORK_PARAMETER
    void handleNetworkParameterRead(const ADataFrame& frame);
    void handleNetworkParameterWrite(const ADataFrame& frame);
#endif
    void handleMemoryRead(const ADataFrame& frame);
    void handleMemoryWrite(const ADataFrame& frame);
#if KNX_FEATURE_MEMORY_EXT
    void handleMemoryExtendedRead(const ADataFrame& frame);
    void handleMemoryExtendedWrite(const ADataFrame& frame);
#endif
#if KNX_FEATURE_PROPERTY_EXT
    void handlePropertyExtValueRead(const ADataFrame& frame);
    void handlePropertyExtValueWrite(const ADataFrame& frame, bool confirmed);
    void handlePropertyExtDescriptionRead(const ADataFrame& frame);
#endif
#if KNX_FEATURE_PROPERTY_EXT && KNX_FEATURE_FUNCTION_PROPERTIES
    void handleFunctionPropertyExt(const ADataFrame& frame, FunctionPropertyInvocation invocation);
#endif
    void handleAuthorizeRequest(const ADataFrame& frame);
    void handleKeyWrite(const ADataFrame& frame);
    void handleRestart(const ADataFrame& frame);
    void handleAdcRead(const ADataFrame& frame);
    void handleIndividualAddressRead(const ADataFrame& frame);
    void handleSystemNetworkParameterRead(const ADataFrame& frame);
    void handleIndividualAddressWrite(const ADataFrame& frame);

    ASendPipeline& _send;

    /// Shared by the property services below, which hold a reference to it.
    PropertyGateway _propertyGateway;

    /// The service objects and what they answer from: one block inside the
    /// server, built by init() (a second init() starts them afresh).
    struct Services {
        explicit Services(PropertyGateway& gateway)
            : property(gateway)
#if KNX_FEATURE_PROPERTY_EXT
            , propertyExt(gateway)
#endif
#if KNX_FEATURE_FUNCTION_PROPERTIES
            , functionProperty(gateway)
#endif
        {
        }
        // The services hold references to one another.
        Services(const Services&) = delete;
        Services& operator=(const Services&) = delete;

        DeviceDescriptor descriptor{DeviceDescriptor::createDefault()};
        /// The memory-mapped regions and the RAM behind each (registerMemoryRegion()).
        AddressSpace addressSpace{};
        DeviceDescriptorService deviceDescriptor{descriptor};
        PropertyServices property;
#if KNX_FEATURE_PROPERTY_EXT
        PropertyExtServices propertyExt;
#endif
        MemoryService memory{addressSpace};
        AuthorizationService authorization{};
        RestartService restart{};
#if KNX_FEATURE_FUNCTION_PROPERTIES
        FunctionPropertyServices functionProperty;
#endif
        /// In every build, KNX_ENABLE_NETWORK_PARAMETER or not: it also answers
        /// the serial-number services, which commission a device without its
        /// programming button. Only its A_NetworkParameter_* part follows the option.
        NetworkParameterService networkParameter{};
    };
    std::optional<Services> _services{};

    /// The current access level of whoever requested the pending Master
    /// Reset, taken when it was requested: 03/05/02 §3.7.1.2.3.2.3 resets the
    /// authorisation keys from that level up.
    AccessLevel _masterResetRequesterLevel{AuthorizationService::kMinimumAccessLevel};
    /// The owner's part of a Master Reset (Hooks::masterReset).
    RestartService::MasterResetCallback _masterResetHook{};
    /// The authorisation keys, then the owner's part, for a requester at @p level.
    util::Result<void> applyMasterReset(EraseCode eraseCode, AccessLevel requesterLevel);

    IndividualAddressUpdateCallback _individualAddressUpdateCallback{};
    AdcReadProvider _adcReadProvider{};
    uint8_t _memoryWriteAccessLevel{2};
    bool _programmingModeEnabled{false};
    SendOptions _serviceResponseSendOptions{};

    /// The programming-mode serial number scan answered after a random wait.
    struct DeferredSerialNumberResponse {
        bool pending{false};
        bool scheduled{false};
        uint32_t dueMs{0};
        uint16_t delayMs{0};
        std::array<uint8_t, 4> parameterType{};
    };
    DeferredSerialNumberResponse _deferredSerialNumberResponse{};
    uint32_t _randomState{0};
    uint16_t nextResponseDelayMs();
    void sendSerialNumberResponse(std::span<const uint8_t> parameterType);
};

} // namespace application
} // namespace knx
