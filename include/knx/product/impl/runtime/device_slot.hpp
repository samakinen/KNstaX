// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file device_slot.hpp
 * @brief Where a product runtime keeps its device: built in place, once.
 *
 * Unlike std::optional, building or giving up on a device does not refer to
 * its destructor. Only destroy() and the slot's own destructor do, so a
 * product that never takes its device apart does not link the code for it.
 */

#pragma once

#include <memory>
#include <utility>

namespace knx::product::detail {

template <typename T>
class DeviceSlot {
public:
    DeviceSlot() noexcept {}
    ~DeviceSlot() { destroy(); }
    DeviceSlot(const DeviceSlot&) = delete;
    DeviceSlot& operator=(const DeviceSlot&) = delete;

    /// Nothing is built here: emplace() may be called.
    bool vacant() const noexcept { return !_built; }
    /// A device is here, and has not been given up on.
    explicit operator bool() const noexcept { return _live; }

    template <typename... Args>
    void emplace(Args&&... args)
    {
        std::construct_at(&_device, std::forward<Args>(args)...);
        _built = true;
        _live = true;
    }

    /// The device stays in its place, but counts as absent.
    void abandon() noexcept { _live = false; }

    void destroy() noexcept
    {
        if (_built) {
            std::destroy_at(&_device);
        }
        _built = false;
        _live = false;
    }

    T& get() noexcept { return _device; }
    T* operator->() noexcept { return &_device; }
    const T* operator->() const noexcept { return &_device; }
    T& operator*() noexcept { return _device; }
    const T& operator*() const noexcept { return _device; }

private:
    union {
        T _device;
    };
    bool _built{false};
    bool _live{false};
};

} // namespace knx::product::detail
