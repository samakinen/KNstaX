// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file group_object.hpp
 * @brief Group object - represents a KNX group data point
 */

#pragma once

#include "knx/types.hpp"
#include "knx/application/dpt.hpp"
#include "knx/config.hpp"
#include "knx/util/fixed_vector.hpp"
#include "knx/util/inplace_function.hpp"
#include "knx/util/lendable_array.hpp"
#include "knx/util/result.hpp"
#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace knx {
namespace application {

/**
 * @brief Per-object outbound transmit policy.
 *
 * Standard KNX sensor-channel behaviour, evaluated in the publish path:
 *  - send-on-change: suppress a publish whose value has not moved by at least
 *    `changeThreshold` (engineering units) from the last transmitted value;
 *  - cyclic/heartbeat: re-send the current value every `cyclicIntervalMs` even
 *    when unchanged, so receivers can detect liveness. It begins with the first
 *    publish, or without one when the object is given a value to hold
 *    (`setValue()` of a product, BusAccessUnit::holdGroupObjectValue());
 *  - per-object floor: never send the same object more often than
 *    `minIntervalMs` apart (defers, keeping the latest value).
 *
 * The all-zero default is inert: every publish is sent immediately, matching the
 * pre-policy behaviour. Applies only to transmit (`transmit == true`) objects
 * and never to read responses.
 */
struct GroupObjectTransmitPolicy {
    bool     onChangeEnabled{false}; ///< true: suppress sub-threshold updates.
#if KNX_FEATURE_DPT_FLOAT
    double   changeThreshold{0.0};   ///< Engineering-unit delta counted as a change
                                     ///< (<= 0 with onChangeEnabled means any change).
#else
    /// Delta, in units of the integer datapoint value, counted as a change (0
    /// with onChangeEnabled means any change). An integer: a build without the
    /// floating point datapoint family (KNX_DPT_FLOAT) links no double
    /// arithmetic, and has no float-valued object to give a fraction to.
    uint32_t changeThreshold{0};
#endif
    uint32_t cyclicIntervalMs{0};    ///< Heartbeat period; 0 = no cyclic send.
    uint32_t minIntervalMs{0};       ///< Minimum spacing between sends; 0 = none.
};

/**
 * @brief Decision returned by GroupObject::decidePublish for a pending publish.
 */
enum class PublishDecision {
    Send,      ///< Transmit now (subject to any global rate limiter).
    Defer,     ///< Meaningful, but too soon — retry from the loop pump (coalesced).
    Suppress,  ///< Sub-threshold change — drop this publish.
};

/// Octets of one group object value on their way between tasks.
using RawValueBuffer = util::FixedVector<uint8_t, config::MAX_GROUP_OBJECT_PAYLOAD_BYTES>;

/**
 * @brief KNX group object communication flags.
 *
 * The six flags below are the ones ETS shows on a communication object, and
 * they are the ones encoded in the Group Object Descriptor (KNX 03/05/01
 * §4.12.5.2.4.1, Table 52 — Group Object Table Realisation Type 7, which is
 * what this stack implements for mask 07B0).
 *
 * They are enforced behaviour, not documentation: the inbound dispatch path
 * consults them before touching an object's value or answering a read.
 */
struct GroupObjectFlags {
    /// Communication enable (C).  Master gate — when false the object is
    /// disconnected from the bus entirely, in both directions, regardless of
    /// every other flag.  ETS uses this to switch a channel off.
    bool communication{true};

    /// Read enable (R).  The device answers A_GroupValue_Read for this object.
    bool read{false};

    /// Write enable (W).  An inbound A_GroupValue_Write updates the value.
    bool write{false};

    /// Transmit enable (T).  The device may send this object on the bus.
    bool transmit{false};

    /// Response-Update enable (U).  An inbound A_GroupValue_Response — someone
    /// else's answer to a read — updates the value.  Distinct from W: an
    /// object can accept commands but ignore other devices' responses.
    bool update{false};

    /// Value Read on Initialisation (I).  After reset the device issues an
    /// A_GroupValue_Read to refresh this object.  System B feature; the spec
    /// warns it multiplies bus load after a whole-installation restart, so it
    /// stays off unless the product asks for it.
    bool readOnInit{false};

