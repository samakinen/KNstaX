// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file stack_port.hpp
 * @brief The lower stack as the BAU sees it: one concrete class.
 *
 * BusAccessStackPort owns the medium (physical + data link), the network,
 * transport and application layers above it, the Data Secure application
 * layer when the build has one, and — for a coupler — the second medium and
 * the routing engine between the two. The BAU reaches the lower stack only
 * through this class.
 *
 * There is one implementation and no test double, so it is a plain final
 * class rather than an interface. The layers are its members, so that a device
 * is one object. Only a coupler's second medium and routing engine are
 * allocated: another device in the same build should not carry them.
 *
 * Normally reached through bau.hpp.
 */

#pragma once

#include "knx/application/application_layer.hpp"
#include "knx/bau/bau_types.hpp"
#include "knx/config.hpp"
#include "knx/datalink/tp1_data_link_layer.hpp"
#include "knx/network/network_layer.hpp"
#include "knx/objects/address_table_object.hpp"
#if KNX_SECURE_ENABLED
#include "knx/objects/security_interface_object.hpp"
#include "knx/security/secure_application_layer.hpp"
#endif
#if KNX_FEATURE_NETIP
#include "knx/physical/ip_routing_physical.hpp"
#endif
#if KNX_IP_TUNNELING
#include "knx/physical/ip_tunneling_physical.hpp"
#endif
#if KNX_SECURE_IP_TUNNELING
#include "knx/physical/ip_secure_tunneling_physical.hpp"
#endif
#if KNX_FEATURE_TP1
#include "knx/physical/tp1_mac_physical.hpp"
#include "knx/physical/tp1_medium_backend.hpp"
#endif
#include "knx/platform/platform.hpp"
#include "knx/transport/transport_layer.hpp"
#include "knx/util/fixed_vector.hpp"
#include "knx/util/shared_group_address_list.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>

namespace knx {

namespace testing {
class MockTp1Physical;
}

#if KNX_FEATURE_COUPLER
namespace network {
class TwoPortCoupler;
}
#endif

namespace bau {

/**
 * @brief What a device runs on: one physical layer, or a coupler's two.
 *
 * Made by the functions below and handed to the device, which builds its
 * lower stack on it. False when it holds nothing.
 */
class BusMedium final {
public:
    BusMedium();
    ~BusMedium();
    BusMedium(BusMedium&&) noexcept;
    BusMedium& operator=(BusMedium&&) noexcept;

