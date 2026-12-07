#pragma once

#include "theme/Tokens.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace solstice::app
{
inline constexpr int editorCanvasWidth { ui::tokens::canvas::width };
inline constexpr int editorCanvasHeight { ui::tokens::canvas::height };
inline constexpr double editorCanvasAspectRatio {
    static_cast<double>(editorCanvasWidth) / editorCanvasHeight
};

/**
 * Client size limits of the main window on one monitor, in logical px. The
 * fit scale is the smaller of the free width divided by the canvas width and
 * the free height divided by the canvas height. The free area is the work
 * area less the window frame. The minimum scale is the fit scale, held
 * between tokens::canvas::minimumScale and
 * tokens::canvas::largeDisplayMinimumScale. If the canvas fits at the
 * minimum scale, the client keeps the canvas ratio between the minimum and
 * the largest client that fits. If it does not fit, the client fills the free
 * area at one fixed size, and the canvas scrolls at the minimum scale.
 *
 * A value type. Any thread can make and copy it. It cannot fail.
 */
struct MainWindowLimits
{
    /** Client bounds at launch: the largest client that the limits allow, centered in the work area. */
    juce::Rectangle<int> launch;
    int minimumWidth { 0 };
    int minimumHeight { 0 };
    int maximumWidth { 0 };
    int maximumHeight { 0 };
    /** The scale under which the canvas scrolls. AppShell gets it. */
    double minimumScale { ui::tokens::canvas::minimumScale };
    /** True if the client keeps the canvas ratio. */
    bool fixedRatio { true };
};

/**
 * Calculates the client limits for a monitor work area and the window frame
 * at the DPI of that monitor. The caller owns the result. Any thread can call
 * it. An empty work area or a frame larger than the work area gives empty
 * limits with an empty launch rectangle.
 */
MainWindowLimits makeMainWindowLimits(juce::Rectangle<int> workArea, juce::BorderSize<int> frame);

/**
 * Applies the limits to a resize request. The bounds include the frame. When
 * a resize changes both edges, it keeps the edge that changed more and sets
 * the other from the canvas ratio. A request below the minimum snaps to the
 * minimum. The caller owns the result. The message thread calls this
 * function. Empty bounds produce no change.
 */
juce::Rectangle<int> constrainMainWindowResize(
    juce::Rectangle<int> bounds,
    juce::Rectangle<int> previousBounds,
    juce::BorderSize<int> frame,
    const MainWindowLimits& limits,
    bool stretchesTop,
    bool stretchesLeft,
    bool stretchesBottom,
    bool stretchesRight);
} // namespace solstice::app