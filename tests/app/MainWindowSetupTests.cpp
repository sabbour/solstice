#include "MainWindowSetup.h"

#include <doctest/doctest.h>

namespace
{
namespace app = solstice::app;
} // namespace

TEST_CASE("The main window starts at the largest canvas ratio that fits")
{
    const auto workArea = juce::Rectangle<int>(0, 0, 1920, 1040);
    const auto frame = juce::BorderSize<int>(31, 8, 8, 8);
    const auto launch = app::makeMainWindowLaunchBounds(workArea, frame);
    const auto launchClient = launch;
    const auto launchOuter = frame.addedTo(launch);

    CHECK(launchOuter.getIntersection(workArea) == launchOuter);
    CHECK(std::abs(
        launchClient.getWidth()
        - juce::roundToInt(launchClient.getHeight() * app::editorCanvasAspectRatio)) <= 1);
}

TEST_CASE("A two-axis drag keeps the larger requested change")
{
    const auto frame = juce::BorderSize<int>(31, 8, 8, 8);
    const auto previous = juce::Rectangle<int>(0, 0, 1200, 835);
    const auto dragged = juce::Rectangle<int>(0, 0, 1300, 900);
    const auto constrained = app::constrainMainWindowResize(
        dragged, previous, frame, 600, 640, 32768, 32768,
        false, false, true, true);
    const auto client = frame.subtractedFrom(constrained);

    CHECK(client.getWidth() == 1284);
    CHECK(std::abs(
        client.getWidth()
        - juce::roundToInt(client.getHeight() * app::editorCanvasAspectRatio)) <= 1);
}

TEST_CASE("An edge drag keeps the client canvas ratio")
{
    const auto frame = juce::BorderSize<int>(31, 8, 8, 8);
    const auto previous = juce::Rectangle<int>(0, 0, 1200, 835);
    const auto dragged = juce::Rectangle<int>(0, 0, 1300, 835);
    const auto right = app::constrainMainWindowResize(
        dragged, previous, frame, 600, 640, 32768, 32768,
        false, false, false, true);
    const auto bottom = app::constrainMainWindowResize(
        juce::Rectangle<int>(0, 0, 1200, 900),
        previous, frame, 600, 640, 32768, 32768,
        false, false, true, false);

    for (const auto constrained : { right, bottom })
    {
        const auto client = frame.subtractedFrom(constrained);
        CHECK(std::abs(
            client.getWidth()
            - juce::roundToInt(client.getHeight() * app::editorCanvasAspectRatio)) <= 1);
    }
}

TEST_CASE("A resize below the minimum snaps to the client ratio")
{
    const auto frame = juce::BorderSize<int>(31, 8, 8, 8);
    const auto constrained = app::constrainMainWindowResize(
        { 0, 0, 500, 400 },
        { 0, 0, 1200, 835 },
        frame, 600, 640, 32768, 32768,
        false, false, true, true);
    const auto client = frame.subtractedFrom(constrained);

    CHECK(client.getWidth() >= 600);
    CHECK(client.getHeight() >= 640);
    CHECK(std::abs(
        client.getWidth()
        - juce::roundToInt(client.getHeight() * app::editorCanvasAspectRatio)) <= 1);
}
