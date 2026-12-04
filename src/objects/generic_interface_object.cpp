// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file generic_interface_object.cpp
 * @brief Generic Interface Object implementation
 */

#include "knx/objects/generic_interface_object.hpp"
#include "knx/objects/property_kernel.hpp"
#include "knx/objects/reference_object_registry.hpp"
#include "knx/util/log.hpp"

#include <algorithm>
#include <limits>

namespace knx {
namespace objects {

namespace {
static const char* TAG = "KNX.GenericObj";

util::Result<uint16_t> getObjectType(const GenericInterfaceObject& domain) {
    return domain.objectType().value();
}

static const ScalarPropertyData<GenericInterfaceObject, uint16_t> kObjectTypeData{ &getObjectType, nullptr };
} // namespace

GenericInterfaceObject::GenericInterfaceObject(InterfaceObjectType type)
    : _type(type)
    , _handlerInfo()
    , _handlers()
{
    initFromDeclarations_(referenceObjectProperties(type));
}

void GenericInterfaceObject::initFromDeclarations_(std::span<const PropertyDeclaration> declarations)
{
    auto markInvalid = [this]() {
        _handlersValidated = true;
        _handlersValid = false;
    };

    size_t arenaBytes = 0;
    if (declarations.size() > kMaxRegistrationCount) {
        KNX_LOGE(TAG,
                 "Property declaration count %u exceeds fixed bound %u for object type %u",
                 static_cast<unsigned>(declarations.size()),
                 static_cast<unsigned>(kMaxRegistrationCount),
                 static_cast<unsigned>(_type.value()));
        markInvalid();
        return;
    }

    if (!_handlers.push_back(ScalarProperty<GenericInterfaceObject, uint16_t>::make(
            application::PropertyID::ObjectType,
            application::PropertyDataType::UnsignedInt,
            PropertyCapability::ReadOnly,
            &kObjectTypeData))) {
        KNX_LOGE(TAG, "Failed to stage ObjectType handler for object type %u", static_cast<unsigned>(_type.value()));
        markInvalid();
        return;
    }

    for (const auto& reg : declarations) {
        if (reg.propertyId == application::PropertyID::ObjectType) {
            continue;
        }

        if (reg.maxElements == 0) {
            KNX_LOGE(TAG, "Skipping PID %u: maxElements must be > 0", static_cast<unsigned>(reg.propertyId));
            continue;
        }

        const uint16_t maxElements = reg.maxElements;
        uint8_t elementSize = propertyElementSize(reg.dataType);
        uint8_t overrideSize = 0;
        if (elementSize == 0) {
            elementSize = 1;
            overrideSize = 1;
        }

        GenericPropertyInfo info;
        info.id = reg.propertyId;
        info.maxElements = maxElements;
        info.elementSize = elementSize;
        info.type = reg.dataType;
        info.offset = static_cast<uint16_t>(arenaBytes);
        info.capacity = static_cast<uint16_t>(
            std::min<size_t>(static_cast<size_t>(maxElements) * elementSize, kMaxStoredValue));
        arenaBytes += info.capacity;
        if (!_handlerInfo.push_back(info)) {
            KNX_LOGE(TAG,
                     "Property handler info capacity exceeded for object type %u",
                     static_cast<unsigned>(_type.value()));
            markInvalid();
            return;
        }
        const auto* handlerInfo = &_handlerInfo.back();

        PropertyCapability capability = PropertyCapability::ReadOnly;
        if (reg.access == application::PropertyAccess::ReadWrite) {
            capability = PropertyCapability::ReadWrite;
        } else if (reg.access == application::PropertyAccess::WriteOnly) {
            capability = PropertyCapability::WriteOnly;
        }

        PropertyHandler handler;
        handler.id = reg.propertyId;
        handler.type = reg.dataType;
        handler.capability = capability;
        handler.maxElements = maxElements;
        handler.elementSizeOverride = overrideSize;
        handler.read = canRead(capability) ? &GenericInterfaceObject::readGeneric : nullptr;
        handler.write = canWrite(capability) ? &GenericInterfaceObject::writeGeneric : nullptr;
        handler.userData = handlerInfo;
        if (!_handlers.push_back(handler)) {
            KNX_LOGE(TAG,
                     "Property handler capacity exceeded for object type %u",
                     static_cast<unsigned>(_type.value()));
            markInvalid();
            return;
        }
    }
    // The one allocation: at construction, which belongs to start-up.
    _arena = std::make_unique<uint8_t[]>(std::max<size_t>(arenaBytes, 1u));
}

const GenericInterfaceObject::GenericPropertyInfo* GenericInterfaceObject::infoOf(
    application::PropertyID propertyId) const
{
    for (const auto& candidate : _handlerInfo) {
        if (candidate.id == propertyId) {
            return &candidate;
        }
    }
    return nullptr;
}

bool GenericInterfaceObject::validateHandlersOnce_() const {
    if (_handlersValidated) {
        return _handlersValid;
    }

    const auto validation = validatePropertyTable(_handlers.data(), _handlers.size());
    _handlersValid = validation.isOk();
    _handlersValidated = true;

    if (!_handlersValid) {
        KNX_LOGE(TAG, "Invalid property handler table for object type %u (err=%d)",
                 static_cast<unsigned>(_type.value()),
                 static_cast<int>(validation.error()));
    }

    return _handlersValid;
}

util::Result<void> GenericInterfaceObject::readGeneric(
    const PropertyContext& context,
    DomainIndex startIndex,
    uint16_t elementCount,
    util::ByteWriter& out,
    const void* userData)
{
    const auto* domain = static_cast<const GenericInterfaceObject*>(context.domain);
    const auto* info = static_cast<const GenericPropertyInfo*>(userData);
    if (!domain || !info) {
        return util::Result<void>::err(util::ErrorCode::InvalidParameter);
    }
    if (elementCount == 0 || info->elementSize == 0) {
        return util::Result<void>::err(util::ErrorCode::InvalidParameter);
    }

    const uint32_t endIndexExclusive = static_cast<uint32_t>(startIndex.value) + static_cast<uint32_t>(elementCount);
    if (endIndexExclusive > info->maxElements) {
        return util::Result<void>::err(util::ErrorCode::OutOfRange);
    }

    if (static_cast<size_t>(startIndex.value) > (std::numeric_limits<size_t>::max() / info->elementSize) ||
        static_cast<size_t>(elementCount) > (std::numeric_limits<size_t>::max() / info->elementSize)) {
        return util::Result<void>::err(util::ErrorCode::OutOfRange);
    }

    const size_t offset = static_cast<size_t>(startIndex.value) * info->elementSize;
    const size_t count = static_cast<size_t>(elementCount) * info->elementSize;

    if (const auto* binding = domain->findBinding(info->id); binding != nullptr && binding->read) {
        const std::vector<uint8_t> data = binding->read();
        if (offset > data.size() || count > (data.size() - offset)) {
            return util::Result<void>::err(util::ErrorCode::OutOfRange);
        }
        return out.writeBytes(std::span<const uint8_t>(data).subspan(offset, count));
    }

    platform::LocalLock<platform::LocalMutex> lock(domain->_valuesMutex);
    const size_t length = domain->_lengths[domain->slotOf(info)];
    if (offset > length || count > (length - offset)) {
        return util::Result<void>::err(util::ErrorCode::OutOfRange);
    }
    return out.writeBytes(std::span<const uint8_t>(domain->_arena.get() + info->offset + offset, count));
}

util::Result<void> GenericInterfaceObject::writeGeneric(
    const PropertyContext& context,
    DomainIndex startIndex,
    uint16_t elementCount,
    util::ByteReader& in,
    const void* userData)
{
    auto* domain = static_cast<GenericInterfaceObject*>(context.domain);
    const auto* info = static_cast<const GenericPropertyInfo*>(userData);
    if (!domain || !info) {
        return util::Result<void>::err(util::ErrorCode::InvalidParameter);
    }
    if (elementCount == 0 || info->elementSize == 0) {
        return util::Result<void>::err(util::ErrorCode::InvalidParameter);
    }

    const auto* binding = domain->findBinding(info->id);
    if (binding != nullptr && binding->write
        && info->type == application::PropertyDataType::Control) {
        // The kernel hands a PDT_CONTROL write over as the whole control
        // block (elementCount = octets), whatever maxElements says.
        std::array<uint8_t, kMaxStoredValue> block{};
        if (elementCount > block.size()) {
            return util::Result<void>::err(util::ErrorCode::OutOfRange);
        }
        auto res = in.readBytes(std::span<uint8_t>(block.data(), elementCount));
        if (res.isError()) {
            return res;
        }
        return binding->write(std::span<const uint8_t>(block.data(), elementCount));
    }

    const uint32_t endIndexExclusive = static_cast<uint32_t>(startIndex.value) + static_cast<uint32_t>(elementCount);
    if (endIndexExclusive > info->maxElements) {
        return util::Result<void>::err(util::ErrorCode::OutOfRange);
    }

    if (static_cast<size_t>(startIndex.value) > (std::numeric_limits<size_t>::max() / info->elementSize) ||
        static_cast<size_t>(elementCount) > (std::numeric_limits<size_t>::max() / info->elementSize)) {
        return util::Result<void>::err(util::ErrorCode::OutOfRange);
    }

    const size_t offset = static_cast<size_t>(startIndex.value) * info->elementSize;
    const size_t count = static_cast<size_t>(elementCount) * info->elementSize;
    if (count > kMaxStoredValue) {
        return util::Result<void>::err(util::ErrorCode::OutOfRange);
    }
    std::array<uint8_t, kMaxStoredValue> chunkBuffer{};
    const std::span<uint8_t> chunk(chunkBuffer.data(), count);
    auto res = in.readBytes(chunk);
    if (res.isError()) {
        return res;
    }

    if (binding != nullptr && binding->write) {
        std::vector<uint8_t> updated = binding->read ? binding->read() : std::vector<uint8_t>{};
        if (offset > updated.size()) {
            return util::Result<void>::err(util::ErrorCode::OutOfRange);
        }
        if (offset + count > updated.size()) {
            updated.resize(offset + count, 0);
        }
        std::copy(chunk.begin(), chunk.end(), updated.begin() + static_cast<std::ptrdiff_t>(offset));
        return binding->write(updated);
    }

    // The value the write leaves behind, built beside the stored one: the
    // validator judges it whole, and a refused write changes nothing.
    std::array<uint8_t, kMaxStoredValue> previous{};
    std::array<uint8_t, kMaxStoredValue> updated{};
    size_t previousLength = 0;
    size_t updatedLength = 0;
    bool notify = false;
    {
        platform::LocalLock<platform::LocalMutex> lock(domain->_valuesMutex);
        uint8_t* stored = domain->_arena.get() + info->offset;
        uint16_t& storedLength = domain->_lengths[domain->slotOf(info)];
        if (offset > storedLength || offset + count > info->capacity) {
            return util::Result<void>::err(util::ErrorCode::OutOfRange);
        }
        updatedLength = std::max<size_t>(storedLength, offset + count);
        std::copy_n(stored, storedLength, updated.begin());
        std::copy(chunk.begin(), chunk.end(), updated.begin() + static_cast<std::ptrdiff_t>(offset));

        // Checked against the whole value the write would leave behind, so a
        // property written in parts is judged as it will be read.
        if (domain->_writeValidator) {
            const auto verdict =
                domain->_writeValidator(info->id, std::span<const uint8_t>(updated.data(), updatedLength));
            if (verdict.isError()) {
                return verdict;
            }
        }

        if (domain->_writeObserver) {
            notify = true;
            previousLength = storedLength;
            std::copy_n(stored, storedLength, previous.begin());
        }
        std::copy_n(updated.begin(), updatedLength, stored);
        storedLength = static_cast<uint16_t>(updatedLength);
    }

    // Outside the mutex, and on a copy: an observer that reaches back into the
    // object — to read a sibling property, say — would otherwise deadlock on a
    // lock this thread already holds.
    if (notify) {
        domain->_writeObserver(info->id, std::span<const uint8_t>(previous.data(), previousLength),
                               std::span<const uint8_t>(updated.data(), updatedLength));
    }

    return util::Result<void>::ok();
}

util::Result<void> GenericInterfaceObject::bindProperty(application::PropertyID propertyId,
                                                        PropertyBinding binding)
{
    bool declared = false;
    for (const auto& candidate : _handlerInfo) {
        declared = declared || candidate.id == propertyId;
    }
    if (!declared) {
        return util::ErrorCode::InvalidParameter;
    }
    for (auto& entry : _bindings) {
        if (entry.first == propertyId) {
            entry.second = std::move(binding);
            return util::Result<void>::ok();
        }
    }
    _bindings.emplace_back(propertyId, std::move(binding));
    return util::Result<void>::ok();
}

const GenericInterfaceObject::PropertyBinding* GenericInterfaceObject::findBinding(
    application::PropertyID propertyId) const
{
    for (const auto& entry : _bindings) {
        if (entry.first == propertyId) {
            return &entry.second;
        }
    }
    return nullptr;
}

void GenericInterfaceObject::setWriteValidator(WriteValidator validator)
{
    platform::LocalLock<platform::LocalMutex> lock(_valuesMutex);
    _writeValidator = std::move(validator);
}

void GenericInterfaceObject::setWriteObserver(WriteObserver observer)
{
    platform::LocalLock<platform::LocalMutex> lock(_valuesMutex);
    _writeObserver = std::move(observer);
}

KernelBinding GenericInterfaceObject::kernelBinding() const {
    if (!validateHandlersOnce_()) {
        return {};
    }
    KernelBinding binding;
    binding.handlers = _handlers.data();
    binding.handlerCount = _handlers.size();
    binding.context = PropertyContext{const_cast<GenericInterfaceObject*>(this), _validationPolicy};
    return binding;
}

util::Result<void> GenericInterfaceObject::setPropertyValue(application::PropertyID propertyId,
                                                            std::span<const uint8_t> value)
{
    // The property must be one this object declares; seeding an unknown
    // property would create a value no read handler can ever serve.
    const GenericPropertyInfo* info = infoOf(propertyId);
    if (info == nullptr) {
        return util::ErrorCode::InvalidParameter;
    }
    if (value.size() > info->capacity) {
        return util::ErrorCode::BufferTooSmall;
    }

    platform::LocalLock<platform::LocalMutex> lock(_valuesMutex);
    std::copy(value.begin(), value.end(), _arena.get() + info->offset);
    _lengths[slotOf(info)] = static_cast<uint16_t>(value.size());
    return util::Result<void>::ok();
}

std::vector<uint8_t> GenericInterfaceObject::propertyValue(application::PropertyID propertyId) const
{
    const GenericPropertyInfo* info = infoOf(propertyId);
    if (info == nullptr) {
        return {};
    }
    platform::LocalLock<platform::LocalMutex> lock(_valuesMutex);
    const uint8_t* stored = _arena.get() + info->offset;
    return std::vector<uint8_t>(stored, stored + _lengths[slotOf(info)]);
}

util::Result<size_t> GenericInterfaceObject::copyPropertyValue(application::PropertyID propertyId,
                                                               std::span<uint8_t> out) const
{
    const GenericPropertyInfo* info = infoOf(propertyId);
    if (info == nullptr) {
        return util::ErrorCode::NotFound;
    }
    platform::LocalLock<platform::LocalMutex> lock(_valuesMutex);
    const size_t length = _lengths[slotOf(info)];
    if (length > out.size()) {
        return util::ErrorCode::BufferTooSmall;
    }
    std::copy_n(_arena.get() + info->offset, length, out.begin());
    return length;
}

} // namespace objects
} // namespace knx
