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
 * Equator2 divides the window by its area, with a gain of at most 3. The triangle of Shape 0.5
 * has area 0.5, so its peak plays at twice the sample level.
 */
inline float grainWindowGain(float scale) noexcept
{
    const auto d = 1.0 - static_cast<double>(scale);
    const auto area = std::abs(d) < 1.0e-6
        ? 0.5 : (1.0 + static_cast<double>(scale) / d * std::log(static_cast<double>(scale))) / d;
    return static_cast<float>(std::min(1.0 / area, 3.0));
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

/**
 * Equator2 gives each side of a grain window at least `minimumFrames` frames. The rise lasts
 * max(Tilt x length, minimum) frames. The fall lasts the rest of the length, or the minimum when
 * less is left, so Tilt 1 extends the grain by the minimum. Returns the frame where the window
 * ends. Arguments are frame counts and a peak position in [0, 1].
 */
inline double grainWindowEnd(double length, double peak, double minimumFrames) noexcept
{
    const auto rise = std::max(peak * length, minimumFrames);
    return rise + std::max(length - rise, minimumFrames);
}

/** The triangle value at `frame` of a window from `grainWindowEnd`, with the same arguments. */
inline float grainWindowRampFrames(double frame, double length, double peak, double minimumFrames) noexcept
{
    const auto rise = std::max(peak * length, minimumFrames);
    if (frame < rise)
        return static_cast<float>(std::max(0.0, frame / rise));
    const auto fall = std::max(length - rise, minimumFrames);
    return static_cast<float>(std::clamp((rise + fall - frame) / fall, 0.0, 1.0));
}
} // namespace solstice::preset
