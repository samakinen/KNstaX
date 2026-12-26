// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file interface_object_manager.hpp
 * @brief Central interface object manager
 * 
 * Manages all interface objects in the device and provides property dispatch.
 */

#pragma once

#include "knx/objects/device_object.hpp"
#include "knx/objects/address_table_object.hpp"
#include "knx/objects/association_table_object.hpp"
#include "knx/objects/application_program_object.hpp"
#include "knx/objects/group_object_table_object.hpp"
#include "knx/config.hpp"
#if KNX_SECURE_ENABLED
#include "knx/objects/security_interface_object.hpp"
#endif
#include "knx/objects/generic_interface_object.hpp"
#include "knx/objects/product_interface_object.hpp"
#include "knx/objects/object_persistence.hpp"
#include "knx/objects/table_segments.hpp"
#include "knx/objects/reference_object_registry.hpp"
#include "knx/application/apci_services.hpp"
#include "knx/application/property.hpp"
#include "knx/application/property_gateway.hpp"
#include "knx/types.hpp"
#include "knx/util/fixed_vector.hpp"
#include "knx/util/inplace_function.hpp"
#include "knx/util/result.hpp"
#include <array>
#include <cstddef>
#include <initializer_list>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace knx {
namespace objects {

// Property access results are util::Result<void>:
//   InvalidAddress         no such object (type, or an instance other than 0/1)
//   NotFound               the object has no such property
//   InvalidParameter       the index, count or value is not acceptable
//   ReadOnly / WriteOnly   the property refuses that direction
//   OperationNotSupported  the object has no property handlers at all

/**
 * @brief Interface object manager
 * 
 * Central manager for all interface objects. Provides:
 * - Lifecycle management of interface objects
 * - Property routing and dispatch
 * - Persistence integration
 * - Object discovery
 */
class InterfaceObjectManager final : public application::PropertyBackend {
public:
    InterfaceObjectManager();
    InterfaceObjectManager(
        DeviceObject& device,
        AddressTableObject& addressTable,
        AssociationTableObject& associationTable,
        ApplicationProgramObject& applicationProgram,
        GroupObjectTableObject& groupObjectTable
#if KNX_SECURE_ENABLED
        , SecurityInterfaceObject& security
#endif
        );
    ~InterfaceObjectManager();
    
    // Neither copyable nor movable: the object pointers and the object list
    // point at this manager's own members, and the BAU hands out references
    // to it.
    InterfaceObjectManager(const InterfaceObjectManager&) = delete;
    InterfaceObjectManager& operator=(const InterfaceObjectManager&) = delete;
    InterfaceObjectManager(InterfaceObjectManager&&) = delete;
    InterfaceObjectManager& operator=(InterfaceObjectManager&&) = delete;

    /// The core objects every device has: six, or five without KNX Secure (the
    /// Security Interface Object is not part of a build that has it off).
    static constexpr size_t kCoreObjectCount = KNX_SECURE_ENABLED ? 6 : 5;

    /// Upper bound on the objects the manager routes to: the core objects,
    /// one of each reference object type (registerReferenceObject() replaces an
    /// object of a type already present), and the product's own.
    static constexpr size_t kMaxInterfaceObjects = objects::kMaxInterfaceObjects;
    static_assert(kMaxInterfaceObjects
                  == kCoreObjectCount + kReferenceObjectTypeCount + config::PRODUCT_INTERFACE_OBJECTS);
    
    /**
     * @brief Initialize object manager
     * @param enablePersistence Enable NVS persistence
     * @param persistenceNamespace NVS namespace to use for KNX commissioned state.
     *        Defaults to "knx_objects" for backward compatibility.  Pass the
     *        product's namespacePrefix here so multi-product deployments on
     *        the same NVS partition do not collide.
     * @return Result<void> indicating success or error
     */
    /// @param schemaVersion Layout version of the persisted state this firmware
    ///        understands.  Stored alongside the data; when a stored version
    ///        differs, the whole namespace is discarded rather than
    ///        reinterpreted.  See kPersistenceSchemaVersionKeyId.
    util::Result<void> init(bool enablePersistence = true,
                            std::string_view persistenceNamespace = "knx_objects",
                            uint16_t schemaVersion = 1);