    /// Transmission priority for telegrams this object sends.
    Priority priority{Priority::Low};
};

/**
 * @brief Group object configuration
 */
struct GroupObjectConfig {
    GroupAddress address;      // Group address
    DptDescriptor dpt{};       // Datapoint type: number and format, e.g. dpt::Switch::descriptor
    GroupObjectFlags flags{};  // KNX communication flags (C/R/W/T/U/I + priority)
    GroupObjectTransmitPolicy transmitPolicy{}; // Send-on-change / cyclic / min-interval
};

/**
 * @brief Encode a value size in octets as a Table 53 "Value Field Type" code.
 *
 * Sub-octet datapoints use codes 0..6 (1..7 bits) and are produced by
 * valueFieldTypeForBits(); this overload covers the octet-sized entries.
 * Returns 0xFF for sizes the table cannot express.
 */
constexpr uint8_t valueFieldTypeForOctets(size_t octets) noexcept {
    switch (octets) {
        case 1:  return 7;
        case 2:  return 8;
        case 3:  return 9;
        case 4:  return 10;
        case 5:  return 15;
        case 6:  return 11;
        case 7:  return 16;
        case 8:  return 12;
        case 9:  return 17;
        case 10: return 13;
        case 11: return 18;
        case 12: return 19;
        case 13: return 20;
        case 14: return 14;
        case 15: return 21;
        case 16: return 22;
        default: break;
    }
    // From 17 octets the table is sequential: code = octets + 6, up to 248
    // octets (code 254).  Code 255 is the single out-of-sequence entry.
    if (octets >= 17 && octets <= 248) {
        return static_cast<uint8_t>(octets + 6u);
    }
    if (octets == 252) {
        return 255;
    }
    return 0xFFu;
}

/// Encode a 1..7 bit datapoint width as a Table 53 Value Field Type code.
constexpr uint8_t valueFieldTypeForBits(size_t bits) noexcept {
    return (bits >= 1 && bits <= 7) ? static_cast<uint8_t>(bits - 1u) : 0xFFu;
}

/**
 * @brief Build the 16-bit Group Object Descriptor of KNX 03/05/01 Table 52.
 *
 * Bit layout (MSB first): Response-Update, Transmit, Read-on-init, Write,
 * Read, Communication, 2-bit priority, then the 8-bit Value Field Type.
 */
constexpr uint16_t encodeGroupObjectDescriptor(const GroupObjectFlags& flags,
                                               uint8_t valueFieldType) noexcept {
    uint16_t descriptor = 0u;
    if (flags.update)        descriptor |= 0x8000u;
    if (flags.transmit)      descriptor |= 0x4000u;
    if (flags.readOnInit)    descriptor |= 0x2000u;
    if (flags.write)         descriptor |= 0x1000u;
    if (flags.read)          descriptor |= 0x0800u;
    if (flags.communication) descriptor |= 0x0400u;
    descriptor = static_cast<uint16_t>(
        descriptor | (static_cast<uint16_t>(static_cast<uint8_t>(flags.priority) & 0x03u) << 8));
    return static_cast<uint16_t>(descriptor | valueFieldType);
}

/// Inverse of encodeGroupObjectDescriptor(); the Value Field Type is returned
/// separately because it describes the datapoint, not the communication policy.
constexpr GroupObjectFlags decodeGroupObjectDescriptor(uint16_t descriptor,
                                                       uint8_t& valueFieldType) noexcept {
    GroupObjectFlags flags{};
    flags.update        = (descriptor & 0x8000u) != 0u;
    flags.transmit      = (descriptor & 0x4000u) != 0u;
    flags.readOnInit    = (descriptor & 0x2000u) != 0u;
    flags.write         = (descriptor & 0x1000u) != 0u;
    flags.read          = (descriptor & 0x0800u) != 0u;
    flags.communication = (descriptor & 0x0400u) != 0u;
    flags.priority      = static_cast<Priority>((descriptor >> 8) & 0x03u);
    valueFieldType      = static_cast<uint8_t>(descriptor & 0x00FFu);
    return flags;
}


/**
 * @brief Value bytes a group object of this format reserves in its table's value pool.
 *
 * An object of unknown width gets the general bound, so raw octets still have room.
 */
constexpr uint8_t groupObjectValueBytes(DptFormat format) noexcept {
    return format.octets() == 0u ? static_cast<uint8_t>(config::MAX_GROUP_OBJECT_PAYLOAD_BYTES) : format.octets();
}

/**
 * @brief Table-wide callbacks (one of each, however many group objects there are).
 *
 * The value callback runs after a value is stored, whether it was set locally
 * or received from the bus. It gets the object's index in its table
 * (GroupObjectIndex::invalid() for an object created on its own), so one
 * callback serves the whole table. The read-request sender issues an
 * A_GroupValue_Read for an object's address.
 */
using GroupObjectCallback =
    util::InplaceFunction<void(GroupObjectIndex, std::span<const uint8_t>), ::knx::config::callbackBytes(64)>;
using GroupReadRequestCallback =
    util::InplaceFunction<util::Result<void>(const GroupAddress&), ::knx::config::callbackBytes(64)>;

struct PolicyState;
class GroupObjectStore;
template <size_t Objects, size_t ValueBytes>
class GroupObjectStorage;

/**
 * @brief Group object
 *
 * Represents a KNX group data point with value storage and communication flags.
 *
 * A group object is 12 bytes of state (on a 32-bit target): address, packed
 * flags, and the offset and length of its value in the owning
 * GroupObjectStore's value pool. What never changes at run time, the datapoint
 * type, is the store's: read from a table in flash for the objects a product
 * declares (GroupObjectStore::setStaticDpts), kept beside the objects for any
 * other. Values, the transmit-policy state of the few objects that have a
 * policy, and the callbacks live in the store, once for the whole table. Objects of a table are reached through the table
 * (GroupObjectTableObject::getGroupObject, BusAccessUnit::groupObject) and stay
 * valid until the table grows past the capacity it reserved; a product that
 * registers its objects up front never sees that.
 *
 * An object constructed directly (tests, tools) owns a private one-object store.
 * Adding it to a table copies its state into the table.
 *
 * @thread_safety Owner-context only. GroupObject is intentionally unsynchronized
 * and should be owned by a single runtime context, typically the BAU or
 * commissioned-product `loop()`.
 */
class GroupObject {
public:
    explicit GroupObject(const GroupObjectConfig& config);
    ~GroupObject();

