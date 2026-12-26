// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file group_object_table_object.hpp
 * @brief KNX Group Object Table Object (Interface Object Type 9)
 * 
 * Manages all group objects in the device with full KNX compliance.
 */

#pragma once

#include "knx/objects/interface_object.hpp"
#include "knx/types.hpp"
#include "knx/application/group_object.hpp"
#include "knx/util/result.hpp"
#include "knx/util/fixed_vector.hpp"
#include "knx/util/lendable_array.hpp"
#include <vector>
#include <span>
#include <memory>
#include <cstdint>

namespace knx {
namespace objects {

/**
 * @brief Group Object Table properties (KNX spec)
 */
enum class GroupObjectTableProperty : uint8_t {
    ObjectType = 1,           // Interface Object Type (9)
    ObjectName = 2,           // Name of the object
    LoadStateControl = 5,     // Load state control
    TableReference = 7,       // Reference to table data
    /// PID_TABLE (03/05/01 §4.18.6.2.4, Realisation Type 7): PDT_GENERIC_02[],
    /// one Group Object Descriptor per element; element 0 is the length.
    TableData = 23,
    ErrorCode = 28,           // PID_ERROR_CODE (not implemented)
    /// PID_GO_DIAGNOSTICS (03/05/01 §4.8.1): PDT_FUNCTION, the service a
    /// management client uses to read or write a group value through this
    /// device.  Handled by BusAccessUnit through the Function Property services.
    GoDiagnostics = 66,
};

/**
 * @brief Domain model for the group object table (0-based indices)
 *
 * KNX wire semantics are intentionally excluded.
 */
class GroupObjectTableDomain {
public:
    using Index = DomainIndex; // 0-based domain index

    static constexpr uint16_t kMaxObjects = 256;

    /// Add an object built from `config` (preferred: no intermediate object).
    util::Result<Index> add(const application::GroupObjectConfig& config);
    /// Add a copy of `obj`; its state moves into the table and `obj` is discarded.
    util::Result<Index> add(std::unique_ptr<application::GroupObject> obj);
    util::Result<void> remove(Index index);

    application::GroupObject* get(Index index);
    const application::GroupObject* get(Index index) const;

    uint16_t size() const;
    void clear();
    /// Reserve room for `objects` objects and `valueBytes` bytes of values up front.
    void reserve(uint16_t objects, size_t valueBytes = 0);

    /// The table-wide state: value pool, callbacks.
    application::GroupObjectStore& store() { return _store; }
    const application::GroupObjectStore& store() const { return _store; }

    util::Result<void> load(std::vector<std::unique_ptr<application::GroupObject>> objects);

    util::Result<size_t> findAllByAddress(const GroupAddress& address, std::span<GroupObjectIndex> out) const;

    util::Result<size_t> getAllAddresses(std::span<GroupAddress> out) const;
    bool isValid() const;

    struct Statistics {
        uint16_t totalObjects;
        uint16_t validObjects;
        uint16_t activeObjects;
        uint16_t uniqueAddresses;
    };
    Statistics getStatistics() const;

    /// Nth populated object in table order, or nullptr when `slot` is past the
    /// end.  Table order is what PID_TABLE descriptor indices refer to.
    application::GroupObject* objectAt(size_t slot) {
        return slot < _store.size() ? _store.at(static_cast<uint16_t>(slot)) : nullptr;
    }

    /// Take the communication flags and the priority of a Group Object
    /// Descriptor (03/05/01 Table 87) for the object in @p slot. Its value
    /// type is ignored: that is the firmware's. No object there: no effect.
    void applyDescriptor(size_t slot, uint16_t descriptor);

    // KNX 03.05.02 load state (PID_LOAD_STATE_CONTROL), driven by the ETS
    // download procedure via LoadControlProperty. The group objects themselves
    // are firmware-defined (static ComObjectTable in the knxprod), so the load
    // procedure must never discard them: a download sets their flags.
    uint8_t loadState() const { return _loadState; }
    void setLoadState(uint8_t state) { _loadState = state; }
    void loadControlReset() {}

private:
    uint16_t countUniqueAddresses() const;
    application::GroupObjectStore _store;
    uint8_t _loadState{1};  // loadstate::kLoaded — firmware boots with usable objects
};

/**
 * @brief Group Object Table Object (Interface Object Type 9)
 * 
 * Central runtime container for all communication objects (group objects).
 * Provides KNX-compliant object management with properties and state.
 */
class GroupObjectTableObject final : public InterfaceObject {
public:
    GroupObjectTableObject();
    ~GroupObjectTableObject() = default;

    // === InterfaceObject interface ===
    InterfaceObjectType objectType() const override { return InterfaceObjectType::groupObjectTable(); }
    KernelBinding kernelBinding() const override;

