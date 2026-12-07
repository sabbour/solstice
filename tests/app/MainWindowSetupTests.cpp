#include "MainWindowSetup.h"

#include <doctest/doctest.h>

namespace
{
namespace app = solstice::app;
} // namespace

TEST_CASE("The main window starts at the largest canvas ratio that fits")
{
    const auto workArea = juce::Rectangle<int>(0, 0, 1920, 1040);
    const auto frame = juce::BorderSize<int>(8, 31, 8, 8);
    const auto setup = app::makeMainWindowSetup(
        workArea, frame, 600, 640);
    const auto launchClient = setup.launchBounds;
    const auto launchOuter = frame.addedTo(setup.launchBounds);

    CHECK(launchOuter.getIntersection(workArea) == launchOuter);
    CHECK(std::abs(
        launchClient.getWidth()
        - juce::roundToInt(launchClient.getHeight() * app::editorCanvasAspectRatio)) <= 1);
}

TEST_CASE("The restored main window keeps the launch aspect ratio")
{
    const auto maximized = juce::Rectangle<int>(100, 40, 1600, 900);
    const auto frame = juce::BorderSize<int>(8, 31, 8, 8);
    const auto setup = app::makeMainWindowSetup(maximized, frame, 600, 640);
    const auto& restored = setup.restoredBounds;
    const auto restoredClient = restored;
    const auto launchClient = setup.launchBounds;

    CHECK(restoredClient.getWidth() >= 600);
    CHECK(restoredClient.getHeight() >= 640);
    CHECK(frame.addedTo(restored).getCentre() == maximized.getCentre());
    CHECK(std::abs(
        restoredClient.getWidth()
        - juce::roundToInt(
            restoredClient.getHeight() * app::editorCanvasAspectRatio)) <= 1);
    CHECK(std::abs(restoredClient.getWidth() - juce::roundToInt(
        launchClient.getWidth() * 0.8)) <= 1);
}

TEST_CASE("The restored main window scales up uniformly to meet the minimum")
{
    const auto maximized = juce::Rectangle<int>(0, 0, 1200, 1200);
    const auto frame = juce::BorderSize<int>(8, 31, 8, 8);
    const auto restored = app::makeMainWindowSetup(
        maximized, frame, 600, 640).restoredBounds;
    const auto client = restored;

    CHECK(client.getWidth() >= 600);
    CHECK(client.getHeight() >= 640);
    CHECK(std::abs(
        client.getWidth()
        - juce::roundToInt(client.getHeight() * app::editorCanvasAspectRatio)) <= 1);
}

TEST_CASE("A two-axis drag keeps the canvas ratio")
{
    const auto previous = juce::Rectangle<int>(0, 0, 1000, 665);
    const auto dragged = juce::Rectangle<int>(0, 0, 1200, 700);
    const auto constrained = app::constrainMainWindowResize(
        dragged, previous, 600, 640, 32768, 32768,
        false, false, true, true);

    CHECK(std::abs(
        constrained.getWidth()
        - juce::roundToInt(constrained.getHeight() * app::editorCanvasAspectRatio)) <= 1);
    CHECK(constrained.getWidth() == 1200);
}