    GroupObject(const GroupObject&) = delete;
    GroupObject& operator=(const GroupObject&) = delete;

    /// Datapoint type: number and format.
    DptDescriptor dpt() const noexcept;
    DptId dptId() const noexcept { return dpt().id; }

    /// Full KNX communication-flag set (C/R/W/T/U/I + priority).
    GroupObjectFlags flags() const noexcept {
        GroupObjectFlags f;
        f.communication = bit(kBitComm);
        f.read = bit(kBitRead);
        f.write = bit(kBitWrite);
        f.transmit = bit(kBitTransmit);
        f.update = bit(kBitUpdate);
        f.readOnInit = bit(kBitReadOnInit);
        f.priority = priority();
        return f;
    }
    void setFlags(const GroupObjectFlags& flags) noexcept;

    /// Transmission priority used for telegrams this object originates.
    Priority priority() const noexcept { return static_cast<Priority>((_bits >> kPrioShift) & 0x03u); }

    // Individual flag accessors.  Each already folds in Communication enable,
    // so callers cannot accidentally honour R/W/T/U on a disabled object.
    bool communicationEnabled() const noexcept { return bit(kBitComm); }
    bool readable() const noexcept { return bit(kBitComm) && bit(kBitRead); }
    bool writable() const noexcept { return bit(kBitComm) && bit(kBitWrite); }
    bool transmit() const noexcept { return bit(kBitComm) && bit(kBitTransmit); }
    bool updatable() const noexcept { return bit(kBitComm) && bit(kBitUpdate); }
    bool readOnInit() const noexcept { return bit(kBitComm) && bit(kBitReadOnInit); }

    /// Table 53 Value Field Type code for this object's current payload width.
    uint8_t valueFieldType() const noexcept;

    /// How its telegrams carry the value and with which priority.
    GroupSendOptions sendOptions() const noexcept;