    // Disable copy, enable move
    GroupObjectTableObject(const GroupObjectTableObject&) = delete;
    GroupObjectTableObject& operator=(const GroupObjectTableObject&) = delete;
    // The group objects point at the store inside the table.
    GroupObjectTableObject(GroupObjectTableObject&&) = delete;
    GroupObjectTableObject& operator=(GroupObjectTableObject&&) = delete;

    // === Object Management ===
    
    /**
     * @brief Add a group object to the table
     * @param obj Group object (ownership transferred)
        * @return Object index (0-based) or `GroupObjectIndex::invalid()` if full/invalid
     */
    GroupObjectIndex addGroupObject(const application::GroupObjectConfig& config);
    /// As above from an object built on its own: its state is copied into the table.
    GroupObjectIndex addGroupObject(std::unique_ptr<application::GroupObject> obj);
    
    /**
     * @brief Remove object at index
     * @param index Object index (0-based)
    * @return Result<void> indicating success or error
     */
    util::Result<void> removeObject(GroupObjectIndex index);
    
    /**
     * @brief Get object by index
     * @param index Object index (0-based)
     * @return Pointer to object or nullptr
     */
    application::GroupObject* getGroupObject(GroupObjectIndex index);
    const application::GroupObject* getGroupObject(GroupObjectIndex index) const;
    
    /**
     * @brief Get object count
     */
    uint16_t objectCount() const { return _table.size(); }
    
    /**
     * @brief Maximum objects supported
     */
    uint16_t maxObjects() const { return MAX_OBJECTS; }
    
    /**
     * @brief Clear all objects
     */
    void clear();

    // === Address-Based Access ===
    
    /**
     * @brief Find all objects with given address
     * @param address Group address
     * @return Vector of indices
     */
    util::Result<size_t> findAllByAddress(const GroupAddress& address, std::span<GroupObjectIndex> out) const;

    // === Bulk Operations ===
    
    /**
     * @brief Load entire table from vector
     * @param objects Vector of group objects (ownership transferred)
    * @return Result<void> indicating success or error
     */
    util::Result<void> loadTable(std::vector<std::unique_ptr<application::GroupObject>> objects);
    
    /**
     * @brief Reserve capacity for objects
     */
    void reserve(uint16_t objects, size_t valueBytes = 0);

    /// Table-wide callbacks and value pool.
    application::GroupObjectStore& store() { return _table.store(); }

    // === Runtime State ===
    
    /**
     * @brief Get all addresses in use
     */
    util::Result<size_t> getAllAddresses(std::span<GroupAddress> out) const;
    
    /**
     * @brief Validate all objects
     */
    bool isValid() const;
    
    /**
     * @brief Get statistics
     */
    struct Statistics {
        uint16_t totalObjects;
        uint16_t validObjects;
        uint16_t activeObjects;     // Objects with valid data
        uint16_t uniqueAddresses;
    };
    Statistics getStatistics() const;

    // === ETS download and persistence ===

    /**
     * @brief The memory-mapped load segment (table_segments.hpp)
     *
     * A big-endian count, then one descriptor per group object, object
     * number 1 first. It is what the tool wrote, kept so that it reads back
     * the same, also after a restart, and is applied again there. The group
     * objects are the firmware's; the descriptors give them their
     * communication flags and priority. Sized on first use for
     * the objects the device has then, and never moved after that: the memory
     * service points at it.
     */
    std::span<uint8_t> loadSegment();

    /// Keep the segment in memory that outlives the table
    /// (tableseg::groupObjectTableSize()). Before the first loadSegment(),
    /// which allocates when this is too small for the objects there are.
    void useLoadSegment(std::span<uint8_t> memory);

    /**
     * @brief Put the descriptors ETS wrote into force (the LoadCompleted event)
     *
     * From object @p first on. An object the table does not reach keeps the
     * flags it has. Unload leaves the flags alone as well: the firmware's own
     * are back after the restart, when there is no table to restore.
     *
     * @return the number of objects that took their flags from the table
     */
    uint16_t applyLoadSegment(uint16_t first = 0);

    /// Write the flags in force into the segment, after a tool changed them
    /// through PID_TABLE: it then reads back, and is saved, as it is.
    void updateLoadSegment();

    /// The segment up to its last descriptor; empty when no table is loaded.
    std::span<const uint8_t> persistenceRecord() const;
    /// The segment as it was saved; its descriptors are applied.
    void restoreLoadSegment(std::span<const uint8_t> record);
    void clearLoadSegment();

private:
    GroupObjectTableDomain _table;
    util::LendableArray<uint8_t> _segment;
    bool _segmentSized{false};  // _segment has its final place and size
    ValidationPolicy _validationPolicy{ValidationPolicy::OnWrite};
    static constexpr uint16_t MAX_OBJECTS = GroupObjectTableDomain::kMaxObjects;
};

} // namespace objects
} // namespace knx