    /// Reserved persistence key holding the schema version.
    ///
    /// Object types are 16-bit and interface-object keys are built as
    /// (objectType << 8) | propertyId, so 0xFFFF cannot collide with a real
    /// property: it would require object type 0x00FF and property 0xFF, and
    /// object type 255 is not assigned.
    ///
    /// Its value is the product's schema version (big-endian u16), then
    /// kPersistenceStackLayout.
    static constexpr uint16_t kPersistenceSchemaVersionKeyId = 0xFFFFu;

    /// The stack's own part of the stored layout: raised when the stack
    /// changes what stored octets mean, so that a product need not know.
    /// 1: the association table holds group object numbers from 1.
    static constexpr uint8_t kPersistenceStackLayout = 1u;

    /// Reserved persistence key holding the Sequence Number for Tool Access.
    ///
    /// 03/05/01 §6.2 defines it as a Resource that is deliberately *not* a
    /// Property of the Security Interface Object, so it has no PID to be keyed
    /// by and no bus service may read it. 0xF0 is outside the PID range any
    /// object of type 17 uses, which keeps it unreachable from the property
    /// paths while sharing the same key space.
    static constexpr uint16_t kToolAccessSequenceKeyId = 0x11F0u;

    /// Reserved persistence key holding the Data Secure sending ceiling: no
    /// sending sequence number above it has been used, and every number up to
    /// it may have been (docs/design/data-secure-sequence-persistence.md).
    /// Not a property, so outside every PID of object type 17 like the key
    /// above, and not banked: a master reset does not influence the Sequence
    /// Number Sending (03/03/07 §5).
    static constexpr uint16_t kSendingSequenceCeilingKeyId = 0x11F1u;

    /// Reserved persistence key holding the Security Failures Log and the
    /// Security Report flag (SecurityFailureLog::encode()): one record that
    /// changes at the will of whoever is on the bus, so apart from the
    /// commissioned state and stored on a timer of its own.
    static constexpr uint16_t kSecurityFailureLogKeyId = 0x11F2u;

    /// Reserved persistence key holding the A_Authorize / A_Key_Write key
    /// table (03/03/07 §3.5.8, Figure 88).
    ///
    /// A device Resource with no Property to be keyed by and no service that
    /// reads it back, like the Sequence Number for Tool Access. 0xF1 is outside
    /// the PID range of the Device Object (type 0), so the key shares the key
    /// space without being reachable from the property paths.
    static constexpr uint16_t kAuthorizationKeyTableKeyId = 0x00F1u;

    /// Reserved persistence key naming the bank that holds the commissioned
    /// state (0 or 1).
    ///
    /// The persisted properties are written as a whole into the bank that is
    /// *not* active, and only then is this marker switched. It is one NVS
    /// write and one commit, so a reset during a save leaves the previous
    /// download intact rather than half of each. Bank 0 keys are the plain
    /// (objectType << 8) | propertyId; bank 1 sets bit 15, which no object
    /// type below 0x80 can produce. A namespace without the marker is the
    /// layout written before banks existed, and it is exactly bank 0, so
    /// devices already in the field keep their download and move to bank 1
    /// on their next save. 0xFFFE cannot collide for the same reason as
    /// kPersistenceSchemaVersionKeyId.
    static constexpr uint16_t kPersistenceBankMarkerKeyId = 0xFFFEu;

    /// Bit that selects bank 1 in a property key.
    static constexpr uint16_t kPersistenceBank1KeyBit = 0x8000u;

    /// Keys the stack never uses, for records of the product's own in the
    /// same store (an actuator's output states written at a bus power
    /// failure, say). Object type 0x7F is not assigned and bit 15 is clear,
    /// so no property key, banked or not, falls in the range. The stack
    /// leaves them alone, also when a schema version change (see
    /// kPersistenceSchemaVersionKeyId) discards its own state: a record a
    /// device must keep for its lifetime, such as a generated Factory Tool
    /// Key, can live here.
    static constexpr uint16_t kProductKeyIdFirst = 0x7F00u;
    static constexpr uint16_t kProductKeyIdLast = 0x7FFFu;