    /// This object's entry in the Group Object Table (03/05/01 Table 52).
    uint16_t descriptor() const noexcept {
        return encodeGroupObjectDescriptor(flags(), valueFieldType());
    }

    /**
     * @brief Get group address
     */
    GroupAddress getAddress() const noexcept { return _address; }

    /**
     * @brief The current value as @p DptT, e.g. `object.get<dpt::ValueTemp>()`.
     *
     * NotInitialized before the object has a value, InvalidParameter when the
     * object is of another type. The main type in general (no sub number,
     * e.g. dpt::Unsigned8) reads the octets of all its sub-types.
     *
     * @thread_safety Owner-context only; do not call concurrently with mutation.
     */
    template <DatapointType DptT>
    util::Result<typename DptT::value_type> get() const
    {
        if (!isOfType(DptT::id)) {
            return util::ErrorCode::InvalidParameter;
        }
        if (!isValid()) {
            return util::ErrorCode::NotInitialized;
        }
        return DptT::decode(getRawValue());
    }

    /// Set the value as @p DptT; the counterpart of get().
    /// @thread_safety Owner-context only.
    template <DatapointType DptT>
    util::Result<void> set(const typename DptT::value_type& value)
    {
        if (!isOfType(DptT::id)) {
            return util::ErrorCode::InvalidParameter;
        }
        std::array<uint8_t, DptT::format.octets()> octets{};
        const auto encoded = DptT::encode(value, octets);
        if (encoded.isError()) {
            return encoded.error();
        }
        return setRawValue(std::span<const uint8_t>(octets).first(encoded.value()));
    }

    /// Whether @p id is the object's datapoint type, or its main type in general.
    bool isOfType(DptId id) const noexcept
    {
        return id == dptId() || id == DptId{dptId().main};
    }

    /// Whether a value of @p octets octets is one of the object's datapoint
    /// type: exactly the type's width, up to it for a text of variable length,
    /// or up to the maximum if the type is unknown.
    bool takesOctets(size_t octets) const noexcept;

    /// Set the value as it goes on the bus. SizeMismatch when it is not the
    /// size of the datapoint type; see takesOctets().
    /// @thread_safety Owner-context only.
    util::Result<void> setRawValue(std::span<const uint8_t> octets) { return storeValue(octets); }

    /**
     * @brief Which inbound service delivered a value.
     *
     * The distinction is not cosmetic: Write enable (W) and Response-Update
     * enable (U) are separate KNX flags, so the object must know which one to
     * check before accepting the payload.
     */
    enum class ValueSource : uint8_t {
        Write,     ///< A_GroupValue_Write — gated by Write enable (W).
        Response,  ///< A_GroupValue_Response — gated by Response-Update enable (U).
    };

    /**
     * @brief Receive raw value (from KNX bus)
     *
     * Returns ErrorCode::AccessDenied when the object's communication flags do
     * not permit an update from this service.
     *
     * @thread_safety Owner-context only.
     */
    util::Result<void> receiveValue(std::span<const uint8_t> data,
                                    ValueSource source = ValueSource::Write);

    /**
     * @brief Get raw value
     * @thread_safety Owner-context only. The returned span aliases the table's value pool
     * and is valid until the table next grows.
     */
    std::span<const uint8_t> getRawValue() const noexcept;

    /**
     * @brief Request current value from bus
     * @thread_safety Owner-context only.
     */
    util::Result<void> requestValue();

    /**
     * @brief Check if value is valid
     * @thread_safety Owner-context only; do not call concurrently with mutation.
     */
    bool isValid() const noexcept { return bit(kBitValid); }

    // ── Outbound transmit policy (send-on-change / cyclic / min-interval) ─────
    // Decision helpers are pure functions of the current value, the last
    // transmitted value, and a caller-supplied monotonic `nowMs` — no internal
    // clock, so they are fully deterministic and host-testable. The publish path
    // (see BusAccessUnit::sendGroupValueForObject) evaluates them and calls
    // noteTransmitted() when a telegram actually goes on the wire.
    //
    // The policy and the last-transmitted copy are kept only for objects that
    // were given a policy; an object without one behaves as the inert default
    // (every publish is sent) and keeps no transmit history.

