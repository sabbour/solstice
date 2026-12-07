#include "MainWindowSetup.h"

#include <algorithm>
#include <cmath>

namespace solstice::app
{
MainWindowLimits makeMainWindowLimits(const juce::Rectangle<int> workArea, const juce::BorderSize<int> frame)
{
    const auto free = frame.subtractedFrom(workArea);
    if (workArea.isEmpty() || free.isEmpty())
        return { {}, 0, 0, 0, 0, ui::tokens::canvas::minimumScale, true };

    const auto fit = std::min(static_cast<double>(free.getWidth()) / editorCanvasWidth,
                              static_cast<double>(free.getHeight()) / editorCanvasHeight);
    const auto size = [](double scale)
    {
        return juce::Point<int>(static_cast<int>(std::floor(editorCanvasWidth * scale)),
                                static_cast<int>(std::floor(editorCanvasHeight * scale)));
    };

    MainWindowLimits limits;
    limits.minimumScale = std::clamp(fit, ui::tokens::canvas::minimumScale, ui::tokens::canvas::largeDisplayMinimumScale);

    // Even the scale floor does not fit, so the client fills the free area and the canvas scrolls.
    if (fit < ui::tokens::canvas::minimumScale)
    {
        limits.fixedRatio = false;
        limits.launch = free;
        limits.minimumWidth = limits.maximumWidth = free.getWidth();
        limits.minimumHeight = limits.maximumHeight = free.getHeight();
        return limits;
    }

    const auto maximum = size(fit);
    const auto minimum = size(limits.minimumScale);
    limits.maximumWidth = maximum.x;
    limits.maximumHeight = maximum.y;
    limits.minimumWidth = minimum.x;
    limits.minimumHeight = minimum.y;

    auto launch = juce::Rectangle<int>(maximum.x, maximum.y);
    frame.addTo(launch);
    launch.setCentre(workArea.getCentre());
    frame.subtractFrom(launch);
    limits.launch = launch;
    return limits;
}

juce::Rectangle<int> constrainMainWindowResize(
    juce::Rectangle<int> bounds,
    const juce::Rectangle<int> previousBounds,
    const juce::BorderSize<int> frame,
    const MainWindowLimits& limits,
    const bool stretchesTop,
    const bool stretchesLeft,
    const bool stretchesBottom,
    const bool stretchesRight)
{
    if (bounds.isEmpty() || previousBounds.isEmpty())
        return bounds;

    frame.subtractFrom(bounds);
    auto previousClient = previousBounds;
    frame.subtractFrom(previousClient);
    const auto changesWidth = stretchesLeft || stretchesRight;
    const auto changesHeight = stretchesTop || stretchesBottom;
    if (limits.fixedRatio && changesWidth && changesHeight)
    {
        const auto widthChange = std::abs(bounds.getWidth() - previousClient.getWidth());
        const auto heightChange = std::abs(bounds.getHeight() - previousClient.getHeight());
        if (widthChange >= heightChange)
            bounds.setHeight(juce::roundToInt(bounds.getWidth() / editorCanvasAspectRatio));
        else
            bounds.setWidth(juce::roundToInt(bounds.getHeight() * editorCanvasAspectRatio));
    }

    juce::ComponentBoundsConstrainer constrainer;
    constrainer.setSizeLimits(limits.minimumWidth, limits.minimumHeight, limits.maximumWidth, limits.maximumHeight);
    if (limits.fixedRatio)
        constrainer.setFixedAspectRatio(editorCanvasAspectRatio);
    constrainer.checkBounds(
        bounds, previousClient, juce::Rectangle<int>(limits.maximumWidth, limits.maximumHeight),
        stretchesTop, stretchesLeft, stretchesBottom, stretchesRight);
    frame.addTo(bounds);
    return bounds;
}
} // namespace solstice::app