    /// Banked record holding a coupler's Filter Table with its load state,
    /// allocation, PID_ERROR_CODE and PID_MCB_TABLE
    /// (network::FilterTableLoadControl::serialize()).
    ///
    /// A Resource of the Router Object (type 6) that is memory-mapped rather
    /// than a property, so it has no PID to be keyed by. 0xF0 is outside the
    /// PID range of the Router Object. Unlike the two keys above it is part
    /// of the banked state: it is written into the inactive bank with every
    /// other persisted property and becomes current with the same marker
    /// switch, so a reset during a save keeps the previous table, load state
    /// and download together.
#if KNX_FEATURE_COUPLER
    static constexpr uint16_t kRouterFilterTableKeyId = 0x06F0u;
    static constexpr size_t kBankedRecordCount = 1;
#else
    /// No coupler role, no Filter Table: there is no banked record.
    static constexpr size_t kBankedRecordCount = 0;
#endif

    /// Fills the bytes of a banked record for a save; empty stores nothing.
    using BankedRecordSource = util::InplaceFunction<void(std::vector<uint8_t>&), ::knx::config::callbackBytes(16)>;

    /// Give the save a source for the banked record @p keyId (one of
    /// bankedRecordKeys()). Without a source a save carries the stored record
    /// over unchanged, so state whose owner is not set up yet is not lost.
    void setBankedRecordSource(uint16_t keyId, BankedRecordSource source);

    /// The banked record @p keyId as the active bank holds it: empty when
    /// none is stored, nullopt when one is stored but cannot be read.
    std::optional<std::vector<uint8_t>> loadBankedRecord(uint16_t keyId);

    /// The keys of the banked records that are not properties.
    static std::span<const uint16_t> bankedRecordKeys();

    /// The bank the next load reads and saveSecuritySequenceState() writes.
    /// Exposed for tests.
    uint8_t activePersistenceBank() const { return _activeBank; }

    /**
     * @brief Load all objects from persistence
     * @return Number of objects loaded
     */
    size_t loadFromPersistence();

    /**
     * @brief Restore the persisted properties of one object type only
     *
     * For a reference object created after loadFromPersistence() ran (a
     * Router Object declared once the device is running): its stored values
     * are in the active bank like every other, but nothing restored them.
     * @return Number of properties restored
     */
    size_t loadObjectFromPersistence(InterfaceObjectType objectType);

private:
    /// Compare the stored layout version against this firmware's and discard
    /// the namespace when they differ.  Called from init(), before anything is
    /// loaded.
    void enforcePersistenceSchemaVersion(uint16_t schemaVersion);

    /// Read kPersistenceBankMarkerKeyId; an absent marker means bank 0.
    uint8_t readActivePersistenceBank();

    /// Erase every persisted-property key of @p bank. A failure is logged:
    /// the next save overwrites or erases every key of the bank again.
    void erasePersistenceBank(uint8_t bank);
    /// Set when a property was restored from its pre-201 PID key (see
    /// AppProgramProperty); those keys are erased with the next bank switch.
    bool _legacyPersistenceKeys{false};

    /// Discard the stack's persisted state: erase the namespace, then write
    /// back what outlives a layout change (keptAcrossErase()). A failure is
    /// logged, since stored state of another layout then survives.
    void eraseAllPersistence(const char* reason);

    /// True for the records a discard keeps: the product's own range, and the
    /// Data Secure sending ceiling, without which the device would send
    /// sequence numbers again that it has already used under the same key.
    static bool keptAcrossErase(uint16_t keyId);

public:
    
    /**
     * @brief Save what changed in the persisted state
     *
     * Writes nothing when the state equals what is stored, and one record in
     * place when only one differs. Otherwise the whole state goes into the
     * other bank (see kPersistenceBankMarkerKeyId). A power cut at any point
     * leaves the previous state or the new one, never a mixture.
     *
     * @return Number of records written, 0 when nothing had changed;
     *         NotInitialized when persistence is off, StorageError when a
     *         record could not be written or the new bank not be completed or
     *         made current (the previous state then stays in force).
     */
    util::Result<size_t> saveToPersistence();

#if KNX_SECURE_ENABLED
    /**
     * @brief Checkpoint the Data Secure replay state, and nothing else.
     *
     * 03/05/01 §6.3.8.4 requires every Last Valid SeqNr to survive a power
     * cycle, and §6.2 the same for the Sequence Number for Tool Access. They
     * move on *every* secured telegram, so routing them through
     * saveToPersistence() would rewrite all ~23 persisted blobs at bus rate.
     * This writes only the records that changed: the partner table and the
     * Tool Access number each have their own dirty flag.
     *
     * @return Number of records written. When a write fails that record stays
     *         dirty, so the next checkpoint tries again.
     */
    size_t saveSecuritySequenceState();

