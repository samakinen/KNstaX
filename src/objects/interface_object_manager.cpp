// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file interface_object_manager.cpp
 * @brief Interface object manager implementation
 */

#include "knx/objects/interface_object_manager.hpp"
#include "knx/objects/property_access_levels.hpp"
#include "knx/objects/generic_interface_object.hpp"
#include "knx/objects/property_kernel.hpp"
#include "knx/util/hex.hpp"
#include "knx/util/log.hpp"
#include <array>
#include <iterator>
#include <optional>
#include <utility>

static const char* TAG = "KNX.ObjectMgr";

namespace {

/// Compact 16-bit persistence key: high byte = object type, low byte = property ID.
/// Instance is always 1 in the persistence path; encoding it is unnecessary.
constexpr uint16_t makePersistenceKeyId(knx::InterfaceObjectType objectType, knx::application::PropertyID propertyId)
{
    return static_cast<uint16_t>((static_cast<uint16_t>(objectType.value()) << 8) |
                                 static_cast<uint16_t>(static_cast<uint8_t>(propertyId)));
}

/// Older firmware saved the parameter image under PID 22, a general property
/// identifier, and eleven unused private properties under PIDs 14-25. The
/// image is read once under its old key; the old keys are erased at the next
/// save (see AppProgramProperty).
std::optional<knx::application::PropertyID> legacyPersistencePid(knx::InterfaceObjectType objectType,
                                                                 knx::application::PropertyID propertyId)
{
    if (objectType != knx::InterfaceObjectType::applicationProgram()
            || propertyId != static_cast<knx::application::PropertyID>(knx::objects::AppProgramProperty::ProgramData)) {
        return std::nullopt;
    }
    return static_cast<knx::application::PropertyID>(knx::objects::kAppProgramLegacyProgramDataPid);
}

/// The key a persisted property has in @p bank (see kPersistenceBankMarkerKeyId).
constexpr uint16_t bankedKeyId(uint16_t keyId, uint8_t bank)
{
    return bank == 0u ? keyId
                      : static_cast<uint16_t>(keyId | knx::objects::InterfaceObjectManager::kPersistenceBank1KeyBit);
}

#if KNX_FEATURE_PRODUCT_INTERFACE_OBJECTS
/// The persisted properties of a product's object take the place of an object
/// type that is not assigned: a key has eight bits for the object, and a
/// manufacturer-specific type has sixteen.
constexpr uint8_t kProductKeyBase = 0x60;

constexpr uint16_t makeProductKeyId(uint8_t slot, knx::application::PropertyID propertyId)
{
    return static_cast<uint16_t>(((kProductKeyBase + slot) << 8) | static_cast<uint8_t>(propertyId));
}

/// A persisted property as saving and restoring see it: both directions,
/// whatever a management client may do.
knx::objects::PropertyHandler forStorage(const knx::objects::PropertyHandler& handler)
{
    auto stored = handler;
    stored.capability = knx::objects::PropertyCapability::ReadWrite;
    return stored;
}
#endif

/// The kernel's error, in the terms the property paths report: a refused
/// direction becomes ReadOnly / WriteOnly, a missing property NotFound, and
/// anything else about the request InvalidParameter.
knx::util::Result<void> mapKernelResult(const knx::util::Result<void>& res, knx::AccessType accessType) {
    using knx::util::ErrorCode;

    if (res.isOk()) {
        return res;
    }

    switch (res.error()) {
        case ErrorCode::AccessDenied:
            return (accessType == knx::AccessType::Read) ? ErrorCode::WriteOnly : ErrorCode::ReadOnly;
        case ErrorCode::OperationNotSupported:
            return ErrorCode::NotFound;
        default:
            // Out of range, a bad value, or an unexpected internal error: all
            // reported as an invalid value rather than "not implemented"
            // (which would tell ETS the property doesn't exist).
            return ErrorCode::InvalidParameter;
    }
}
} // namespace