    explicit operator bool() const;

#if KNX_FEATURE_TP1
    /// One of: a bus driver, a bus driver that stays the caller's, or a MAC
    /// layer the caller made. For the first two the device has the MAC layer.
    std::unique_ptr<physical::Tp1MediumBackend> tp1Backend;
    physical::Tp1MediumBackend* tp1LentBackend{nullptr};
    std::unique_ptr<physical::Tp1MacPhysical> tp1;
#endif
#if KNX_IP_TUNNELING
    std::unique_ptr<physical::IpTunnelingPhysical> ipTunneling;
#endif
#if KNX_SECURE_IP_TUNNELING
    std::unique_ptr<physical::IpSecureTunnelingPhysical> ipSecureTunneling;
#endif
#if KNX_FEATURE_NETIP
    std::unique_ptr<physical::IpRoutingPhysical> ipRouting;
#endif
#if KNX_ENABLE_TEST_HOOKS
    std::unique_ptr<testing::MockTp1Physical> mock;
#endif
#if KNX_FEATURE_COUPLER
    /// A coupler's downstream side; null for every other device.
    std::unique_ptr<BusMedium> secondary;
#endif
};

#if KNX_FEATURE_TP1
// TP1 entry points. Gated for the mirror of the reason the IP ones are: an
// IP-only firmware compiles no TP1 physical, so declaring these would leave
// this header promising symbols the library does not contain.
BusMedium createTp1StackPort(platform::Platform& platform,
                             std::unique_ptr<physical::Tp1MacPhysical> physicalLayer);

#if KNX_FEATURE_COUPLER
/**
 * @brief The two media of a KNX coupler.
 *
 * The device's own stack runs on @p primaryPhysical exactly as it does for an
 * end device — same application layer, same interface objects, same ETS
 * commissioning. On top of that, frames are routed between the two ports
 * according to 03/03/03 §2.4.2.4.
 *
 * @param primaryPhysical   the upstream side (main line, or backbone for a
 *                          backbone coupler)
 * @param secondaryPhysical the downstream subnetwork
 *
 * The coupler role is derived from the individual address ETS assigns, so an
 * uncommissioned coupler behaves as a repeater until it has one. Reach the
 * filter table and routing policy through `BusAccessStackPort::coupler()`
 * (knx/bau/stack_port.hpp).
 */
BusMedium createTp1CouplerStackPort(
    platform::Platform& platform,
    std::unique_ptr<physical::Tp1MacPhysical> primaryPhysical,
    std::unique_ptr<physical::Tp1MacPhysical> secondaryPhysical);
#endif  // KNX_FEATURE_COUPLER
#endif  // KNX_FEATURE_TP1

#if KNX_FEATURE_NETIP
// KNXnet/IP entry points.  Gated so a TP1-only firmware neither compiles nor
// links the IP stack: without this the tunnelling client, routing endpoint and
// their codecs stay reachable from here and the linker cannot drop them.
// The tunnelling (client-role) overloads exist only with KNX_IP_TUNNELING.
#if KNX_IP_TUNNELING
BusMedium createTp1StackPort(platform::Platform& platform,
                             std::unique_ptr<physical::IpTunnelingPhysical> physicalLayer);
#endif

#if KNX_SECURE_IP_TUNNELING
BusMedium createTp1StackPort(platform::Platform& platform,
                             std::unique_ptr<physical::IpSecureTunnelingPhysical> physicalLayer);
#endif

BusMedium createTp1StackPort(platform::Platform& platform,
                             std::unique_ptr<physical::IpRoutingPhysical> physicalLayer);
#endif  // KNX_FEATURE_NETIP

#if KNX_FEATURE_TP1
BusMedium createTp1StackPort(platform::Platform& platform,
                             std::unique_ptr<physical::Tp1MediumBackend> mediumBackend);
/// The same on a bus driver that stays the caller's and must outlive the device.
BusMedium createTp1StackPort(platform::Platform& platform, physical::Tp1MediumBackend& mediumBackend);
#endif

namespace detail {
BusMedium createTp1MockTestStackPort(
    platform::Platform& platform,
    std::unique_ptr<testing::MockTp1Physical> physicalLayer);
}

class BusAccessStackPort final {
public:
    using TransmissionProgressState = ::knx::bau::TransmissionProgressState;
    using TransmissionOptions = ::knx::bau::TransmissionOptions;
    using TransmissionOutcome = ::knx::bau::TransmissionOutcome;
    using MessageKind = ::knx::bau::MessageKind;
    using WorkAvailableCallback = ::knx::bau::WorkAvailableCallback;
    /// Fires for every inbound group telegram, so it is stored inline: a
    /// std::function here put a heap-allocated indirect call on the busiest
    /// path in the stack.
    using InboundCallback = util::InplaceFunction<void(const IndividualAddress&,
                                                       const GroupAddress&,
                                                       MessageKind,
                                                       std::span<const uint8_t>,
                                                       AddressType), ::knx::config::callbackBytes(32)>;

    /// @p medium comes from one of the create*StackPort functions and must not
    /// be empty.
    BusAccessStackPort(platform::Platform& platform, BusMedium medium);
    ~BusAccessStackPort();

    // The secure transforms installed on the transport capture `this`.
    BusAccessStackPort(const BusAccessStackPort&) = delete;
    BusAccessStackPort& operator=(const BusAccessStackPort&) = delete;
    BusAccessStackPort(BusAccessStackPort&&) = delete;
    BusAccessStackPort& operator=(BusAccessStackPort&&) = delete;