    /// Store the Security Failures Log if it changed. A failed write leaves
    /// it dirty.
    void saveSecurityFailureLog();

    /// Restore the Sequence Number for Tool Access written by the last
    /// checkpoint, the sending ceiling (kSendingSequenceCeilingKeyId) and the
    /// Security Failures Log, each on its own. The per-partner numbers ride along inside
    /// PID_SECURITY_INDIVIDUAL_ADDRESS_TABLE and need no separate step.
    /// @return true when at least one stored value was found and adopted.
    bool loadSecuritySequenceState();

    /// Store the sending ceiling (SecurityInterfaceObject's reserve writer).
    util::Result<void> saveSendingSequenceCeiling(uint64_t ceiling);

    /// True when commissioned state is written to persistent storage at all.
    bool persistenceEnabled() const { return _persistenceEnabled && _persistence; }
#endif

    /// Store the authorisation key table, as serialised by the application
    /// layer. An empty @p record erases it (no key on any level, the
    /// ex-factory state). Written at once: A_Key_Write is rare and its answer
    /// promises the key is set.
    util::Result<void> saveAuthorizationKeyTable(std::span<const uint8_t> record);

    /// The stored authorisation key table; empty when none is stored.
    std::vector<uint8_t> loadAuthorizationKeyTable();

    // === Object Access ===
    
    /**
     * @brief Get device object
     */
    DeviceObject& deviceObject() { return *_deviceObjectPtr; }
    const DeviceObject& deviceObject() const { return *_deviceObjectPtr; }
    
    /**
     * @brief Get address table
     */
    AddressTableObject& addressTable() { return *_addressTablePtr; }
    const AddressTableObject& addressTable() const { return *_addressTablePtr; }
    
    /**
     * @brief Get association table
     */
    AssociationTableObject& associationTable() { return *_associationTablePtr; }
    const AssociationTableObject& associationTable() const { return *_associationTablePtr; }
    
    /**
     * @brief Get application program object
     */
    ApplicationProgramObject& applicationProgram() { return *_applicationProgramPtr; }
    const ApplicationProgramObject& applicationProgram() const { return *_applicationProgramPtr; }
    
    /**
     * @brief Get group object table
     */
    GroupObjectTableObject& groupObjectTable() { return *_groupObjectTablePtr; }
    const GroupObjectTableObject& groupObjectTable() const { return *_groupObjectTablePtr; }
    
#if KNX_SECURE_ENABLED
    /**
     * @brief Get security interface object
     */
    SecurityInterfaceObject& securityObject() { return *_securityObjectPtr; }
    const SecurityInterfaceObject& securityObject() const { return *_securityObjectPtr; }
#endif

#if KNX_FEATURE_REFERENCE_OBJECTS
    /**
     * @brief Register a reference interface object for routing and descriptors.
     *
     * An object of a type already registered replaces it.
     * @return OutOfRange when kMaxInterfaceObjects objects are registered.
     */
    util::Result<void> registerReferenceObject(GenericInterfaceObject& object);
#endif
    
    // === Object index ===

    /// Every object in object-index order, which is the order ETS addresses
    /// them in. The core objects have the layout ETS assumes for mask 07B0h:
    /// 0 Device, 1 Group Address Table, 2 Association Table, 3 Group Object
    /// Table, 4 Application Program; then the Security Interface Object. The
    /// others follow in the order they were registered.
    std::span<InterfaceObject* const> objects() const { return {_kernelObjects.data(), _kernelObjects.size()}; }

    // PropertyBackend: what the property services answer from.
    std::optional<InterfaceObjectType> objectTypeAt(InterfaceObjectIndex index) const override;
    std::optional<InterfaceObjectIndex> findObject(InterfaceObjectType type, uint16_t instance) const override;
    std::optional<application::PropertyDescriptionInfo> describe(InterfaceObjectIndex index,
                                                                 application::PropertyID propertyId,
                                                                 PropertyIndex propertyIndex) const override;
    util::Result<size_t> read(InterfaceObjectIndex index, application::PropertyID propertyId, uint16_t startIndex,
                              uint8_t elementCount, std::span<uint8_t> out) override;
    util::Result<void> write(InterfaceObjectIndex index, application::PropertyID propertyId, uint16_t startIndex,
                             std::span<const uint8_t> data) override;

#if KNX_FEATURE_PRODUCT_INTERFACE_OBJECTS
    // === Objects of the product ===