    /// Returns ResourceUnavailable when the table cannot hold another policy.
    util::Result<void> setTransmitPolicy(const GroupObjectTransmitPolicy& policy);
    GroupObjectTransmitPolicy transmitPolicy() const noexcept;

    /// Make room for a policy now, keeping the one in force (the inert default
    /// stays inert). The first non-inert policy allocates; reserving the objects
    /// a product may ever give one lets it set them after knx::heap::lock().
    /// Returns ResourceUnavailable when the table cannot hold another policy.
    util::Result<void> reserveTransmitPolicy();

    /// Decide what to do with a publish of the current value at `nowMs`.
    /// @thread_safety Owner-context only.
    PublishDecision decidePublish(uint32_t nowMs) const;

    /// The object holds a value worth sending: its cyclic interval begins at
    /// `nowMs`, unless a publish already began it.
    void startCyclic(uint32_t nowMs) noexcept;

    /// True when a cyclic/heartbeat re-send is due at `nowMs`.
    bool dueForCyclic(uint32_t nowMs) const noexcept;

    /// True when a previously deferred publish is now clear of the min-interval.
    bool readyToSendDeferred(uint32_t nowMs) const noexcept;

    bool pendingSend() const noexcept { return bit(kBitPending); }
    void setPendingSend(bool pending) noexcept { setBit(kBitPending, pending); }

    /// Snapshot the current value as "last transmitted" and stamp the time.
    /// Call exactly when a telegram for this object is actually emitted.
    /// @thread_safety Owner-context only.
    void noteTransmitted(uint32_t nowMs);

private:
    friend class GroupObjectStore;
    template <size_t Objects, size_t ValueBytes>
    friend class GroupObjectStorage;

    GroupObject() = default;  // table slots, initialised by the store

    static constexpr unsigned kBitComm = 0, kBitRead = 1, kBitWrite = 2, kBitTransmit = 3,
                              kBitUpdate = 4, kBitReadOnInit = 5, kPrioShift = 6, kBitValid = 8,
                              kBitPending = 9, kBitOwnsStore = 10;
    static constexpr uint8_t kNoPolicy = 0xFF;

    bool bit(unsigned n) const noexcept { return (_bits >> n) & 1u; }
    void setBit(unsigned n, bool on) noexcept {
        _bits = static_cast<uint16_t>(on ? (_bits | (1u << n)) : (_bits & ~(1u << n)));
    }
    void init(GroupObjectStore* store, const GroupObjectConfig& config);
    void copyFrom(const GroupObject& other) noexcept;
    util::Result<void> storeValue(std::span<const uint8_t> data);
    GroupObjectIndex index() const noexcept;
    PolicyState* policyState() noexcept;
    const PolicyState* policyState() const noexcept;

    /// DPT-aware "did the value move enough to count as a change?" comparison
    /// between the current value and the last transmitted value.
    bool changedSignificantly(const PolicyState& state) const;

    GroupObjectStore* _store{nullptr};
    GroupAddress _address{};
    uint16_t _bits{0};        // flags C/R/W/T/U/I, priority, valid, pending, owns-store
    uint16_t _valueOffset{0}; // into the store's value pool
    uint8_t _valueLength{0};
    uint8_t _policy{kNoPolicy}; // index into the store's policy table
};

#if INTPTR_MAX == INT32_MAX
static_assert(sizeof(GroupObject) <= 12, "GroupObject must stay at 12 bytes on a 32-bit target");
#endif

/// Transmit-policy state of one object: the policy, and the last transmitted value and time.
struct PolicyState {
    GroupObjectTransmitPolicy policy{};
    uint32_t lastSentMs{0};
    uint16_t lastSentOffset{0};  // copy of the value, in the store's _lastSent
    uint8_t  lastSentLength{0};
    bool     lastSentValid : 1 {false};
    bool     cyclicRunning : 1 {false};  // lastSentMs is what the cyclic interval counts from
};

/**
 * @brief Memory for the objects of a GroupObjectStore and their values.
 *
 * For an owner that knows both sizes at compile time, as a product does.
 * ValueBytes is the sum of groupObjectValueBytes() over the objects.
 */
template <size_t Objects, size_t ValueBytes>
class GroupObjectStorage {
public:
    // Written out: GCC 14.2 fails with an internal error on the implicit
    // constructor, which would be constexpr.
    GroupObjectStorage() {}

