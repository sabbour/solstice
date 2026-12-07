#include "MainWindowSetup.h"

#include <algorithm>
#include <cmath>

namespace
{
juce::Rectangle<int> fitClientToWorkArea(
    const juce::Rectangle<int> workArea,
    const juce::BorderSize<int> frame)
{
    const auto width = workArea.getWidth() - frame.getLeftAndRight();
    const auto height = workArea.getHeight() - frame.getTopAndBottom();
    const auto scale = std::min(
        static_cast<double>(width) / solstice::app::editorCanvasWidth,
        static_cast<double>(height) / solstice::app::editorCanvasHeight);
    return {
        static_cast<int>(std::floor(solstice::app::editorCanvasWidth * scale)),
        static_cast<int>(std::floor(solstice::app::editorCanvasHeight * scale))
    };
}

} // namespace

namespace solstice::app
{
juce::Rectangle<int> makeMainWindowLaunchBounds(
    const juce::Rectangle<int> workArea,
    const juce::BorderSize<int> frame)
{
    if (workArea.isEmpty())
        return {};

    const auto launchClient = fitClientToWorkArea(workArea, frame);
    if (launchClient.isEmpty())
        return {};

    auto bounds = launchClient;
    frame.addTo(bounds);
    bounds.setCentre(workArea.getCentre());
    frame.subtractFrom(bounds);
    return bounds;
}

juce::Rectangle<int> constrainMainWindowResize(
    juce::Rectangle<int> bounds,
    const juce::Rectangle<int> previousBounds,
    const juce::BorderSize<int> frame,
    const int minimumWidth,
    const int minimumHeight,
    const int maximumWidth,
    const int maximumHeight,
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
    if (changesWidth && changesHeight)
    {
        const auto widthChange = std::abs(bounds.getWidth() - previousClient.getWidth());
        const auto heightChange = std::abs(bounds.getHeight() - previousClient.getHeight());
        if (widthChange >= heightChange)
            bounds.setHeight(juce::roundToInt(bounds.getWidth() / editorCanvasAspectRatio));
        else
            bounds.setWidth(juce::roundToInt(bounds.getHeight() * editorCanvasAspectRatio));
    }

    juce::ComponentBoundsConstrainer constrainer;
    constrainer.setSizeLimits(minimumWidth, minimumHeight, maximumWidth, maximumHeight);
    constrainer.setFixedAspectRatio(editorCanvasAspectRatio);
    constrainer.checkBounds(
        bounds, previousClient, juce::Rectangle<int>(maximumWidth, maximumHeight),
        stretchesTop, stretchesLeft, stretchesBottom, stretchesRight);
    frame.addTo(bounds);
    return bounds;
}
} // namespace solstice::app
