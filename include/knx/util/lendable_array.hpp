// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file lendable_array.hpp
 * @brief An array in memory somebody else provides, or in its own when that is not enough.
 *
 * The size of some tables follows from the product, which the compiler knows,
 * while the table's owner is the same code for every product. The product then
 * lends the memory. Without it, or for more elements than it holds, the array
 * allocates.
 */

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <utility>

namespace knx {
namespace util {

template <typename T>
class LendableArray {
public:
    /// Use @p memory, which must outlive the array or its next lend() or
    /// replace(). What the array held is dropped, not copied.
    void lend(std::span<T> memory) noexcept
    {
        _owned.reset();
        _data = memory.data();
        _size = static_cast<uint16_t>(memory.size());
    }

    /// Use @p memory, which now belongs to the array.
    void replace(std::unique_ptr<T[]> memory, size_t size) noexcept
    {
        _owned = std::move(memory);
        _data = _owned.get();
        _size = static_cast<uint16_t>(size);
    }

    bool empty() const noexcept { return _size == 0u; }
    size_t size() const noexcept { return _size; }
    T* data() noexcept { return _data; }
    const T* data() const noexcept { return _data; }
    std::span<T> span() noexcept { return {_data, _size}; }
    std::span<const T> span() const noexcept { return {_data, _size}; }
    T& operator[](size_t index) noexcept { return _data[index]; }
    const T& operator[](size_t index) const noexcept { return _data[index]; }

private:
    T* _data{nullptr};
    uint16_t _size{0};
    std::unique_ptr<T[]> _owned;
};

} // namespace util
} // namespace knx