    std::span<GroupObject> objects() noexcept { return {_objects, Objects}; }
    std::span<uint8_t> values() noexcept { return {_values, ValueBytes}; }

private:
    GroupObject _objects[Objects == 0u ? 1u : Objects];
    uint8_t _values[ValueBytes == 0u ? 1u : ValueBytes]{};
};

/**
 * @brief The state of one group object table: objects, values, policies, callbacks.
 *
 * Objects and values live in memory the owner lends (useStorage), or are
 * allocated once when it reserves their number up front. Objects added beyond
 * either grow into allocated storage.
 */
class GroupObjectStore {
public:
    GroupObjectStore() = default;
    ~GroupObjectStore();
    GroupObjectStore(const GroupObjectStore&) = delete;
    GroupObjectStore& operator=(const GroupObjectStore&) = delete;

    /// Reserve room for `objects` objects and `valueBytes` bytes of values (the
    /// sum of groupObjectValueBytes() over them). Pointers to objects of a
    /// non-empty store are invalidated when this grows it.
    void reserve(uint16_t objects, size_t valueBytes);

    /// Keep objects and values in memory that outlives the store
    /// (GroupObjectStorage). Only for an empty store; ignored otherwise.
    void useStorage(std::span<GroupObject> objects, std::span<uint8_t> values) noexcept;

    /**
     * @brief Read the datapoint types of the first `count` objects from a table that outlives the store.
     *
     * Element i is at `reinterpret_cast<const unsigned char*>(first) + i * stride`,
     * so a product's port table (rodata) serves as it is. Objects appended in
     * that order with those types keep no type of their own; any other object
     * (a different type, one past the table, or all of them once one in the
     * table is erased) keeps its type in the store, as without a table. Only
     * for an empty store; ignored otherwise.
     */
    void setStaticDpts(const DptDescriptor* first, size_t stride, uint16_t count) noexcept;

    /// Append an object; nullptr when `maxObjects` are present.
    GroupObject* append(const GroupObjectConfig& config);
    /// Append a copy of `source` (config, value, policy state).
    GroupObject* appendCopy(const GroupObject& source);
    /// Remove the object at `index`; later objects move down by one.
    bool erase(uint16_t index);
    void clear();

    uint16_t size() const noexcept { return _count; }
    GroupObject* at(uint16_t index) noexcept { return index < _count ? &_entries[index] : nullptr; }
    const GroupObject* at(uint16_t index) const noexcept { return index < _count ? &_entries[index] : nullptr; }

    void setValueCallback(GroupObjectCallback callback) { _onValue = std::move(callback); }
    void setReadRequestSender(GroupReadRequestCallback callback) { _readRequestSender = std::move(callback); }

    static constexpr uint16_t kMaxObjects = 256;

private:
    friend class GroupObject;

    uint16_t allocateValue(size_t bytes);
    uint8_t policySlot(GroupObject& object);
    uint16_t indexOf(const GroupObject* object) const noexcept;
    DptDescriptor dptOf(const GroupObject* object) const noexcept;
    DptDescriptor staticDpt(uint16_t index) const noexcept;
    /// The type of the object about to be appended at index _count.
    void recordDpt(DptDescriptor dpt);
    /// Every object's type in _dpts; the static table is no longer used.
    void detachStaticDpts();

    util::LendableArray<GroupObject> _entries;
    uint16_t _count{0};
    // Datapoint types: objects [0, _staticCount) from the static table, the
    // rest (or an object on its own: element 0) from _dpts, in order.
    const unsigned char* _staticDpts{nullptr};
    uint16_t _staticStride{0};
    uint16_t _staticTableCount{0};
    uint16_t _staticCount{0};
    std::vector<DptDescriptor> _dpts;
    util::LendableArray<uint8_t> _pool;  // values; the first _poolUsed bytes are taken
    uint16_t _poolUsed{0};
    std::vector<PolicyState> _policies;
    std::vector<uint8_t> _lastSent;  // what each policy's object sent last
    GroupObjectCallback _onValue;
    GroupReadRequestCallback _readRequestSender;
};

} // namespace application
} // namespace knx
