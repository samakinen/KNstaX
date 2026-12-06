// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file parameter_image_reset.hpp
 * @brief What putting a parameter image's values outside their bounds back did
 */

#pragma once

#include <cstddef>

namespace knx::objects {

/**
 * @brief The result of ParameterImageBinding::defaultsOutsideBounds
 *
 * The values put back to their defaults, in two groups. ETS writes only the
 * parameters the current settings show, so after a download a parameter that a
 * condition hides holds what the segment held, zeros after StartLoading, and
 * zero can be below its minimum: expected, and logged as information. A
 * parameter ETS always shows is kept inside its bounds by ETS, so one outside
 * them points at an ETS product that does not match the firmware: a warning.
 */
struct ParameterImageReset {
    /// Values of parameters a condition can hide (the parameter's own, its
    /// section's or its block's).
    size_t hidable{0};
    /// Values of parameters without any condition.
    size_t shown{0};
    /// Image offset of the first value of each group; meaningful when the
    /// group's count is not 0.
    size_t firstHidable{0};
    size_t firstShown{0};

    [[nodiscard]] constexpr size_t total() const noexcept { return hidable + shown; }
};

} // namespace knx::objects
