#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace solstice::app
{
inline constexpr int editorCanvasWidth { 1461 };
inline constexpr int editorCanvasHeight { 972 };
inline constexpr double editorCanvasAspectRatio {
    static_cast<double>(editorCanvasWidth) / editorCanvasHeight
};

/** Window client bounds in screen coordinates. The app owns the values. Main code
    calls the setup on the message thread. Invalid inputs produce empty bounds. */
struct MainWindowSetup
{
    juce::Rectangle<int> launchBounds;
    juce::Rectangle<int> restoredBounds;
};

/** Calculates the client-ratio component bounds. The caller owns the result. The
    message thread calls this function. */
MainWindowSetup makeMainWindowSetup(
    juce::Rectangle<int> workArea,
    juce::BorderSize<int> frame,
    int minimumWidth,
    int minimumHeight);

/** Keeps one resized dimension and derives the other from the canvas ratio. The
    caller owns the result. The message thread calls this function. Invalid
    bounds produce no change. */
juce::Rectangle<int> constrainMainWindowResize(
    juce::Rectangle<int> bounds,
    juce::Rectangle<int> previousBounds,
    int minimumWidth,
    int minimumHeight,
    int maximumWidth,
    int maximumHeight,
    bool stretchesTop,
    bool stretchesLeft,
    bool stretchesBottom,
    bool stretchesRight);
} // namespace solstice::app