    util::Result<void> init(const IndividualAddress& ownAddress);
    void close();
    void executePendingRestart();
    /// Install what actually performs A_Restart. Without it the restart service
    /// refuses every request and the device answers a master reset with an
    /// error code instead of restarting.
    void setRestartHandler(application::RestartService::RestartCallback handler);
    /// Install the device-side Resources behind Master Reset erase codes and
    /// Verify Mode (see ApplicationLayer::ManagementServerHooks).
    void setManagementServerHooks(application::ApplicationLayer::ManagementServerHooks hooks);
    /// A Master Reset asked for on the device (ManagementServer::localMasterReset).
    util::Result<void> localMasterReset(application::EraseCode eraseCode);
    /// Whether an anonymous, unsecured management client may use @p service
    /// on this property (Security Mode, Access Policy, A_Authorize level);
    /// see ManagementServer::permitsAnonymousPropertyAccess().
    /// Whether the Tool (secured with the Tool Key, A+C) may make this
    /// property access: what the management user of a KNXnet/IP Secure
    /// session gets.
    bool permitsToolManagement(uint16_t objectType, uint16_t propertyId, bool write);
    bool permitsAnonymousManagement(application::APCIService service, uint16_t objectType, uint16_t propertyId,
                                    bool write, uint8_t requiredLevel);
    void processBackgroundWork();
    util::Result<void> sendDataLinkFrame(const datalink::LDataFrame& frame);
    void setDataLinkPromiscuousMode(datalink::PromiscuousMode mode);
    /// Make the device's group address table the list the data link layers
    /// filter and acknowledge on: they read its storage instead of keeping a
    /// copy (one copy of the list, not four). The table must outlive the stack
    /// port and stay where it is; the BAU does both. Without a table the stack
    /// port is on its own and addGroupAddress() keeps the list in the layers.
    void attachAddressTable(const objects::AddressTableObject& table);
    /// Say that the address table changed: the data link layers take its
    /// entries as they are now (and the physical layer's acknowledge list is
    /// rebuilt from them). The publication point of the list; see
    /// Tp1DataLinkLayer::setGroupAddressView. Cheap when nothing changed.
    void publishGroupAddresses();
    /// Subscribe to @p address. With an address table attached the address must
    /// be in it (InvalidAddress otherwise) and this publishes the table.
    util::Result<void> addGroupAddress(const GroupAddress& address);
    util::Result<void> setOwnAddress(const IndividualAddress& ownAddress);
    /// The hop count of the frames this device sends (PID_ROUTING_COUNT).
    void setRoutingCount(uint8_t count);
    void setIndividualAddressUpdateCallback(application::ApplicationLayer::IndividualAddressUpdateCallback callback);
#if KNX_SECURE_ENABLED
    void configureDataSecure(objects::SecurityInterfaceObject& securityObject);
    /// Broadcast PID_SECURITY_REPORT, in plain whatever was served last.
    util::Result<void> sendSecurityReport(uint8_t report);
#endif
#if KNX_FEATURE_FUNCTION_PROPERTIES
    /// Install the handler for the function property services, classic and
    /// extended.
    void setFunctionPropertyHandler(application::FunctionPropertyHandler handler);
#endif
    /// Publish this device's 6-octet KNX serial number so it can be addressed
    /// by A_IndividualAddressSerialNumber_Read/_Write without programming mode.
    void setCommissioningSerialNumber(const application::KnxSerialNumber& serialNumber);
    /// The device's Domain Address in its medium's encoding; see
    /// application::NetworkParameterService::setDomainAddress.
    void setDomainAddress(std::span<const uint8_t> domainAddress);
    /// Adopt the authorisation key table restored from storage (03/03/07
    /// §3.5.8).
    void setAuthorizationKeys(const application::AuthorizationService::KeyTable& keys);
    void setDomainAddressWriteCallback(application::DomainAddressWriteCallback callback);
    /**
     * Declare which medium this device is on.
     *
     * It reaches the Device Descriptor Type 0 that ETS reads before it will
     * download anything: the mask version's high nibble is the medium
     * (03/05/01 Table 7), so a System B device is 07B0h on TP1 and 57B0h on
     * KNX IP. Defaulting to TP1 is right for most builds and wrong in a way
     * that fails commissioning for the rest, since ETS compares the descriptor
     * against the catalogue entry it is downloading.
     */
    void setDeviceMedium(MediumType medium);
    void setInboundCallback(InboundCallback callback);
    /// Where the property services find the interface objects; nullptr to detach.
    void setPropertyBackend(application::PropertyBackend* backend);
    /// Register a memory-mapped region backed by caller-owned storage (used by
    /// the ETS SystemB download: table segments transferred via A_Memory_Write).
    util::Result<void> registerMemoryRegion(const application::MemoryRegion& region,
                                            std::span<uint8_t> storage,
                                            application::MemoryWriteGuard writeGuard = {});
    void setWorkAvailableCallback(WorkAvailableCallback callback);
    /// Be told when the primary medium loses bus power (TP1 only; see
    /// physical::Tp1MacPhysical::setBusPowerLostListener). The BAU's.
    void setBusPowerLostListener(void (*listener)(void* context), void* context);
    /// Be told that a received frame waits for processBackgroundWork(). Set
    /// before init(). Runs on a receive task: only wake the owner.
    void setReceiveReadyListener(void (*listener)(void* context), void* context);
    /// Received frames waiting for processBackgroundWork().
    size_t receivedFramesWaiting() const;
    // Without options: the default priority and the compact form.
    util::Result<void> sendGroupValueWrite(const GroupAddress& address, std::span<const uint8_t> data,
                                           const GroupSendOptions& options = {});
    util::Result<void> beginSendGroupValueWrite(const GroupAddress& address, std::span<const uint8_t> data,
                                                const GroupSendOptions& options = {});
    util::Result<void> sendGroupValueRead(const GroupAddress& address, const GroupSendOptions& options = {});
    util::Result<void> beginSendGroupValueRead(const GroupAddress& address);
    util::Result<TransmissionProgressState> pollTransmissionProgress();
    bool transmissionInProgress() const;
    void setDefaultTransmissionOptions(const TransmissionOptions& options);
    const TransmissionOptions& defaultTransmissionOptions() const { return _defaultTransmissionOptions; }
    bool popTransmissionOutcome(TransmissionOutcome& outcome);
    size_t queuedTransmissionOutcomeCount() const;
    util::Result<void> sendGroupValueResponse(const GroupAddress& address, std::span<const uint8_t> data,
                                              const GroupSendOptions& options = {});
    util::Result<void> beginSendGroupValueResponse(const GroupAddress& address, std::span<const uint8_t> data,
                                                   const GroupSendOptions& options = {});
    void setProgrammingModeEnabled(bool enabled);
    bool programmingModeEnabled() const;

#if KNX_FEATURE_COUPLER
    /**
     * @brief The coupler, when this stack port was built as one.
     *
     * Returns nullptr for an ordinary single-port device, and for a coupler
     * before init() (its role depends on the individual address). Use it to
     * reach the filter table and the routing policy — see
     * `network::TwoPortCoupler`.
     */
    network::TwoPortCoupler* coupler() { return _coupler.get(); }
#endif