    /**
     * @brief May @p object join the product's objects @p present?
     * @return InvalidParameter when it is there already, its type is not
     *         manufacturer specific, its property table is not valid, or a
     *         persisted property has no persistence slot or one that is taken;
     *         ResourceUnavailable when KNX_PRODUCT_INTERFACE_OBJECTS are there.
     */
    static util::Result<void> checkProductObject(const ProductInterfaceObject& object,
                                                 std::span<ProductInterfaceObject* const> present);

    /**
     * @brief Add an object of the product's own
     *
     * Its index is the next free one, and its instance the next of its type.
     * Persisted properties are restored by the next loadFromPersistence().
     * @p changed is called with @p context when the object reports a persisted
     * value that changed by itself.
     * @return as checkProductObject().
     */
    util::Result<void> registerProductObject(ProductInterfaceObject& object, void (*changed)(void* context) = nullptr,
                                             void* context = nullptr);

    std::span<ProductInterfaceObject* const> productObjects() const
    {
        return {_productObjects.data(), _productObjects.size()};
    }
    /// The product's object at @p index, nullptr for any other.
    ProductInterfaceObject* productObjectAt(InterfaceObjectIndex index) const;
#endif

    // === Property Services ===

    
    /**
     * @brief Read property value from an object
     * @param objectType Interface object type (0-65535)
     * @param objectInstance Object instance (1-based, 0=all instances)
    * @param propertyId Property ID
     * @param startIndex Start element index for array properties
     * @param elementCount Number of elements to read
     * @param value Output buffer for property value
     * @return ok, or an error code as listed at the top of this file
     */
    util::Result<void> readProperty(
        InterfaceObjectType objectType,
        InterfaceObjectInstance objectInstance,
        application::PropertyID propertyId,
        uint16_t startIndex,
        uint8_t elementCount,
        application::PropertyServiceDataBuffer& value);
    
    /**
     * @brief Write property value to an object
     * @param objectType Interface object type
     * @param objectInstance Object instance (1-based)
    * @param propertyId Property ID
     * @param startIndex Start element index for array properties
     * @param value Property value to write
     * @return ok, or an error code as listed at the top of this file
     */
    util::Result<void> writeProperty(
        InterfaceObjectType objectType,
        InterfaceObjectInstance objectInstance,
        application::PropertyID propertyId,
        uint16_t startIndex,
        std::span<const uint8_t> value);

    util::Result<void> writeProperty(
        InterfaceObjectType objectType,
        InterfaceObjectInstance objectInstance,
        application::PropertyID propertyId,
        uint16_t startIndex,
        std::initializer_list<uint8_t> value) {
        return writeProperty(objectType,
                     objectInstance,
                     propertyId,
                     startIndex,
                     std::span<const uint8_t>(value.begin(), value.end()));
    }
    
    /**
     * @brief Describe a property, as the description services report it
     *
     * Addressed the way 03/03/07 §3.4.3 addresses it: by @p propertyId when it
     * is not zero, otherwise by the 0-based @p propertyIndex ("property_index
     * = 0 shall mean the first Property"). The description carries both the
     * PID and the index, so a by-PID request learns the property's index too.
     * This is the one description both A_PropertyDescription_Read and
     * A_PropertyExtDescription_Read answer from.
     */
    util::Result<void> describeProperty(
        InterfaceObjectType objectType,
        InterfaceObjectInstance objectInstance,
        application::PropertyID propertyId,
        uint16_t propertyIndex,
        PropertyDescription& description) const;

    /**
     * @brief The (object type, PID) pairs that make up the commissioned state.
     *
     * saveToPersistence() stores and loadFromPersistence() restores exactly
     * these. The type, size and access of each are those of the live property;
     * this list only says which ones survive a restart.
     */
    struct PersistedProperty {
        InterfaceObjectType objectType;
        application::PropertyID propertyId;
    };
    static std::span<const PersistedProperty> persistedProperties();

    /// Whether (objectType, propertyId) is one of persistedProperties().
    static bool isPersistedProperty(InterfaceObjectType objectType, application::PropertyID propertyId);

    /// The same for the property of the object at @p index, the product's
    /// objects included.
    bool isPersistedProperty(InterfaceObjectIndex index, application::PropertyID propertyId) const;
    
