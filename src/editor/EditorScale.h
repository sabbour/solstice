#pragma once

#include <juce_graphics/juce_graphics.h>

namespace solstice::editor
{
/** The largest canvas scale that a product window allows. */
inline constexpr double maximumCanvasScale { 2.0 };

/**
 * Returns the scale at which the whole editor canvas fits in a free area:
 * the smaller of the free width divided by the canvas width and the free
 * height divided by the canvas height. An empty area gives 0. Any thread can
 * call it. It cannot fail.
 */
[[nodiscard]] double canvasFitScale(juce::Rectangle<int> freeArea) noexcept;

/**
 * Returns the canvas size at one scale, rounded down to whole logical px.
 * Any thread can call it. It cannot fail.
 */
[[nodiscard]] juce::Point<int> canvasSize(double scale) noexcept;

/**
 * Returns the scale of a window that opens at a stored scale. The result is
 * held between tokens::canvas::minimumScale and maximumCanvasScale. When the
 * canvas fits in the free area at the minimum scale, the result is also not
 * larger than the fit scale. A value that is not finite gives
 * tokens::canvas::largeDisplayMinimumScale before the limits. Any thread can
 * call it. It cannot fail.
 */
[[nodiscard]] double restoredCanvasScale(double stored, juce::Rectangle<int> freeArea) noexcept;
} // namespace solstice::editor