    /**
     * @brief Re-issue the multicast membership of an IP routing port.
     *
     * OperationNotSupported for every port that is not KNXnet/IP Routing,
     * which is the honest answer for a TP1 device rather than a silent
     * success. See `physical::IpRoutingPhysical::refreshMulticastMembership()`
     * for why a host has to ask for this at all.
     */
    util::Result<void> refreshMulticastMembership();

    /**
     * @brief Counters for the port, for telling silence apart from loss.
     *
     * A device that has stopped answering has three possible stories, and a
     * capture taken on the network can only distinguish the first two:
     * the telegram never reached the device, it reached the device and was
     * filtered or dropped, or it was handled and the answer went missing on
     * the way back. These counters separate the middle one from the first.
     *
     * Zero-filled on a port that does not keep the counter concerned.
     */
    LinkDiagnostics linkDiagnostics() const;

private:
    util::Result<void> initApplicationStack(datalink::Tp1DataLinkLayer& dataLink,
                                            const IndividualAddress& ownAddress);
#if KNX_FEATURE_COUPLER
    util::Result<void> initCoupler(const IndividualAddress& ownAddress,
                                   datalink::Tp1DataLinkLayer& primaryDataLink);
#endif
    void installInboundCallback();
#if KNX_SECURE_ENABLED
    void configureSecurity();
#endif
    /// The attached address table's entries (empty without one) and whether they are sorted.
    std::span<const GroupAddress> groupAddressView() const;
    bool groupAddressViewSorted() const;
    util::SharedGroupAddressView groupAddressSharedView() const;

