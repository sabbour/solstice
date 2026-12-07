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
MainWindowSetup makeMainWindowSetup(
    const juce::Rectangle<int> workArea,
    const juce::BorderSize<int> frame,
    const int minimumWidth,
    const int minimumHeight)
{
    if (workArea.isEmpty() || minimumWidth <= 0 || minimumHeight <= 0)
        return {};

    const auto launchClient = fitClientToWorkArea(workArea, frame);
    if (launchClient.isEmpty())
        return {};

    auto restoredClient = juce::Rectangle<int>(
        static_cast<int>(std::round(launchClient.getWidth() * 0.8)),
        static_cast<int>(std::round(launchClient.getHeight() * 0.8)));
    const auto minimumScale = std::max(
        static_cast<double>(minimumWidth) / editorCanvasWidth,
        static_cast<double>(minimumHeight) / editorCanvasHeight);
    const auto minimumClient = juce::Rectangle<int>(
        static_cast<int>(std::ceil(editorCanvasWidth * minimumScale)),
        static_cast<int>(std::ceil(editorCanvasHeight * minimumScale)));
    if (restoredClient.getWidth() < minimumClient.getWidth()
        || restoredClient.getHeight() < minimumClient.getHeight())
    {
        restoredClient = {
            std::min(launchClient.getWidth(), minimumClient.getWidth()),
            std::min(launchClient.getHeight(), minimumClient.getHeight())
        };
    }

    const auto centredClient = [&frame, &workArea](juce::Rectangle<int> client)
    {
        frame.addTo(client);
        client.setCentre(workArea.getCentre());
        frame.subtractFrom(client);
        return client;
    };
    return {
        centredClient(launchClient),
        centredClient(restoredClient)
    };
}

juce::Rectangle<int> constrainMainWindowResize(
    juce::Rectangle<int> bounds,
    const juce::Rectangle<int> previousBounds,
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

    const auto changesWidth = stretchesLeft || stretchesRight;
    const auto changesHeight = stretchesTop || stretchesBottom;
    if (changesWidth && changesHeight)
    {
        const auto widthChange = std::abs(bounds.getWidth() - previousBounds.getWidth());
        const auto heightChange = std::abs(bounds.getHeight() - previousBounds.getHeight());
        if (widthChange >= heightChange)
            bounds.setHeight(juce::roundToInt(bounds.getWidth() / editorCanvasAspectRatio));
        else
            bounds.setWidth(juce::roundToInt(bounds.getHeight() * editorCanvasAspectRatio));
    }

    juce::ComponentBoundsConstrainer constrainer;
    constrainer.setSizeLimits(minimumWidth, minimumHeight, maximumWidth, maximumHeight);
    constrainer.setFixedAspectRatio(editorCanvasAspectRatio);
    constrainer.checkBounds(
        bounds, previousBounds, juce::Rectangle<int>(maximumWidth, maximumHeight),
        stretchesTop, stretchesLeft, stretchesBottom, stretchesRight);
    return bounds;
}
} // namespace solstice::app
