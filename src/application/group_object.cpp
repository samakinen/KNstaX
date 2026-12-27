// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file group_object.cpp
 * @brief Group object and group object store implementation
 */

#include "knx/application/group_object.hpp"
#include "knx/config.hpp"
#include "knx/util/log.hpp"

#include <algorithm>
#include <memory>
#include <cmath>

static const char* TAG [[maybe_unused]] = "KNX.GroupObject";

namespace knx {
namespace application {

namespace {

constexpr uint16_t kNoIndex = 0xFFFFu;

bool isInertPolicy(const GroupObjectTransmitPolicy& p)
{
    return !p.onChangeEnabled && p.changeThreshold == 0 && p.cyclicIntervalMs == 0u && p.minIntervalMs == 0u;
}

uint64_t bigEndian(std::span<const uint8_t> octets)
{
    uint64_t value = 0;
    for (const uint8_t octet : octets) {
        value = (value << 8) | octet;
    }
    return value;
}

/// Whether two values of the same numeric format are less than @p threshold
/// apart, in the datapoint's unit. False for a type that is not a number and
/// for a value of another length: there any difference is a change.
template <typename ThresholdT>
bool movedLessThan(DptFormat format, std::span<const uint8_t> a, std::span<const uint8_t> b, ThresholdT threshold)
{
    const size_t octets = format.octets();
    if (a.size() != octets || b.size() != octets) {
        return false;
    }
    switch (format.numeric()) {
        case DptNumeric::Unsigned:
        case DptNumeric::Signed: {
            uint64_t x = bigEndian(a);
            uint64_t y = bigEndian(b);
            if (format.numeric() == DptNumeric::Signed) {
                // Offset binary: moves the sign bit so that the order, and
                // with it the difference, is that of unsigned numbers.
                const uint64_t sign = uint64_t{1} << (octets * 8u - 1u);
                x ^= sign;
                y ^= sign;
            }
            return static_cast<ThresholdT>(x > y ? x - y : y - x) < threshold;
        }
#if KNX_FEATURE_DPT_FLOAT
        case DptNumeric::Float16:
        case DptNumeric::Float32: {
            const auto decode = format.numeric() == DptNumeric::Float16 ? &Dpt9::decode : &Dpt14::decode;
            float x = 0.0f;
            float y = 0.0f;
            if (decode(a, x).isError() || decode(b, y).isError()) {
                return false;
            }
            // A NaN (DPT 9 "invalid data") compares false: becoming invalid, and
            // valid again, is a change.
            return std::fabs(static_cast<double>(x) - static_cast<double>(y)) < threshold;
        }
#endif
        default:
            return false;
    }
}

} // namespace

// ─── GroupObjectStore ────────────────────────────────────────────────────────

GroupObjectStore::~GroupObjectStore() = default;

void GroupObjectStore::reserve(uint16_t objects, size_t valueBytes)
{
    // Types are kept for the objects the static table does not cover.
    if (objects > _staticTableCount) {
        const size_t uncovered = static_cast<size_t>(objects - _staticTableCount);
        if (uncovered > _dpts.capacity()) {
            _dpts.reserve(uncovered);
        }
    }
    if (objects > _entries.size()) {
        std::unique_ptr<GroupObject[]> grown(new GroupObject[objects]);
        for (uint16_t i = 0; i < _count; ++i) {
            grown[i].copyFrom(_entries[i]);
        }
        _entries.replace(std::move(grown), objects);
    }
    if (valueBytes > _pool.size()) {
        auto grown = std::make_unique<uint8_t[]>(valueBytes);
        std::copy_n(_pool.data(), _poolUsed, grown.get());
        _pool.replace(std::move(grown), valueBytes);
    }
}

void GroupObjectStore::useStorage(std::span<GroupObject> objects, std::span<uint8_t> values) noexcept
{
    if (_count != 0u) {
        return;
    }
    _entries.lend(objects);
    _pool.lend(values);
    _poolUsed = 0u;
}

void GroupObjectStore::setStaticDpts(const DptDescriptor* first, size_t stride, uint16_t count) noexcept
{
    if (_count != 0u || first == nullptr || stride > 0xFFFFu) {
        return;
    }
    _staticDpts = reinterpret_cast<const unsigned char*>(first);
    _staticStride = static_cast<uint16_t>(stride);
    _staticTableCount = count;
    _staticCount = 0u;
}

DptDescriptor GroupObjectStore::staticDpt(uint16_t index) const noexcept
{
    // The table is an array of structures with a DptDescriptor member (the port table);
    // the stride steps from one element's member to the next.
    return *reinterpret_cast<const DptDescriptor*>(_staticDpts + static_cast<size_t>(index) * _staticStride);
}

DptDescriptor GroupObjectStore::dptOf(const GroupObject* object) const noexcept
{
    const uint16_t index = indexOf(object);
    if (index == kNoIndex) {
        // An object on its own (GroupObject(config)): its private store holds its type.
        return _dpts.empty() ? DptDescriptor{} : _dpts.front();
    }
    if (index < _staticCount) {
        return staticDpt(index);
    }
    return _dpts[index - _staticCount];
}

void GroupObjectStore::recordDpt(DptDescriptor dpt)
{
    if (_count == _staticCount && _count < _staticTableCount && staticDpt(_count) == dpt) {
        ++_staticCount;
        return;
    }
    if (_dpts.capacity() == _dpts.size()) {
        _dpts.reserve(_dpts.size() + 1u);  // exact, like the value pool
    }
    _dpts.push_back(dpt);
}

void GroupObjectStore::detachStaticDpts()
{
    if (_staticCount == 0u) {
        return;
    }
    std::vector<DptDescriptor> all;
    all.reserve(_count);
    for (uint16_t i = 0; i < _staticCount; ++i) {
        all.push_back(staticDpt(i));
    }
    all.insert(all.end(), _dpts.begin(), _dpts.end());
    _dpts = std::move(all);
    _staticCount = 0u;
    _staticTableCount = 0u;
}

uint16_t GroupObjectStore::allocateValue(size_t bytes)
{
    const uint16_t offset = _poolUsed;
    reserve(0u, offset + bytes);  // exact: the pool is sized from the DPTs, not doubled
    std::fill_n(_pool.data() + offset, bytes, uint8_t{0});  // may have been used before
    _poolUsed = static_cast<uint16_t>(offset + bytes);
    return offset;
}

uint16_t GroupObjectStore::indexOf(const GroupObject* object) const noexcept
{
    if (_count != 0u && object >= _entries.data() && object < _entries.data() + _count) {
        return static_cast<uint16_t>(object - _entries.data());
    }
    return kNoIndex;
}

uint8_t GroupObjectStore::policySlot(GroupObject& object)
{
    if (object._policy != GroupObject::kNoPolicy) {
        return object._policy;
    }
    if (_policies.size() >= GroupObject::kNoPolicy) {
        return GroupObject::kNoPolicy;
    }
    PolicyState state{};
    state.lastSentOffset = static_cast<uint16_t>(_lastSent.size());
    const size_t lastSentBytes = _lastSent.size() + groupObjectValueBytes(object.dpt().format);
    _lastSent.reserve(lastSentBytes);  // exact, like the values
    _lastSent.resize(lastSentBytes);
    if (_policies.capacity() == _policies.size()) {
        _policies.reserve(_policies.size() + 1u);
    }
    _policies.push_back(state);
    object._policy = static_cast<uint8_t>(_policies.size() - 1u);
    return object._policy;
}

GroupObject* GroupObjectStore::append(const GroupObjectConfig& config)
{
    if (_count >= kMaxObjects) {
        return nullptr;
    }
    if (_count == _entries.size()) {
        reserve(static_cast<uint16_t>(std::min<size_t>(kMaxObjects, _count + 8u)), 0u);
    }
    // The type is recorded and the object counted first: init() may already
    // need the type (a transmit policy allocates its value copy by it).
    GroupObject* object = &_entries[_count];
    recordDpt(config.dpt);
    ++_count;
    object->init(this, config);
    return object;
}

GroupObject* GroupObjectStore::appendCopy(const GroupObject& source)
{
    GroupObjectConfig config{};
    config.address = source.getAddress();
    config.dpt = source.dpt();
    config.flags = source.flags();
    config.transmitPolicy = source.transmitPolicy();
    GroupObject* object = append(config);
    if (object == nullptr) {
        return nullptr;
    }

    const auto value = source.getRawValue();
    std::copy(value.begin(), value.end(), _pool.data() + object->_valueOffset);
    object->_valueLength = static_cast<uint8_t>(value.size());
    object->setBit(GroupObject::kBitValid, source.isValid());
    object->setBit(GroupObject::kBitPending, source.pendingSend());

    if (const PolicyState* from = source.policyState(); from != nullptr && from->lastSentValid) {
        if (policySlot(*object) != GroupObject::kNoPolicy) {
            PolicyState& to = _policies[object->_policy];
            std::copy(source._store->_lastSent.data() + from->lastSentOffset,
                      source._store->_lastSent.data() + from->lastSentOffset + from->lastSentLength,
                      _lastSent.data() + to.lastSentOffset);
            to.lastSentLength = from->lastSentLength;
            to.lastSentMs = from->lastSentMs;
            to.lastSentValid = true;
        }
    }
    return object;
}

bool GroupObjectStore::erase(uint16_t index)
{
    if (index >= _count) {
        return false;
    }
    if (index < _staticCount) {
        detachStaticDpts();  // the objects after it no longer match the table
    }
    _dpts.erase(_dpts.begin() + (index - _staticCount));
    for (uint16_t i = index; i + 1u < _count; ++i) {
        _entries[i].copyFrom(_entries[i + 1u]);
    }
    --_count;
    return true;
}

void GroupObjectStore::clear()
{
    _count = 0;
    _staticCount = 0;
    _dpts.clear();
    _poolUsed = 0;
    _policies.clear();
    _lastSent.clear();
}

// ─── GroupObject ─────────────────────────────────────────────────────────────

void GroupObject::init(GroupObjectStore* store, const GroupObjectConfig& config)
{
    _store = store;
    _address = config.address;
    _bits = 0;
    _policy = kNoPolicy;
    _valueLength = 0;
    setFlags(config.flags);
    _valueOffset = store->allocateValue(groupObjectValueBytes(config.dpt.format));
    if (!isInertPolicy(config.transmitPolicy)) {
        (void)setTransmitPolicy(config.transmitPolicy);
    }
}

void GroupObject::copyFrom(const GroupObject& other) noexcept
{
    _store = other._store;
    _address = other._address;
    _bits = static_cast<uint16_t>(other._bits & ~(1u << kBitOwnsStore));
    _valueOffset = other._valueOffset;
    _valueLength = other._valueLength;
    _policy = other._policy;
}

GroupObject::GroupObject(const GroupObjectConfig& config)
{
    auto* store = new GroupObjectStore();
    store->_dpts.push_back(config.dpt);  // the one type of the store's one object
    init(store, config);
    setBit(kBitOwnsStore, true);
}

GroupObject::~GroupObject()
{
    if (bit(kBitOwnsStore)) {
        delete _store;
    }
}

void GroupObject::setFlags(const GroupObjectFlags& flags) noexcept
{
    const uint16_t keep = static_cast<uint16_t>(_bits & ~((1u << kBitComm) | (1u << kBitRead) | (1u << kBitWrite)
                                                           | (1u << kBitTransmit) | (1u << kBitUpdate)
                                                           | (1u << kBitReadOnInit) | (3u << kPrioShift)));
    _bits = static_cast<uint16_t>(keep
        | (flags.communication ? (1u << kBitComm) : 0u)
        | (flags.read ? (1u << kBitRead) : 0u)
        | (flags.write ? (1u << kBitWrite) : 0u)
        | (flags.transmit ? (1u << kBitTransmit) : 0u)
        | (flags.update ? (1u << kBitUpdate) : 0u)
        | (flags.readOnInit ? (1u << kBitReadOnInit) : 0u)
        | ((static_cast<unsigned>(flags.priority) & 3u) << kPrioShift));
}

DptDescriptor GroupObject::dpt() const noexcept
{
    return _store->dptOf(this);
}

GroupObjectIndex GroupObject::index() const noexcept
{
    const uint16_t i = _store->indexOf(this);
    return i == kNoIndex ? GroupObjectIndex::invalid() : GroupObjectIndex(i);
}

std::span<const uint8_t> GroupObject::getRawValue() const noexcept
{
    return std::span<const uint8_t>(_store->_pool.data() + _valueOffset, _valueLength);
}

PolicyState* GroupObject::policyState() noexcept
{
    return _policy == kNoPolicy ? nullptr : &_store->_policies[_policy];
}

const PolicyState* GroupObject::policyState() const noexcept
{
    return _policy == kNoPolicy ? nullptr : &_store->_policies[_policy];
}

util::Result<void> GroupObject::storeValue(std::span<const uint8_t> data)
{
    // The object owns exactly the bytes its datapoint type needs, and a value
    // of another size is not a value of the type. An unknown type (0 bits)
    // takes what fits.
    if (!takesOctets(data.size())) {
        KNX_LOGD(TAG, "Group object 0x%04X refuses a value of %u octets", _address.raw,
                 static_cast<unsigned>(data.size()));
        return util::ErrorCode::SizeMismatch;
    }
    const DptFormat format = dpt().format;
    uint8_t* const value = _store->_pool.data() + _valueOffset;
    std::copy(data.begin(), data.end(), value);
    if (format.bits() != 0u && format.bits() < 8u) {
        // "Unused data bits shall be set to zero" (03/03/07 §3.1.3): not kept
        // from a sender that sets them, nor passed on.
        value[0] &= static_cast<uint8_t>((1u << format.bits()) - 1u);
    }
    _valueLength = static_cast<uint8_t>(data.size());
    setBit(kBitValid, true);

    if (_store->_onValue) {
        _store->_onValue(index(), getRawValue());
    }
    return util::Result<void>::ok();
}

bool GroupObject::takesOctets(size_t octets) const noexcept
{
    const DptFormat format = dpt().format;
    return octets >= format.minOctets() && octets <= groupObjectValueBytes(format);
}

GroupSendOptions GroupObject::sendOptions() const noexcept {
    // An unknown type (0 bits) keeps the compact form for a small octet.
    return {.priority = priority(),
            .form = dpt().format.bits() > 6u ? GroupValueForm::WholeOctets : GroupValueForm::Compact};
}

uint8_t GroupObject::valueFieldType() const noexcept {
    const uint16_t bits = dpt().format.bits();
    if (bits == 0) {
        // Unknown DPT: fall back to the width actually being carried, so a
        // raw-payload object still produces a descriptor ETS can parse.
        const size_t octets = _valueLength;
        return octets == 0 ? valueFieldTypeForOctets(1) : valueFieldTypeForOctets(octets);
    }
    if (bits < 8) {
        return valueFieldTypeForBits(bits);
    }
    return valueFieldTypeForOctets(static_cast<size_t>(bits) / 8u);
}

util::Result<void> GroupObject::receiveValue(std::span<const uint8_t> data, ValueSource source) {
    // Write enable (W) governs A_GroupValue_Write; Response-Update enable (U)
    // governs A_GroupValue_Response.  Communication enable gates both, and is
    // already folded into writable()/updatable().
    const bool accepted = (source == ValueSource::Write) ? writable() : updatable();
    if (!accepted) {
        KNX_LOGD(TAG, "Group object 0x%04X rejects %s (flags C=%d W=%d U=%d)",
                 _address.raw,
                 source == ValueSource::Write ? "write" : "response",
                 bit(kBitComm) ? 1 : 0,
                 bit(kBitWrite) ? 1 : 0,
                 bit(kBitUpdate) ? 1 : 0);
        return util::ErrorCode::AccessDenied;
    }

    if (const DptFormat format = dpt().format; format.isVariable() && data.size() > format.octets()) {
        // "If the text is too long, the receiver shall cut it" to what it has room for.
        data = data.first(format.octets());
    }
    auto storeResult = storeValue(data);
    if (storeResult.isError()) {
        return storeResult;
    }

    KNX_LOGD(TAG, "Group object 0x%04X updated", _address.raw);

    return util::Result<void>::ok();
}

util::Result<void> GroupObject::requestValue() {
    // Sending A_GroupValue_Read asks *another* device for its value, so it is
    // not gated by our own Read enable (R governs answering reads, not issuing
    // them).  Only Communication enable applies — otherwise a write-only object
    // could never use Value-Read-on-Initialisation.
    if (!bit(kBitComm)) {
        KNX_LOGW(TAG, "Group object 0x%04X has communication disabled", _address.raw);
        return util::ErrorCode::AccessDenied;
    }

    // Delegate to BAU/facade if available.
    if (_store->_readRequestSender) {
        return _store->_readRequestSender(_address);
    }

    KNX_LOGW(TAG, "No read request sender wired; request not sent");
    return util::ErrorCode::OperationFailed;
}

util::Result<void> GroupObject::setTransmitPolicy(const GroupObjectTransmitPolicy& policy)
{
    if (_policy == kNoPolicy && isInertPolicy(policy)) {
        return util::Result<void>::ok();  // the inert default needs no state
    }
    if (_store->policySlot(*this) == kNoPolicy) {
        return util::ErrorCode::ResourceUnavailable;
    }
    _store->_policies[_policy].policy = policy;
    return util::Result<void>::ok();
}

util::Result<void> GroupObject::reserveTransmitPolicy()
{
    if (_store->policySlot(*this) == kNoPolicy) {
        return util::ErrorCode::ResourceUnavailable;
    }
    return util::Result<void>::ok();
}

GroupObjectTransmitPolicy GroupObject::transmitPolicy() const noexcept
{
    const PolicyState* state = policyState();
    return state != nullptr ? state->policy : GroupObjectTransmitPolicy{};
}

bool GroupObject::changedSignificantly(const PolicyState& state) const {
    if (!state.lastSentValid) {
        return true;
    }
    const std::span<const uint8_t> current = getRawValue();
    const std::span<const uint8_t> last(_store->_lastSent.data() + state.lastSentOffset, state.lastSentLength);
    // Byte-identical values never count as a change (also the cheapest test).
    if (current.size() == last.size() && std::equal(current.begin(), current.end(), last.begin())) {
        return false;
    }

    if (!(state.policy.changeThreshold > 0)) {
        return true;  // any change counts
    }
    return !movedLessThan(dpt().format, current, last, state.policy.changeThreshold);
}

PublishDecision GroupObject::decidePublish(uint32_t nowMs) const {
    // An object without a policy state has the inert default policy and no
    // transmit history: every publish goes out.
    const PolicyState* state = policyState();
    if (state == nullptr) {
        return PublishDecision::Send;
    }
    const auto& policy = state->policy;

    // First transmission always goes out (establishes the baseline value/time).
    if (!state->lastSentValid) {
        return PublishDecision::Send;
    }
    if (policy.onChangeEnabled && !changedSignificantly(*state)) {
        return PublishDecision::Suppress;
    }
    if (policy.minIntervalMs != 0u && (nowMs - state->lastSentMs) < policy.minIntervalMs) {
        return PublishDecision::Defer;
    }
    return PublishDecision::Send;
}

bool GroupObject::dueForCyclic(uint32_t nowMs) const noexcept {
    const PolicyState* state = policyState();
    return state != nullptr
        && state->policy.cyclicIntervalMs != 0u
        && state->cyclicRunning
        && (nowMs - state->lastSentMs) >= state->policy.cyclicIntervalMs;
}

void GroupObject::startCyclic(uint32_t nowMs) noexcept {
    PolicyState* state = policyState();
    if (state != nullptr && !state->cyclicRunning) {
        state->lastSentMs = nowMs;
        state->cyclicRunning = true;
    }
}

bool GroupObject::readyToSendDeferred(uint32_t nowMs) const noexcept {
    if (!pendingSend()) {
        return false;
    }
    const PolicyState* state = policyState();
    return state == nullptr
        || state->policy.minIntervalMs == 0u
        || !state->lastSentValid
        || (nowMs - state->lastSentMs) >= state->policy.minIntervalMs;
}

void GroupObject::noteTransmitted(uint32_t nowMs) {
    setPendingSend(false);
    PolicyState* state = policyState();
    if (state == nullptr) {
        return;
    }
    const auto value = getRawValue();
    std::copy(value.begin(), value.end(), _store->_lastSent.data() + state->lastSentOffset);
    state->lastSentLength = static_cast<uint8_t>(value.size());
    state->lastSentValid = true;
    state->cyclicRunning = true;
    state->lastSentMs = nowMs;
}

} // namespace application
} // namespace knx