    /// One physical layer and the data link layer over it.
    class Medium final {
    public:
        Medium(platform::Platform& platform, BusMedium physical);

        util::Result<void> init(const IndividualAddress& ownAddress,
                                std::span<const GroupAddress> groupAddresses,
                                bool sorted,
                                const util::SharedGroupAddressView& shared);
        void close();

        /// The group addresses to filter on, as the layer reads them (see
        /// Tp1DataLinkLayer::setGroupAddressView). No-op before init().
        void setGroupAddressView(std::span<const GroupAddress> groupAddresses, bool sorted,
                                 const util::SharedGroupAddressView& shared);
        util::Result<void> addGroupAddress(const GroupAddress& address);

        /// A TP1 medium reports a debounced loss of bus power; the others have
        /// no bus power to lose, and ignore it.
        void setBusPowerLostListener(void (*listener)(void*), void* context);
        void setReceiveReadyListener(void (*listener)(void*), void* context);
        bool receiveReady() const { return _dataLink && _dataLink->receiveReady(); }

        util::Result<void> sendDataLinkFrame(const datalink::LDataFrame& frame);
        void processBackgroundWork();
        void setDataLinkPromiscuousMode(datalink::PromiscuousMode mode);

#if KNX_FEATURE_COUPLER
        /// The other side of a coupler, if the medium came with one.
        std::unique_ptr<BusMedium> takeSecondary() { return std::move(_physical.secondary); }
#endif

        /// Null before init().
        datalink::Tp1DataLinkLayer* dataLinkLayer() { return _dataLink ? &*_dataLink : nullptr; }
        const datalink::Tp1DataLinkLayer* dataLinkLayer() const { return _dataLink ? &*_dataLink : nullptr; }

#if KNX_FEATURE_NETIP
        /// The routing physical, when this medium was built from one. Null for
        /// every other medium, which is how the caller tells them apart.
        physical::IpRoutingPhysical* ipRoutingPhysical() const { return _physical.ipRouting.get(); }
#endif

    private:
        platform::Platform& _platform;
        BusMedium _physical;
#if KNX_FEATURE_TP1
        std::optional<physical::Tp1MacPhysical> _tp1Mac;
        physical::Tp1MacPhysical* _tp1{nullptr};  ///< _tp1Mac or the caller's
#endif
        std::optional<datalink::Tp1DataLinkLayer> _dataLink;
        std::optional<datalink::PromiscuousMode> _promiscuousMode;
        void (*_receiveReadyListener)(void*){nullptr};
        void* _receiveReadyContext{nullptr};
    };

    platform::Platform& _platform;

    // Declaration order is destruction order in reverse: the application
    // stack goes first, then the coupler, then the media it sits on.
    Medium _medium;
#if KNX_FEATURE_COUPLER
    /// Present only for a coupler: the sub-line the coupler routes to.
    std::unique_ptr<Medium> _secondaryMedium;
    std::unique_ptr<network::TwoPortCoupler> _coupler;
#endif

    std::optional<network::NetworkLayer> _network;
    std::optional<transport::TransportLayer> _transport;
    std::optional<application::ApplicationLayer> _application;
#if KNX_SECURE_ENABLED
    std::optional<security::SecureApplicationLayer> _secureAl;
    objects::SecurityInterfaceObject* _securityObject{nullptr};
    IndividualAddress _ownAddress{};
    application::KnxSerialNumber _serialNumber{};
#endif

    bool _initialized{false};
    bool _programmingModeEnabled{false};
    const objects::AddressTableObject* _addressTable{nullptr};
    InboundCallback _inboundCallback;
    WorkAvailableCallback _workAvailableCallback;
    TransmissionOptions _defaultTransmissionOptions{};
};

} // namespace bau
} // namespace knx