namespace knx {
namespace objects {

std::span<const InterfaceObjectManager::PersistedProperty> InterfaceObjectManager::persistedProperties()
{
    using PID = application::PropertyID;
    constexpr auto device = InterfaceObjectType::device();
    constexpr auto addressTable = InterfaceObjectType::addressTable();
    constexpr auto associationTable = InterfaceObjectType::associationTable();
    constexpr auto groupObjectTable = InterfaceObjectType::groupObjectTable();
    constexpr auto applicationProgram = InterfaceObjectType::applicationProgram();
#if KNX_SECURE_ENABLED
    constexpr auto security = InterfaceObjectType::security();
#endif
    // The KNXnet/IP Parameter Object is here for its routing multicast
    // address and its Secure Routing settings (backbone key, latency
    // tolerance, sync fraction): without them a device that ETS commissioned
    // for Secure Routing fell back to plain routing at the next boot. On a device without that object the reads fail and
    // nothing is stored for it.
#if KNX_FEATURE_REFERENCE_OBJECTS
    constexpr auto knxNetIp = InterfaceObjectType::knxNetIpParameter();
#endif
    // The Router Object (couplers only) for the coupler configuration ETS
    // downloads and the forwarding path acts on. Without it a coupler came
    // back from every restart on its ex-factory routing configuration. The
    // filter table itself is a banked record (kRouterFilterTableKeyId).
#if KNX_FEATURE_COUPLER
    constexpr auto router = InterfaceObjectType::router();
#endif

    // PID_DEVICE_CONTROL is absent too: it is 00h at start-up (03/05/01
    // §4.2.14.4), and ETS writes it in every download.
    // PID_PROG_MODE is deliberately absent: KNX devices leave programming mode
    // on power-up, and persisting it left the device stuck in the
    // Commissioning lifecycle after a reboot, muting group communication.
    static const PersistedProperty kPersisted[] = {
        {device, static_cast<PID>(DeviceProperty::SubnetAddress)},
        {device, static_cast<PID>(DeviceProperty::DeviceAddress)},
        {device, static_cast<PID>(DeviceProperty::RoutingCount)},
        {device, static_cast<PID>(DeviceProperty::MaxRetryCount)},
        {device, static_cast<PID>(DeviceProperty::ErrorFlags)},
        {device, static_cast<PID>(DeviceProperty::ProgramVersion)},
        {device, static_cast<PID>(DeviceProperty::RunStateControl)},
        {addressTable, static_cast<PID>(AddressTableProperty::TableData)},
        {associationTable, static_cast<PID>(AssociationTableProperty::TableData)},
        {groupObjectTable, static_cast<PID>(GroupObjectTableProperty::TableData)},
        {applicationProgram, static_cast<PID>(AppProgramProperty::ProgramVersion)},
        {applicationProgram, static_cast<PID>(AppProgramProperty::ProgramData)},
#if KNX_SECURE_ENABLED
        // The key tables must survive a restart. 03/05/01 §6.3.6-6.3.8
        // "Master Reset": erase code 01h (ConfirmedRestart) leaves all three
        // "not influenced: no change", and §6.3.8 additionally requires the
        // Last Valid SeqNr values to "be saved in full at power-down and be
        // restored in full at power-up". ETS ends every secure download with a
        // ConfirmedRestart, so without this the keys it just wrote are gone
        // before they are ever used.
        {security, static_cast<PID>(SecurityProperty::SecurityMode)},
        {security, static_cast<PID>(SecurityProperty::P2PKeyTable)},
        {security, static_cast<PID>(SecurityProperty::GroupKeyTable)},
        {security, static_cast<PID>(SecurityProperty::SecurityIndividualAddressTable)},
        {security, static_cast<PID>(SecurityProperty::ToolKey)},
        {security, static_cast<PID>(SecurityProperty::SequenceNumberSending)},
        {security, static_cast<PID>(SecurityProperty::ZoneKeyTable)},
        // PID_GO_SECURITY_FLAGS says which group objects are secured at all;
        // it is downloaded alongside the key tables and is just as useless if
        // it does not survive the restart that immediately follows.
        {security, static_cast<PID>(SecurityProperty::GoSecurityFlags)},
        {security, static_cast<PID>(SecurityProperty::SecurityReportControl)},
#endif
#if KNX_FEATURE_REFERENCE_OBJECTS
        // PID_ROUTING_MULTICAST_ADDRESS: 03_08_03 §2.5.17 lets it be set at
        // run time and makes the new value active "after a reset", so a value
        // that did not survive that reset would never become active at all.
        {knxNetIp, static_cast<PID>(66)},
        {knxNetIp, static_cast<PID>(91)},  // PID_BACKBONE_KEY
        {knxNetIp, static_cast<PID>(92)},  // PID_DEVICE_AUTHENTICATION_CODE
        {knxNetIp, static_cast<PID>(93)},  // PID_PASSWORD_HASHES
        {knxNetIp, static_cast<PID>(95)},  // PID_MULTICAST_LATENCY_TOLERANCE
        {knxNetIp, static_cast<PID>(96)},  // PID_SYNC_LATENCY_FRACTION
#endif
        // 03/05/01 §4.5.5, §4.5.6, §4.5.13, and the two a tool sets with
        // DMP_InterfaceObject_Write_R (§4.5.9, §4.5.11). PID_COUPL_SERV_CONTROL
        // is not here: nothing acts on it.
#if KNX_FEATURE_COUPLER
        {router, static_cast<PID>(52)},    // PID_MAIN_LCCONFIG
        {router, static_cast<PID>(53)},    // PID_SUB_LCCONFIG
        {router, static_cast<PID>(54)},    // PID_MAIN_LCGRPCONFIG
        {router, static_cast<PID>(55)},    // PID_SUB_LCGRPCONFIG
        {router, static_cast<PID>(59)},    // PID_L2_COUPLER_TYPE
        {router, static_cast<PID>(61)},    // PID_HOP_COUNT
        {router, static_cast<PID>(67)},    // PID_FILTER_TABLE_USE
#endif
    };
    return kPersisted;
}

bool InterfaceObjectManager::isPersistedProperty(InterfaceObjectType objectType,
                                                 application::PropertyID propertyId)
{
    for (const auto& property : persistedProperties()) {
        if (property.objectType == objectType && property.propertyId == propertyId) {
            return true;
        }
    }
    return false;
}

template <typename Visitor>
void InterfaceObjectManager::forEachPersistedProperty(Visitor&& visit) const
{
    for (const auto& property : persistedProperties()) {
        visit(makePersistenceKeyId(property.objectType, property.propertyId), property.objectType,
              property.propertyId);
    }
}

bool InterfaceObjectManager::isPersistedProperty(InterfaceObjectIndex index,
                                                 application::PropertyID propertyId) const
{
    const auto type = objectTypeAt(index);
    if (!type.has_value()) {
        return false;
    }
#if KNX_FEATURE_PRODUCT_INTERFACE_OBJECTS
    if (const auto* object = productObjectAt(index)) {
        const auto binding = object->kernelBinding();
        const auto* handler = findHandler(binding.handlers, binding.handlerCount, propertyId);
        return handler != nullptr && handler->persisted;
    }
#endif
    return isPersistedProperty(*type, propertyId);
}

std::optional<InterfaceObjectType> InterfaceObjectManager::objectTypeAt(InterfaceObjectIndex index) const
{
    if (index.value() >= _kernelObjects.size()) {
        return std::nullopt;
    }
    return _kernelObjects[index.value()]->objectType();
}

std::optional<InterfaceObjectIndex> InterfaceObjectManager::findObject(InterfaceObjectType type,
                                                                       uint16_t instance) const
{
    uint16_t seen = 0;
    for (size_t i = 0; i < _kernelObjects.size(); ++i) {
        if (_kernelObjects[i]->objectType() == type && ++seen == instance) {
            return InterfaceObjectIndex(static_cast<uint8_t>(i));
        }
    }
    return std::nullopt;
}

const InterfaceObject* InterfaceObjectManager::resolveObject(InterfaceObjectType objectType,
                                                             InterfaceObjectInstance objectInstance) const {
    const auto index = findObject(objectType, objectInstance.value() == 0 ? uint16_t{1} : objectInstance.value());
    return index.has_value() ? _kernelObjects[index->value()] : nullptr;
}

std::optional<application::PropertyDescriptionInfo> InterfaceObjectManager::describe(
    InterfaceObjectIndex index, application::PropertyID propertyId, PropertyIndex propertyIndex) const
{
    if (index.value() >= _kernelObjects.size()) {
        return std::nullopt;
    }
    const auto& object = *_kernelObjects[index.value()];
    PropertyDescription description;
    if (describeObject(object, propertyId, propertyIndex.value(), description).isError()) {
        return std::nullopt;
    }
    application::PropertyDescriptionInfo info;
    info.objectIndex = index;
    info.propertyId = description.id;
    // 03/03/07 §3.4.3.1: "For new implementations the property_index shall
    // contain the correct value of the addressed Property", also when it was
    // addressed by PID.
    info.propertyIndex = PropertyIndex(static_cast<uint8_t>(description.index));
    info.type = description.type;
    info.maxElements = description.maxElements;
    info.writeAccess = canWrite(description.capability) ? PropertyWriteAccess::Allowed : PropertyWriteAccess::Denied;
    info.readable = canRead(description.capability);
    info.readLevel = description.readLevel;
    info.writeLevel = description.writeLevel;
#if KNX_FEATURE_PROPERTY_EXT
    auto dpt = propertyDatapointType(object.objectType(), description.id);
#if KNX_FEATURE_PRODUCT_INTERFACE_OBJECTS
    if (const auto* own = asProductObject(object); own != nullptr) {
        if (const auto stated = own->datapointType(description.id); stated.main != 0) {
            dpt = stated;
        }
    }
#endif
    info.dptMain = dpt.main;
    info.dptSub = dpt.sub;
#endif
    return info;
}

util::Result<size_t> InterfaceObjectManager::read(InterfaceObjectIndex index, application::PropertyID propertyId,
                                                  uint16_t startIndex, uint8_t elementCount, std::span<uint8_t> out)
{
    if (index.value() >= _kernelObjects.size()) {
        return util::ErrorCode::InvalidAddress;
    }
    application::PropertyServiceDataBuffer data;
    const auto res = readObject(*_kernelObjects[index.value()], propertyId, startIndex, elementCount, data);
    if (res.isError()) {
        return res.error();
    }
    if (data.size() > out.size()) {
        return util::ErrorCode::BufferTooSmall;
    }
    std::copy(data.begin(), data.end(), out.begin());
    return data.size();
}

util::Result<void> InterfaceObjectManager::write(InterfaceObjectIndex index, application::PropertyID propertyId,
                                                 uint16_t startIndex, std::span<const uint8_t> data)
{
    if (index.value() >= _kernelObjects.size()) {
        return util::ErrorCode::InvalidAddress;
    }
    return writeObject(*_kernelObjects[index.value()], propertyId, startIndex, data);
}

bool InterfaceObjectManager::appendObject(InterfaceObject& object)
{
    if (!_kernelObjects.push_back(&object)) {
        return false;
    }
    _deviceObjectPtr->setInterfaceObjects(objects());
    return true;
}

#if KNX_FEATURE_PRODUCT_INTERFACE_OBJECTS
const ProductInterfaceObject* InterfaceObjectManager::asProductObject(const InterfaceObject& object) const
{
    for (const auto* candidate : _productObjects) {
        if (candidate == &object) {
            return candidate;
        }
    }
    return nullptr;
}

ProductInterfaceObject* InterfaceObjectManager::productObjectAt(InterfaceObjectIndex index) const
{
    if (index.value() < _kernelObjects.size()) {
        for (auto* candidate : _productObjects) {
            if (candidate == _kernelObjects[index.value()]) {
                return candidate;
            }
        }
    }
    return nullptr;
}

util::Result<void> InterfaceObjectManager::checkProductObject(const ProductInterfaceObject& object,
                                                              std::span<ProductInterfaceObject* const> present)
{
    [[maybe_unused]] const auto type = static_cast<unsigned>(object.objectType().value());
    const auto binding = object.kernelBinding();
    if (!object.objectType().isManufacturerSpecific()
            || validatePropertyTable(binding.handlers, binding.handlerCount).isError()) {
        KNX_LOGE(TAG, "Interface object type %u: not from 50001 up, or its property table is not valid", type);
        return util::ErrorCode::InvalidParameter;
    }
    const bool persists = std::any_of(binding.handlers, binding.handlers + binding.handlerCount,
                                      [](const PropertyHandler& handler) { return handler.persisted; });
    const uint8_t slot = object.persistenceSlot();
    if (persists && slot >= ProductInterfaceObject::kPersistenceSlots) {
        KNX_LOGE(TAG, "Interface object type %u has persisted properties and no persistenceSlot()", type);
        return util::ErrorCode::InvalidParameter;
    }
    for (const auto* other : present) {
        if (other == &object || (persists && other->persistenceSlot() == slot)) {
            KNX_LOGE(TAG, "Interface object type %u: added twice, or its persistenceSlot() %u is taken", type,
                     static_cast<unsigned>(slot));
            return util::ErrorCode::InvalidParameter;
        }
    }
    if (present.size() >= config::PRODUCT_INTERFACE_OBJECTS) {
        KNX_LOGE(TAG, "No room for interface object type %u: raise KNX_PRODUCT_INTERFACE_OBJECTS", type);
        return util::ErrorCode::ResourceUnavailable;
    }
    return util::Result<void>::ok();
}

util::Result<void> InterfaceObjectManager::registerProductObject(ProductInterfaceObject& object,
                                                                 void (*changed)(void* context), void* context)
{
    if (const auto fits = checkProductObject(object, productObjects()); fits.isError()) {
        return fits;
    }
    const auto binding = object.kernelBinding();
    (void)_productObjects.push_back(&object);
    (void)appendObject(object);  // kMaxInterfaceObjects counts them
    // Saving builds each record of theirs, after the heap is locked.
    size_t largest = _recordScratch.capacity();
    for (size_t i = 0; i < binding.handlerCount; ++i) {
        const auto& handler = binding.handlers[i];
        const size_t element = std::max(propertyElementSize(handler.type), handler.elementSizeOverride);
        largest = std::max(largest, handler.persisted ? element * handler.maxElements : 0u);
    }
    _recordScratch.reserve(largest);
    object._changed = changed;
    object._changedContext = context;
    return util::Result<void>::ok();
}

namespace {

/// The octets of a whole persisted property: every element in use.
util::Result<void> readForStorage(const KernelBinding& binding, const PropertyHandler& handler,
                                  std::vector<uint8_t>& out)
{
    out.clear();
    const auto stored = forStorage(handler);
    const auto count = propertyElementCount(&stored, 1, binding.context, stored.id);
    if (count.isError()) {
        return count.error();
    }
    if (count.value() == 0) {
        return util::Result<void>::ok();
    }
    return readProperty(&stored, 1, binding.context, stored.id, 1, count.value(), out);
}

util::Result<void> writeFromStorage(const KernelBinding& binding, const PropertyHandler& handler,
                                    std::span<const uint8_t> data)
{
    const auto stored = forStorage(handler);
    if (stored.resize != nullptr) {
        const uint8_t size = propertyElementSize(stored.type) != 0 ? propertyElementSize(stored.type)
                                                                   : stored.elementSizeOverride;
        const auto resized = resizeProperty(&stored, 1, binding.context, stored.id,
                                            static_cast<uint16_t>(data.size() / size));
        if (resized.isError()) {
            return resized;
        }
    }
    return writeProperty(&stored, 1, binding.context, stored.id, 1, data);
}

/// Visits (key, binding, handler) of the persisted properties of @p objects.
template <typename Visitor>
void forEachProductProperty(std::span<ProductInterfaceObject* const> objects, Visitor&& visit)
{
    for (const auto* object : objects) {
        const auto binding = object->kernelBinding();
        for (size_t i = 0; i < binding.handlerCount; ++i) {
            if (binding.handlers[i].persisted) {
                visit(makeProductKeyId(object->persistenceSlot(), binding.handlers[i].id), binding,
                      binding.handlers[i]);
            }
        }
    }
}

} // namespace
#endif

void InterfaceObjectManager::registerCoreObjects() {
    static_assert(kCoreObjectCount <= kMaxInterfaceObjects);
    _kernelObjects.clear();
    (void)appendObject(*_deviceObjectPtr);
    (void)appendObject(*_addressTablePtr);
    (void)appendObject(*_associationTablePtr);
    (void)appendObject(*_groupObjectTablePtr);
    (void)appendObject(*_applicationProgramPtr);
#if KNX_SECURE_ENABLED
    (void)appendObject(*_securityObjectPtr);
#endif
}

InterfaceObjectManager::~InterfaceObjectManager()
{
    // The objects may outlive the manager.
    _deviceObjectPtr->setInterfaceObjects({});
#if KNX_FEATURE_PRODUCT_INTERFACE_OBJECTS
    for (auto* object : _productObjects) {
        object->_changed = nullptr;
    }
#endif
}

InterfaceObjectManager::InterfaceObjectManager()
    : _owned(std::make_unique<OwnedObjects>())
    , _deviceObjectPtr(&_owned->device)
    , _addressTablePtr(&_owned->addressTable)
    , _associationTablePtr(&_owned->associationTable)
    , _applicationProgramPtr(&_owned->applicationProgram)
    , _groupObjectTablePtr(&_owned->groupObjectTable)
#if KNX_SECURE_ENABLED
    , _securityObjectPtr(&_owned->securityObject)
#endif
    , _persistenceEnabled(false)
    , _initialized(false)
{
    registerCoreObjects();
}

InterfaceObjectManager::InterfaceObjectManager(
    DeviceObject& device,
    AddressTableObject& addressTable,
    AssociationTableObject& associationTable,
    ApplicationProgramObject& applicationProgram,
    GroupObjectTableObject& groupObjectTable
#if KNX_SECURE_ENABLED
    , SecurityInterfaceObject& security
#endif
    )
    : _deviceObjectPtr(&device)
    , _addressTablePtr(&addressTable)
    , _associationTablePtr(&associationTable)
    , _applicationProgramPtr(&applicationProgram)
    , _groupObjectTablePtr(&groupObjectTable)
#if KNX_SECURE_ENABLED
    , _securityObjectPtr(&security)
#endif
    , _persistenceEnabled(false)
    , _initialized(false)
{
    registerCoreObjects();
}

#if KNX_FEATURE_REFERENCE_OBJECTS
util::Result<void> InterfaceObjectManager::registerReferenceObject(GenericInterfaceObject& object) {
    for (auto& registered : _kernelObjects) {
        if (registered->objectType() == object.objectType()) {
            registered = &object;
            return util::Result<void>::ok();
        }
    }
    if (!appendObject(object)) {
        KNX_LOGE(TAG, "No room for interface object type %u (%u registered)",
                 static_cast<unsigned>(object.objectType().value()),
                 static_cast<unsigned>(_kernelObjects.size()));
        return util::Result<void>::err(util::ErrorCode::OutOfRange);
    }
    return util::Result<void>::ok();
}
#endif

util::Result<void> InterfaceObjectManager::init(bool enablePersistence,
                                               std::string_view persistenceNamespace,
                                               uint16_t schemaVersion) {
    if (_initialized) {
        KNX_LOGW(TAG, "Already initialized");
        return util::Result<void>::ok();
    }
    
    _persistenceEnabled = enablePersistence;
    
    if (_persistenceEnabled) {
        _persistence = lentPersistence();
        if (_persistence == nullptr) {
            _ownedPersistence = createPersistence();
            _persistence = _ownedPersistence.get();
        }
        if (!_persistence) {
            KNX_LOGE(TAG, "Persistence enabled but no backend is available");
            return util::ErrorCode::NotInitialized;
        }
        const std::string ns = persistenceNamespace.empty() ? "knx_objects" : std::string(persistenceNamespace);
        auto initRes = _persistence->init(ns);
        if (initRes.isError()) {
            KNX_LOGE(TAG, "Failed to initialize persistence");
            _persistence = nullptr;
            _ownedPersistence.reset();
            return initRes;
        }

        enforcePersistenceSchemaVersion(schemaVersion);
        _activeBank = readActivePersistenceBank();

        // The parameter image record is the one a save has to build.
        const size_t imageRecord = _applicationProgramPtr->hasParameterImage()
            ? _applicationProgramPtr->parameterImage().size() + ApplicationProgramObject::kParameterImageRecordOverhead
            : 0u;
        _recordScratch.reserve(std::max(kRecordScratchBytes, imageRecord));
        KNX_LOGD(TAG, "Persistence enabled");
    }
    
    _initialized = true;
    KNX_LOGD(TAG, "Interface object manager initialized");
    
    return util::Result<void>::ok();
}

void InterfaceObjectManager::enforcePersistenceSchemaVersion(uint16_t schemaVersion) {
    // Persisted commissioned state is a positional byte layout: the parameter
    // block is decoded in declaration order, and the interface-object blobs are
    // written back into properties without a length negotiation.  A firmware
    // update that inserts, removes or reorders anything therefore cannot safely
    // read what the previous firmware wrote — the bytes would land in the wrong
    // fields and the device would come up mis-parameterised with no error
    // anywhere.  Discarding is the only safe response; ETS re-downloads.
    std::vector<uint8_t> stored;
    const auto res = _persistence->loadById(kPersistenceSchemaVersionKeyId, stored);

    const auto writeCurrent = [&]() {
        const std::array<uint8_t, 3> bytes{
            static_cast<uint8_t>((schemaVersion >> 8) & 0xFFu),
            static_cast<uint8_t>(schemaVersion & 0xFFu),
            kPersistenceStackLayout};
        if (_persistence->saveById(kPersistenceSchemaVersionKeyId, bytes).isError()) {
            // Non-fatal, but worth shouting about: without the marker the next
            // boot cannot tell a layout change from a first boot.
            KNX_LOGE(TAG, "Failed to store persistence schema version %u",
                     static_cast<unsigned>(schemaVersion));
        }
    };

    if (res.error() == util::ErrorCode::NotFound) {
        // First boot in this namespace, or state written before versioning
        // existed.  Either way there is nothing trustworthy to keep: an
        // unversioned blob is exactly the case this guard exists to catch.
        // Storage that cannot tell whether it is empty is taken not to be.
        const auto empty = _persistence->isEmpty();
        if (empty.isError() || !empty.value()) {
            KNX_LOGW(TAG,
                     "Persisted state carries no schema version; discarding it "
                     "and starting at version %u",
                     static_cast<unsigned>(schemaVersion));
            eraseAllPersistence("unversioned state");
        }
        writeCurrent();
        return;
    }

    // Two octets: written before the stack's own layout had a number.
    if (res.isOk() && (stored.size() == 2u || (stored.size() == 3u && stored[2] != kPersistenceStackLayout))) {
        KNX_LOGW(TAG, "Persisted state was written with another storage layout of the stack; "
                      "discarding it. ETS must re-download.");
        eraseAllPersistence("stack layout change");
        writeCurrent();
        return;
    }

    if (res.isError() || stored.size() != 3u) {
        KNX_LOGW(TAG, "Persistence schema version unreadable; discarding stored state");
        eraseAllPersistence("unreadable schema version");
        writeCurrent();
        return;
    }

    const uint16_t storedVersion =
        static_cast<uint16_t>((static_cast<uint16_t>(stored[0]) << 8) | stored[1]);
    if (storedVersion == schemaVersion) {
        return;
    }

    KNX_LOGW(TAG,
             "Persisted state was written by schema version %u, this firmware uses %u; "
             "discarding it. ETS must re-download.",
             static_cast<unsigned>(storedVersion), static_cast<unsigned>(schemaVersion));
    eraseAllPersistence("schema version change");
    writeCurrent();
}

size_t InterfaceObjectManager::loadFromPersistence() {
    if (!_persistenceEnabled || !_persistence) {
        KNX_LOGW(TAG, "Persistence not enabled");
        return 0;
    }

    const size_t loaded = loadPersistedProperties(std::nullopt);

    // Whatever the other bank holds is a save that never reached its marker
    // switch (or the bank a completed save could not finish erasing). It is
    // never read, but it would be mixed into the next save's bank, so clear it.
    erasePersistenceBank(static_cast<uint8_t>(_activeBank ^ 1u));

    KNX_LOGD(TAG, "Loaded %zu properties from persistence bank %u", loaded,
             static_cast<unsigned>(_activeBank));
    return loaded;
}

size_t InterfaceObjectManager::loadObjectFromPersistence(InterfaceObjectType objectType) {
    if (!_persistenceEnabled || !_persistence) {
        return 0;
    }
    return loadPersistedProperties(objectType);
}

size_t InterfaceObjectManager::loadPersistedProperties(std::optional<InterfaceObjectType> only) {
    size_t loaded = 0;
    const InterfaceObjectInstance instance(1);

    auto loadProp = [&](uint16_t baseKeyId, InterfaceObjectType objectType, application::PropertyID propertyId) {
        if (only.has_value() && objectType != *only) {
            return;
        }
        uint16_t keyId = bankedKeyId(baseKeyId, _activeBank);
        std::vector<uint8_t> data;
        auto res = _persistence->loadById(keyId, data);
        if (res.error() == util::ErrorCode::NotFound) {
            if (const auto legacy = legacyPersistencePid(objectType, propertyId)) {
                const uint16_t legacyKeyId = bankedKeyId(makePersistenceKeyId(objectType, *legacy), _activeBank);
                res = _persistence->loadById(legacyKeyId, data);
                if (res.isOk()) {
                    keyId = legacyKeyId;
                    _legacyPersistenceKeys = true;
                }
            }
        }
        if (res.error() == util::ErrorCode::NotFound) {
            return;
        }
        if (res.isError()) {
            KNX_LOGW(TAG, "Failed to load keyId=0x%04x: %s", keyId, util::errorCodeToString(res.error()));
            return;
        }
        if (objectType == InterfaceObjectType::applicationProgram()
            && propertyId == static_cast<application::PropertyID>(AppProgramProperty::ProgramData)) {
            // A product without parameters has nothing to restore into.
            if (_applicationProgramPtr->hasParameterImage()) {
                _applicationProgramPtr->restoreParameterImageRecord(data);
                ++loaded;
            }
            return;
        }
        if (objectType == InterfaceObjectType::groupObjectTable()) {
            // What the tool wrote: read back the same, and applied again.
            _groupObjectTablePtr->restoreLoadSegment(data);
            ++loaded;
            return;
        }
        const auto writeResult = writeProperty(objectType, instance, propertyId, 1, data);
        if (writeResult.isError()) {
            KNX_LOGW(TAG, "Loaded keyId=0x%04x but property write failed: %s", keyId,
                     util::errorCodeToString(writeResult.error()));
            return;
        }
        if (objectType == InterfaceObjectType::addressTable()) {
            _addressTablePtr->updateLoadSegment();
        }
        KNX_LOGD(TAG,
                 "Restored persistence objectType=0x%02X propertyId=0x%02X bytes=%zu data=%s",
                 static_cast<unsigned>(objectType.value()),
                 static_cast<unsigned>(static_cast<uint8_t>(propertyId)),
                 data.size(),
                 knx::util::formatHexBytes(data).c_str());
        ++loaded;
    };

    forEachPersistedProperty(loadProp);
#if KNX_FEATURE_PRODUCT_INTERFACE_OBJECTS
    if (!only.has_value()) {
        forEachProductProperty(productObjects(), [&](uint16_t baseKeyId, const KernelBinding& binding,
                                                     const PropertyHandler& handler) {
            const uint16_t keyId = bankedKeyId(baseKeyId, _activeBank);
            std::vector<uint8_t> data;
            auto res = _persistence->loadById(keyId, data);
            if (res.isOk()) {
                res = writeFromStorage(binding, handler, data);
            }
            if (res.isOk()) {
                ++loaded;
            } else if (res.error() != util::ErrorCode::NotFound) {
                KNX_LOGW(TAG, "Property of a product's object not restored, keyId=0x%04x: %s", keyId,
                         util::errorCodeToString(res.error()));
            }
        });
    }
#endif
    return loaded;
}

std::span<const uint16_t> InterfaceObjectManager::bankedRecordKeys() {
#if KNX_FEATURE_COUPLER
    static constexpr std::array<uint16_t, 1> kKeys{kRouterFilterTableKeyId};
#else
    static constexpr std::array<uint16_t, 0> kKeys{};
#endif
    static_assert(kKeys.size() == kBankedRecordCount);
    return std::span<const uint16_t>(kKeys.data(), kKeys.size());
}

void InterfaceObjectManager::setBankedRecordSource(uint16_t keyId, BankedRecordSource source) {
    const auto keys = bankedRecordKeys();
    for (size_t i = 0; i < keys.size(); ++i) {
        if (keys[i] == keyId) {
            _bankedRecordSources[i] = std::move(source);
            return;
        }
    }
    KNX_LOGE(TAG, "No banked record 0x%04X", static_cast<unsigned>(keyId));
}

std::optional<std::vector<uint8_t>> InterfaceObjectManager::loadBankedRecord(uint16_t keyId) {
    std::vector<uint8_t> data;
    if (!_persistenceEnabled || !_persistence) {
        return data;
    }
    const auto res = _persistence->loadById(bankedKeyId(keyId, _activeBank), data);
    if (res.isError()) {
        if (res.error() != util::ErrorCode::NotFound) {
            KNX_LOGW(TAG, "Failed to load keyId=0x%04x: %s", keyId, util::errorCodeToString(res.error()));
            return std::nullopt;
        }
        data.clear();
    }
    return data;
}

uint8_t InterfaceObjectManager::readActivePersistenceBank() {
    std::vector<uint8_t> stored;
    if (_persistence->loadById(kPersistenceBankMarkerKeyId, stored).isOk() &&
        stored.size() == 1u && stored[0] <= 1u) {
        return stored[0];
    }
    // No marker: state written before banks existed, which is bank 0.
    return 0u;
}

void InterfaceObjectManager::erasePersistenceBank(uint8_t bank) {
    size_t failed = 0;
    const auto erase = [&](uint16_t baseKeyId) {
        const auto erased = _persistence->eraseById(bankedKeyId(baseKeyId, bank));
        if (erased.isError() && erased.error() != util::ErrorCode::NotFound) {
            ++failed;
        }
    };
    forEachPersistedProperty([&](uint16_t baseKeyId, InterfaceObjectType, application::PropertyID) {
        erase(baseKeyId);
    });
#if KNX_FEATURE_PRODUCT_INTERFACE_OBJECTS
    forEachProductProperty(productObjects(),
                           [&](uint16_t baseKeyId, const KernelBinding&, const PropertyHandler&) { erase(baseKeyId); });
#endif
    for (const uint16_t keyId : bankedRecordKeys()) {
        erase(keyId);
    }
    if (_legacyPersistenceKeys) {
        for (uint8_t pid = kAppProgramLegacyPidFirst; pid <= kAppProgramLegacyPidLast; ++pid) {
            erase(makePersistenceKeyId(InterfaceObjectType::applicationProgram(),
                                       static_cast<application::PropertyID>(pid)));
        }
    }
    if (failed != 0u) {
        KNX_LOGW(TAG, "Could not erase %zu key(s) of persistence bank %u", failed, static_cast<unsigned>(bank));
    }
}

bool InterfaceObjectManager::keptAcrossErase(uint16_t keyId) {
    if (keyId >= kProductKeyIdFirst && keyId <= kProductKeyIdLast) {
        return true;
    }
#if KNX_SECURE_ENABLED
    if (keyId == kSendingSequenceCeilingKeyId) {
        return true;
    }
#endif
    return false;
}

void InterfaceObjectManager::eraseAllPersistence(const char* reason) {
    // Read what is kept, erase everything, write it back. This runs only at
    // start-up, before the heap is locked, and only when the stored layout
    // is unknown or older. A power loss between the erase and the write-back
    // loses the kept records; the schema version is written after this, so
    // the next start finds no version and comes here again, with less to keep.
    struct KeptRecord {
        uint16_t keyId;
        std::vector<uint8_t> data;
    };
    std::vector<KeptRecord> kept;
    const auto keep = [&](uint16_t keyId) {
        std::vector<uint8_t> data;
        if (_persistence->loadById(keyId, data).isOk()) {
            kept.push_back(KeptRecord{keyId, std::move(data)});
        }
    };
    for (uint32_t keyId = kProductKeyIdFirst; keyId <= kProductKeyIdLast; ++keyId) {
        if (const auto exists = _persistence->existsById(static_cast<uint16_t>(keyId));
            exists.isOk() && exists.value()) {
            keep(static_cast<uint16_t>(keyId));
        }
    }
#if KNX_SECURE_ENABLED
    keep(kSendingSequenceCeilingKeyId);
#endif

    const auto erased = _persistence->eraseAll();
    if (erased.isError()) {
        KNX_LOGE(TAG, "Discarding persisted state (%s) failed: %s", reason,
                 util::errorCodeToString(erased.error()));
    }
    for (const auto& record : kept) {
        if (const auto saved = _persistence->saveById(record.keyId, record.data); saved.isError()) {
            KNX_LOGE(TAG, "Record 0x%04X lost while discarding persisted state: %s",
                     static_cast<unsigned>(record.keyId), util::errorCodeToString(saved.error()));
        }
    }
    if (!kept.empty()) {
        KNX_LOGI(TAG, "Kept %zu record(s) across the discard", kept.size());
    }
}

util::Result<size_t> InterfaceObjectManager::saveToPersistence() {
    if (!_persistenceEnabled || !_persistence) {
        KNX_LOGW(TAG, "Persistence not enabled");
        return util::ErrorCode::NotInitialized;
    }

    size_t saved = 0;
    const InterfaceObjectInstance instance(1);

#if KNX_SECURE_ENABLED
    // Blob-backed array properties of the Security Interface Object, i.e. the
    // ones whose whole value has to be persisted rather than element 1 of it.
    auto securityBlobProperty =
        [](application::PropertyID propertyId) -> std::optional<SecurityProperty> {
        static const SecurityProperty kBlobProperties[] = {
            SecurityProperty::P2PKeyTable,
            SecurityProperty::GroupKeyTable,
            SecurityProperty::SecurityIndividualAddressTable,
            SecurityProperty::ZoneKeyTable,
            SecurityProperty::GoSecurityFlags,
        };
        for (const auto property : kBlobProperties) {
            if (static_cast<uint8_t>(property) == static_cast<uint8_t>(propertyId)) {
                return property;
            }
        }
        return std::nullopt;
    };
#endif

    // The state is walked once to compare it with the active bank. Unchanged,
    // it is not written at all; one changed record is written in place, which
    // every backend that can compare does atomically, so a power cut leaves
    // the previous state or the new one (see ObjectPersistence::matchesById()).
    //
    // Anything more goes, whole, into the inactive bank; the marker switch at
    // the end makes it current in one write (see kPersistenceBankMarkerKeyId).
    // Writing each property over its live copy, as this used to, meant a reset
    // part-way through a save booted with a mixture of two downloads, e.g. a
    // new address table against the old association table.
    enum class Pass : uint8_t { Compare, InPlace, NewBank };
    Pass pass = Pass::Compare;
    size_t changed = 0;       // found by Pass::Compare, which stops counting at two
    uint16_t changedKey = 0;  // the last of them
    constexpr size_t kUseNewBank = 2;
    const uint8_t nextBank = static_cast<uint8_t>(_activeBank ^ 1u);
    bool bankComplete = true;

    // One copy of the write path for every record: @p readable is whether
    // there was a value to save, @p data the record. A record is saved from
    // where its value already is (a table's own storage, a string, a blob, a
    // property read on the stack), so a save needs no buffer as large as the
    // largest record; _recordScratch takes only what has to be built.
    auto saveRecord = [&](uint16_t baseKeyId, bool readable, std::span<const uint8_t> data) {
        if (pass == Pass::Compare) {
            // What cannot be read now keeps its stored record: no change.
            if (!readable || changed >= kUseNewBank) {
                return;
            }
            const uint16_t activeKeyId = bankedKeyId(baseKeyId, _activeBank);
            const auto differs = data.empty() ? _persistence->existsById(activeKeyId)
                                              : _persistence->matchesById(activeKeyId, data);
            if (differs.isError()) {
                changed = kUseNewBank;  // a backend that cannot compare, or a read that failed
            } else if (differs.value() == data.empty()) {
                ++changed;
                changedKey = baseKeyId;
            }
            return;
        }
        if (pass == Pass::InPlace && baseKeyId != changedKey) {
            return;
        }

        const uint16_t keyId = bankedKeyId(baseKeyId, pass == Pass::InPlace ? _activeBank : nextBank);
        if (!readable) {
            // Nothing readable now (an object this device does not have, say).
            // The old bank is about to be dropped, so carry its copy across
            // rather than lose it. Only a single-element property read can
            // fail, so the copy fits the scratch (see kRecordScratchBytes).
            _recordScratch.clear();
            if (_persistence->loadById(bankedKeyId(baseKeyId, _activeBank), _recordScratch).isError()) {
                _recordScratch.clear();
            }
            data = _recordScratch;
        }

        // Avoid saving empty blobs for NVS safety; erase instead. An erase
        // that fails leaves whatever the bank held before, which the marker
        // switch would then make current, so it fails the bank like a write.
        if (data.empty()) {
            const auto erased = _persistence->eraseById(keyId);
            if (erased.isError() && erased.error() != util::ErrorCode::NotFound) {
                KNX_LOGW(TAG, "Failed to erase keyId=0x%04x: %s", keyId, util::errorCodeToString(erased.error()));
                bankComplete = false;
            }
            return;
        }

        const auto res = _persistence->saveById(keyId, data);
        if (res.isError()) {
            KNX_LOGW(TAG, "Failed to save keyId=0x%04x: %s", keyId, util::errorCodeToString(res.error()));
            bankComplete = false;
            return;
        }
        ++saved;
    };

    auto saveProp = [&](InterfaceObjectType objectType, application::PropertyID propertyId,
                        std::span<const uint8_t> data) {
        saveRecord(makePersistenceKeyId(objectType, propertyId), true, data);
    };

    auto savePropViaManager = [&](InterfaceObjectType objectType, application::PropertyID propertyId) {
        application::PropertyServiceDataBuffer value;
        const auto res = readProperty(objectType, instance, propertyId, 1, 1, value);
        saveRecord(makePersistenceKeyId(objectType, propertyId), res.isOk(),
                   std::span<const uint8_t>(value.data(), value.size()));
    };

    const auto saveProperty = [&](uint16_t, InterfaceObjectType objectType, application::PropertyID propertyId) {
        {

#if KNX_SECURE_ENABLED
            // The Security Interface Object's key tables are variable-length
            // arrays held as one blob. savePropViaManager reads a *single*
            // element, which would store only the first 18-octet entry of an
            // 8-entry group key table and silently drop the rest, so save the
            // array whole and let the restore write it back at index 1.
            if (objectType == InterfaceObjectType::security() && _securityObjectPtr != nullptr) {
                if (const auto property = securityBlobProperty(propertyId)) {
                    // An empty table is a real state, not a skip: ETS
                    // erases these on Unload/StartLoading, and leaving the
                    // previous download's keys in NVS would resurrect them
                    // at the next boot. An empty record makes saveRecord
                    // erase the stored copy instead.
                    saveProp(objectType, propertyId, _securityObjectPtr->tableData(*property));
                    return;
                }
            }
#endif

            // The tables as PID_TABLE reads them (2 and 4 octets per entry,
            // big-endian), from their load segments.
            if (objectType == InterfaceObjectType::addressTable() &&
                propertyId == static_cast<application::PropertyID>(AddressTableProperty::TableData)) {
                saveProp(objectType, propertyId, _addressTablePtr->persistenceRecord());
                return;
            }

            if (objectType == InterfaceObjectType::associationTable() &&
                propertyId == static_cast<application::PropertyID>(AssociationTableProperty::TableData)) {
                saveProp(objectType, propertyId, _associationTablePtr->persistenceRecord());
                return;
            }

            if (objectType == InterfaceObjectType::groupObjectTable()) {
                saveProp(objectType, propertyId, _groupObjectTablePtr->persistenceRecord());
                return;
            }

            if (objectType == InterfaceObjectType::applicationProgram()) {
                if (propertyId == static_cast<application::PropertyID>(AppProgramProperty::ProgramData)) {
                    // The parameter image is stored with its layout
                    // fingerprint, not as the bare property value. A product
                    // without parameters stores nothing, and the empty record
                    // erases what an earlier firmware left.
                    _recordScratch.clear();
                    if (_applicationProgramPtr->hasParameterImage()) {
                        _applicationProgramPtr->appendParameterImageRecord(_recordScratch);
                    }
                    saveProp(objectType, propertyId, _recordScratch);
                    return;
                }
            }

            savePropViaManager(objectType, propertyId);
        }
    };

    const auto walk = [&](Pass which) {
        pass = which;
        forEachPersistedProperty(saveProperty);
#if KNX_FEATURE_PRODUCT_INTERFACE_OBJECTS
        forEachProductProperty(productObjects(), [&](uint16_t baseKeyId, const KernelBinding& binding,
                                                     const PropertyHandler& handler) {
            const bool readable = readForStorage(binding, handler, _recordScratch).isOk();
            saveRecord(baseKeyId, readable, _recordScratch);
        });
#endif
        const auto recordKeys = bankedRecordKeys();
        for (size_t i = 0; i < recordKeys.size(); ++i) {
            // Without an owner yet the stored record is carried over.
            std::vector<uint8_t> data;
            const bool readable = static_cast<bool>(_bankedRecordSources[i]);
            if (readable) {
                _bankedRecordSources[i](data);
            }
            saveRecord(recordKeys[i], readable, data);
        }
    };

    // Records under the old PIDs move to their new ones with a whole save.
    if (!_legacyPersistenceKeys) {
        walk(Pass::Compare);
        if (changed == 0u) {
            KNX_LOGD(TAG, "Persistent state unchanged");
            return saved;
        }
        if (changed < kUseNewBank) {
            walk(Pass::InPlace);
            if (!bankComplete) {
                return util::ErrorCode::StorageError;
            }
            KNX_LOGI(TAG, "Saved keyId=0x%04x in place", static_cast<unsigned>(changedKey));
            return saved;
        }
    }

    walk(Pass::NewBank);
    if (!bankComplete) {
        // The marker still names the old bank, so the device keeps booting
        // with the previous complete state; the partial bank is cleared at the
        // next load.
        KNX_LOGE(TAG, "Saving to persistence bank %u failed; keeping bank %u",
                 static_cast<unsigned>(nextBank), static_cast<unsigned>(_activeBank));
        return util::ErrorCode::StorageError;
    }

    // The switch: one key, one commit.
    const std::array<uint8_t, 1> marker{nextBank};
    if (_persistence->saveById(kPersistenceBankMarkerKeyId, marker).isError()) {
        KNX_LOGE(TAG, "Failed to switch persistence bank marker to %u; keeping bank %u",
                 static_cast<unsigned>(nextBank), static_cast<unsigned>(_activeBank));
        return util::ErrorCode::StorageError;
    }
    const uint8_t previousBank = _activeBank;
    _activeBank = nextBank;
    erasePersistenceBank(previousBank);
    // The bank that held keys under the old PIDs is gone.
    _legacyPersistenceKeys = false;

    KNX_LOGI(TAG, "Saved %zu properties to persistence bank %u", saved, static_cast<unsigned>(_activeBank));
    return saved;
}

#if KNX_SECURE_ENABLED
namespace {

std::array<uint8_t, 6> encodeSequence48(uint64_t value)
{
    std::array<uint8_t, 6> encoded{};
    for (size_t i = 0; i < encoded.size(); ++i) {
        encoded[i] = static_cast<uint8_t>((value >> (8u * (encoded.size() - 1u - i))) & 0xFFu);
    }
    return encoded;
}

std::optional<uint64_t> decodeSequence48(const std::vector<uint8_t>& stored)
{
    if (stored.size() != 6u) {
        return std::nullopt;
    }
    uint64_t value = 0;
    for (const uint8_t octet : stored) {
        value = (value << 8) | octet;
    }
    return value;
}

}  // namespace

size_t InterfaceObjectManager::saveSecuritySequenceState() {
    if (!_persistenceEnabled || !_persistence || _securityObjectPtr == nullptr) {
        return 0;
    }

    size_t saved = 0;

    // Each record is written only when it changed. The flag is taken (read and
    // cleared) before the write, so a number accepted meanwhile marks it again
    // for the next checkpoint, and a failed write marks it back.

    // The per-partner numbers live in the array property itself (the Security
    // Interface Object writes them through on every accepted telegram), so
    // storing that one blob stores all of them.
    // Written in place in the active bank: it is the same property the last
    // full save stored, only with newer sequence numbers.
    if (_securityObjectPtr->takePeerSequencesDirty()) {
        const uint16_t tableKeyId = bankedKeyId(
            makePersistenceKeyId(InterfaceObjectType::security(),
                                 static_cast<application::PropertyID>(SecurityProperty::SecurityIndividualAddressTable)),
            _activeBank);
        if (const auto table = _securityObjectPtr->tableData(
                SecurityProperty::SecurityIndividualAddressTable);
            !table.empty()) {
            if (const auto res = _persistence->saveById(tableKeyId, table); res.isOk()) {
                ++saved;
            } else {
                KNX_LOGW(TAG, "Failed to checkpoint the Security Individual Address Table: %s",
                         util::errorCodeToString(res.error()));
                _securityObjectPtr->markPeerSequencesDirty();
            }
        }
    }

    if (_securityObjectPtr->takeToolAccessSequenceDirty()) {
        const auto encoded = encodeSequence48(_securityObjectPtr->getToolAccessSequence());
        if (const auto res = _persistence->saveById(kToolAccessSequenceKeyId, encoded); res.isOk()) {
            ++saved;
        } else {
            KNX_LOGW(TAG, "Failed to checkpoint the Sequence Number for Tool Access: %s",
                     util::errorCodeToString(res.error()));
            _securityObjectPtr->markToolAccessSequenceDirty();
        }
    }

    KNX_LOGD(TAG, "Checkpointed Data Secure sequence state (%zu record(s))", saved);
    return saved;
}

void InterfaceObjectManager::saveSecurityFailureLog() {
    if (!_persistenceEnabled || !_persistence || _securityObjectPtr == nullptr
        || !_securityObjectPtr->failureLogDirty()) {
        return;
    }
    SecurityFailureLog::Record buffer;
    const auto record = _securityObjectPtr->takeFailureLogRecord(buffer);
    if (const auto res = _persistence->saveById(kSecurityFailureLogKeyId, record); res.isError()) {
        KNX_LOGW(TAG, "Failed to store the security failures log: %s", util::errorCodeToString(res.error()));
        _securityObjectPtr->markFailureLogDirty();
    }
}

util::Result<void> InterfaceObjectManager::saveSendingSequenceCeiling(uint64_t ceiling) {
    if (!_persistenceEnabled || !_persistence) {
        return util::ErrorCode::NotInitialized;
    }
    const auto encoded = encodeSequence48(ceiling);
    const auto res = _persistence->saveById(kSendingSequenceCeilingKeyId, encoded);
    if (res.isError()) {
        KNX_LOGW(TAG, "Failed to store the sending sequence ceiling: %s",
                 util::errorCodeToString(res.error()));
    }
    return res;
}

bool InterfaceObjectManager::loadSecuritySequenceState() {
    if (!_persistenceEnabled || !_persistence || _securityObjectPtr == nullptr) {
        return false;
    }

    bool found = false;
    std::vector<uint8_t> stored;

    if (_persistence->loadById(kToolAccessSequenceKeyId, stored).isOk()) {
        if (const auto sequence = decodeSequence48(stored)) {
            // Never move the window backwards: a value already accepted this
            // session outranks whatever the last checkpoint managed to store.
            if (*sequence > _securityObjectPtr->getToolAccessSequence()) {
                _securityObjectPtr->setToolAccessSequence(*sequence);
            }
            // What was just loaded is what is stored: nothing is owed.
            (void)_securityObjectPtr->takeToolAccessSequenceDirty();
            found = true;
        }
    }

    stored.clear();
    if (_persistence->loadById(kSendingSequenceCeilingKeyId, stored).isOk()) {
        if (const auto ceiling = decodeSequence48(stored)) {
            _securityObjectPtr->restoreSendingReserveCeiling(*ceiling);
            found = true;
        }
    } else {
        // No ceiling stored (a device that never sent secured, or state from a
        // firmware before the record existed): reserve from the restored
        // counter on the first send.
        _securityObjectPtr->restoreSendingReserveCeiling(0u);
    }

    stored.clear();
    if (_persistence->loadById(kSecurityFailureLogKeyId, stored).isOk()) {
        found = _securityObjectPtr->restoreFailureLog(stored) || found;
    }
    return found;
}
#endif  // KNX_SECURE_ENABLED

util::Result<void> InterfaceObjectManager::saveAuthorizationKeyTable(std::span<const uint8_t> record) {
    if (!_persistenceEnabled || !_persistence) {
        return util::ErrorCode::NotInitialized;
    }
    if (record.empty()) {
        const auto erased = _persistence->eraseById(kAuthorizationKeyTableKeyId);
        if (erased.error() == util::ErrorCode::NotFound) {
            return util::Result<void>::ok();
        }
        return erased;
    }
    return _persistence->saveById(kAuthorizationKeyTableKeyId, record);
}

std::vector<uint8_t> InterfaceObjectManager::loadAuthorizationKeyTable() {
    std::vector<uint8_t> stored;
    if (!_persistenceEnabled || !_persistence ||
        _persistence->loadById(kAuthorizationKeyTableKeyId, stored).isError()) {
        stored.clear();
    }
    return stored;
}

util::Result<void> InterfaceObjectManager::readProperty(
    InterfaceObjectType objectType,
    InterfaceObjectInstance objectInstance,
    application::PropertyID propertyId,
    uint16_t startIndex,
    uint8_t elementCount,
    application::PropertyServiceDataBuffer& value)
{
    const auto* object = resolveObject(objectType, objectInstance);
    if (!object) {
        return util::ErrorCode::InvalidAddress;
    }
    return readObject(*object, propertyId, startIndex, elementCount, value);
}

util::Result<void> InterfaceObjectManager::readObject(const InterfaceObject& object,
                                                      application::PropertyID propertyId, uint16_t startIndex,
                                                      uint8_t elementCount,
                                                      application::PropertyServiceDataBuffer& value)
{
    // KNX uses 1-based indexing for property elements; index 0 is the array's
    // current element count, handled below once the property is known to exist.
    if (elementCount == 0) {
        return util::ErrorCode::InvalidParameter;
    }

    const auto binding = object.kernelBinding();
    if (!binding.handlers || binding.handlerCount == 0) {
        return util::ErrorCode::OperationNotSupported;
    }

    // 03/03/07 §3.4.4.1: start_index 0 reads "the current number of elements of
    // the Property Value array", answered as one 2-octet element. ETS asks this
    // before downloading a table, to find out how much of it is in use.
    if (startIndex == 0) {
        const auto current = ::knx::objects::propertyElementCount(binding.handlers,
                                                                  binding.handlerCount,
                                                                  binding.context,
                                                                  propertyId);
        if (current.isError()) {
            return mapKernelResult(util::Result<void>::err(current.error()), AccessType::Read);
        }
        value.resize(2);
        value[0] = static_cast<uint8_t>((current.value() >> 8) & 0xFFu);
        value[1] = static_cast<uint8_t>(current.value() & 0xFFu);
        return util::Result<void>::ok();
    }

    const auto res = ::knx::objects::readProperty(binding.handlers,
                                                  binding.handlerCount,
                                                  binding.context,
                                                  propertyId,
                                                  startIndex,
                                                  elementCount,
                                                  value);
    return mapKernelResult(res, AccessType::Read);
}

util::Result<void> InterfaceObjectManager::writeProperty(
    InterfaceObjectType objectType,
    InterfaceObjectInstance objectInstance,
    application::PropertyID propertyId,
    uint16_t startIndex,
    std::span<const uint8_t> value)
{
    const auto* object = resolveObject(objectType, objectInstance);
    if (!object) {
        return util::ErrorCode::InvalidAddress;
    }
    return writeObject(*object, propertyId, startIndex, value);
}

util::Result<void> InterfaceObjectManager::writeObject(const InterfaceObject& object,
                                                       application::PropertyID propertyId, uint16_t startIndex,
                                                       std::span<const uint8_t> value)
{
    // Device Object policy: SubnetAddress/DeviceAddress writes must go through
    // the explicit programming-mode gated API.
    if (object.objectType() == InterfaceObjectType::device() &&
        (propertyId == static_cast<application::PropertyID>(DeviceProperty::SubnetAddress) ||
         propertyId == static_cast<application::PropertyID>(DeviceProperty::DeviceAddress))) {
        // Scalar properties: only allow writing the first element.
        if (startIndex != 1) {
            return util::ErrorCode::InvalidParameter;
        }
        if (value.empty()) {
            return util::ErrorCode::InvalidParameter;
        }
        const uint16_t current = _deviceObjectPtr->readIndividualAddress().raw;
        uint16_t updated = current;
        if (propertyId == static_cast<application::PropertyID>(DeviceProperty::SubnetAddress)) {
            updated = static_cast<uint16_t>((value[0] << 8) | (current & 0x00FFu));
        } else {
            updated = static_cast<uint16_t>((current & 0xFF00u) | value[0]);
        }
        // PID_SUBNET_ADDRESS / PID_DEVICE_ADDRESS via property service (and the
        // persistence restore that replays these writes at boot) are not gated
        // on programming mode — that gate applies only to the A_IndividualAddress_Write
        // management service. See DeviceObject::applyIndividualAddress.
        if (_deviceObjectPtr->applyIndividualAddress(IndividualAddress(updated)).isError()) {
            return util::ErrorCode::InvalidParameter;
        }
        return util::Result<void>::ok();
    }

    const auto binding = object.kernelBinding();
    if (!binding.handlers || binding.handlerCount == 0) {
        return util::ErrorCode::OperationNotSupported;
    }

    // A write to array element 0 sets the current number of elements rather
    // than any element's value — how a Management Client shortens or clears a
    // table (03/05/01: "If the current length is set to 0 …"). ETS does this to
    // the Security Individual Address Table before re-downloading it.
    if (startIndex == 0) {
        if (value.size() != 2u) {
            return util::ErrorCode::InvalidParameter;
        }
        const uint16_t requested = static_cast<uint16_t>((value[0] << 8) | value[1]);
        const auto res = ::knx::objects::resizeProperty(binding.handlers,
                                                        binding.handlerCount,
                                                        binding.context,
                                                        propertyId,
                                                        requested);
        return mapKernelResult(res, AccessType::Write);
    }

    const auto res = ::knx::objects::writeProperty(binding.handlers,
                                                   binding.handlerCount,
                                                   binding.context,
                                                   propertyId,
                                                   startIndex,
                                                   value);
    return mapKernelResult(res, AccessType::Write);
}

util::Result<void> InterfaceObjectManager::describeProperty(
    InterfaceObjectType objectType,
    InterfaceObjectInstance objectInstance,
    application::PropertyID propertyId,
    uint16_t propertyIndex,
    PropertyDescription& description) const
{
    const auto* object = resolveObject(objectType, objectInstance);
    if (!object) {
        return util::ErrorCode::InvalidAddress;
    }
    return describeObject(*object, propertyId, propertyIndex, description);
}

util::Result<void> InterfaceObjectManager::describeObject(const InterfaceObject& object,
                                                          application::PropertyID propertyId,
                                                          uint16_t propertyIndex,
                                                          PropertyDescription& description) const
{
    // The handler table is the declaration: a property exists, and has the
    // type, size and access it has, because its handler says so. There is no
    // second list to consult.
    const auto binding = object.kernelBinding();
    if (!binding.handlers || binding.handlerCount == 0) {
        return util::ErrorCode::OperationNotSupported;
    }

    const auto res = ::knx::objects::describeProperty(binding.handlers,
                                                      binding.handlerCount,
                                                      propertyId,
                                                      propertyIndex,
                                                      description);
    if (res.isError()) {
        return util::ErrorCode::NotFound;
    }
    auto levels = propertyAccessLevels(object.objectType(), description.id, canWrite(description.capability));
#if KNX_FEATURE_PRODUCT_INTERFACE_OBJECTS
    if (asProductObject(object) != nullptr) {
        const auto* handler = findHandler(binding.handlers, binding.handlerCount, description.id);
        levels = canWrite(description.capability) ? handler->levels : handler->levels.withoutWrite();
    }
#endif
    description.readLevel = levels.read();
    description.writeLevel = levels.write();
    return util::Result<void>::ok();
}

uint8_t InterfaceObjectManager::getObjectCount(InterfaceObjectType objectType) const {
    return static_cast<uint8_t>(std::count_if(_kernelObjects.begin(), _kernelObjects.end(), [&](const auto* object) {
        return object->objectType() == objectType;
    }));
}

bool InterfaceObjectManager::hasObjectType(InterfaceObjectType objectType) const {
    return findObject(objectType, 1).has_value();
}

} // namespace objects
} // namespace knx