    /**
     * @brief Get number of objects of a specific type
     * @param objectType Interface object type
     * @return Number of instances (0 if not found)
     */
    uint8_t getObjectCount(InterfaceObjectType objectType) const;
    
    /**
     * @brief Check if object type is supported
     * @param objectType Interface object type
     * @return true if object exists
     */
    bool hasObjectType(InterfaceObjectType objectType) const;

private:
    /// Restore the persisted properties from the active bank, of @p only
    /// when given, else of every object.
    size_t loadPersistedProperties(std::optional<InterfaceObjectType> only);

    // The objects the default constructor creates. A manager built over the
    // caller's objects (the BAU's) owns none, so it pays for none: the set is
    // about 1.7 KB with the default table capacities.
    struct OwnedObjects {
        DeviceObject device;
        AddressTableObject addressTable;
        AssociationTableObject associationTable;
        ApplicationProgramObject applicationProgram;
        GroupObjectTableObject groupObjectTable;
#if KNX_SECURE_ENABLED
        SecurityInterfaceObject securityObject;
#endif
    };
    std::unique_ptr<OwnedObjects> _owned;

    // Active object pointers (may point to external objects)
    DeviceObject* _deviceObjectPtr;
    AddressTableObject* _addressTablePtr;
    AssociationTableObject* _associationTablePtr;
    ApplicationProgramObject* _applicationProgramPtr;
    GroupObjectTableObject* _groupObjectTablePtr;
#if KNX_SECURE_ENABLED
    SecurityInterfaceObject* _securityObjectPtr;
#endif

    /// See objects().
    util::FixedVector<InterfaceObject*, kMaxInterfaceObjects> _kernelObjects;
#if KNX_FEATURE_PRODUCT_INTERFACE_OBJECTS
    /// Those of them that are the product's.
    util::FixedVector<ProductInterfaceObject*, config::PRODUCT_INTERFACE_OBJECTS> _productObjects;
    const ProductInterfaceObject* asProductObject(const InterfaceObject& object) const;
#endif

    /// Add to the object list, and to what PID_IO_LIST reports.
    bool appendObject(InterfaceObject& object);

    /// The object-level halves of readProperty(), writeProperty() and
    /// describeProperty(), once the object is found.
    static util::Result<void> readObject(const InterfaceObject& object, application::PropertyID propertyId,
                                         uint16_t startIndex, uint8_t elementCount,
                                         application::PropertyServiceDataBuffer& value);
    util::Result<void> writeObject(const InterfaceObject& object, application::PropertyID propertyId,
                                   uint16_t startIndex, std::span<const uint8_t> value);
    util::Result<void> describeObject(const InterfaceObject& object, application::PropertyID propertyId,
                                      uint16_t propertyIndex, PropertyDescription& description) const;

    // Persistence
    std::unique_ptr<ObjectPersistence> _ownedPersistence;
    ObjectPersistence* _persistence{nullptr};  ///< _ownedPersistence, or the product's
    /// Room for the records a save cannot take from where their value is: the
    /// parameter image record (reserved at its size when persistence starts),
    /// and a record carried over from the previous bank, which is one property
    /// element at most (a property read is one APDU). The tables, strings and
    /// key tables are saved from their own storage. A record that outgrows the
    /// reservation makes the vector allocate.
    static constexpr size_t kRecordScratchBytes = config::MAX_APDU_LENGTH;
    /// See kRecordScratchBytes.
    std::vector<uint8_t> _recordScratch;
    bool _persistenceEnabled;
    bool _initialized;
    uint8_t _activeBank{0};  ///< See kPersistenceBankMarkerKeyId.
    /// Indexed like bankedRecordKeys().
    std::array<BankedRecordSource, kBankedRecordCount> _bankedRecordSources{};

    /// The object addressed by (@p objectType, @p objectInstance), or nullptr.
    /// Instances count from 1; 0 is "unspecified" and names the first.
    const InterfaceObject* resolveObject(InterfaceObjectType objectType, InterfaceObjectInstance objectInstance) const;

    /// Visits (key, object type, property) of every persisted property: the
    /// stack's own (persistedProperties()), then those of the product's objects.
    template <typename Visitor>
    void forEachPersistedProperty(Visitor&& visit) const;

    void registerCoreObjects();

    
};

} // namespace objects
} // namespace knx
