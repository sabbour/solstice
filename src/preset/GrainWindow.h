#pragma once

#include <algorithm>
#include <cmath>

namespace solstice::preset
{
// The Granular grain window, which the synth engine and the editor preview share.
// All functions take values and return values. They own no state. Any thread can call them.
// They do not allocate and do not fail.

/**
 * Equator2 bends each side of a grain window toward its Tilt peak with the expression curve of
 * 1 - 2 x Shape: Shape 0 is close to a rectangle, 0.5 is a triangle, and 1 is a narrow spike.
 * Returns the curve scale for `grainWindowValue`. Shape is clamped to [0, 1].
 */
inline float grainWindowScale(float shape) noexcept
{
    const auto bend = 1.0F - 2.0F * std::clamp(shape, 0.0F, 1.0F);
    const auto magnitude = std::abs(bend);
    const auto ratio = (1.0F - 0.9F * magnitude) / (1.0F + magnitude);
    return bend >= 0.0F ? ratio : 1.0F / ratio;
}

/**
 * Equator2 divides the window by its area, with a gain of at most 3. The result is relative to
 * the triangle of Shape 0.5, which has area 0.5, so the default shape keeps its level.
 */
inline float grainWindowGain(float scale) noexcept
{
    const auto d = 1.0 - static_cast<double>(scale);
    const auto area = std::abs(d) < 1.0e-6
        ? 0.5 : (1.0 + static_cast<double>(scale) / d * std::log(static_cast<double>(scale))) / d;
    return static_cast<float>(std::min(1.0 / area, 3.0) * 0.5);
}

/**
 * The triangle value at a phase in [0, 1] of the grain. It rises from 0 to 1 at the peak, which is
 * the Tilt position in [0, 1], and falls to 0 at the end of the grain. A peak of 1 gives 1 at phase 1.
 */
inline float grainWindowRamp(double phase, double peak) noexcept
{
    if (phase < peak)
        return static_cast<float>(phase / peak);
    return peak < 1.0 ? static_cast<float>((1.0 - phase) / (1.0 - peak)) : 1.0F;
}

/** The window value in [0, 1] for a triangle value and a scale from `grainWindowScale`, before the gain. */
inline float grainWindowValue(float ramp, float scale) noexcept
{
    return ramp / (ramp + (1.0F - ramp) * scale);
}
} // namespace solstice::preset
