#include "MainWindowSetup.h"

#include <doctest/doctest.h>

namespace
{
namespace app = solstice::app;

// Windows 11 frames in logical px: a title bar and a thin border at 100% and at 125% display scale.
const juce::BorderSize<int> frame100 { 31, 7, 7, 8 };
const juce::BorderSize<int> frame125 { 39, 7, 8, 7 };
const juce::BorderSize<int> largeFrame { 31, 8, 8, 8 };

bool keepsRatio(juce::Rectangle<int> client)
{
    return std::abs(client.getWidth() - juce::roundToInt(client.getHeight() * app::editorCanvasAspectRatio)) <= 1;
}

app::MainWindowLimits largeDisplay()
{
    return app::makeMainWindowLimits({ 0, 0, 1920, 1040 }, largeFrame);
}
} // namespace

TEST_CASE("The main window starts at the largest canvas ratio that fits")
{
    const auto workArea = juce::Rectangle<int>(0, 0, 1920, 1040);
    const auto limits = largeDisplay();
    const auto launchOuter = largeFrame.addedTo(limits.launch);

    CHECK(launchOuter.getIntersection(workArea) == launchOuter);
    CHECK(keepsRatio(limits.launch));
    // The maximum is the largest aspect-matched client in the work area, the launch size.
    CHECK(limits.maximumWidth == limits.launch.getWidth());
    CHECK(limits.maximumHeight == limits.launch.getHeight());
    CHECK(launchOuter.getBottom() + 1 >= workArea.getBottom());
}

TEST_CASE("A large monitor keeps the 75% minimum")
{
    const auto limits = largeDisplay();
    CHECK(limits.fixedRatio);
    CHECK(limits.minimumScale == doctest::Approx(0.75));
    CHECK(limits.minimumWidth == 1095);
    CHECK(limits.minimumHeight == 729);
}

TEST_CASE("A 1366 x 768 monitor at 100% scale shrinks the minimum to the fit scale")
{
    // A 48 px taskbar leaves 1366 x 720. The free area is 1351 x 682.
    const auto limits = app::makeMainWindowLimits({ 0, 0, 1366, 720 }, frame100);
    CHECK(limits.fixedRatio);
    CHECK(limits.minimumScale == doctest::Approx(682.0 / 972.0));
    CHECK(limits.minimumScale == doctest::Approx(0.70).epsilon(0.01));
    CHECK(limits.minimumHeight == 682);
    CHECK(limits.maximumHeight == 682);
    CHECK(limits.launch.getHeight() == 682);
    CHECK(keepsRatio(limits.launch));
}

TEST_CASE("A 1366 x 768 monitor at 125% scale fills the work area at the scale floor")
{
    // The taskbar leaves 1366 x 720 physical px, or 1092 x 576 logical px. The free area is 1078 x 529.
    const auto workArea = juce::Rectangle<int>(0, 0, 1092, 576);
    const auto limits = app::makeMainWindowLimits(workArea, frame125);
    CHECK_FALSE(limits.fixedRatio);
    CHECK(limits.minimumScale == doctest::Approx(0.68));
    CHECK(limits.launch == frame125.subtractedFrom(workArea));
    CHECK(limits.launch.getWidth() == 1078);
    CHECK(limits.launch.getHeight() == 529);
    CHECK(limits.minimumWidth == limits.maximumWidth);
    CHECK(limits.minimumHeight == limits.maximumHeight);

    // A resize request keeps the window on the work area.
    const auto constrained = app::constrainMainWindowResize(
        { 0, 0, 800, 400 }, frame125.addedTo(limits.launch), frame125, limits, false, false, true, true);
    CHECK(frame125.subtractedFrom(constrained).getWidth() == 1078);
    CHECK(frame125.subtractedFrom(constrained).getHeight() == 529);
}

TEST_CASE("A two-axis drag keeps the edge that changed more")
{
    const auto limits = largeDisplay();
    const auto previous = juce::Rectangle<int>(0, 0, 1200, 835);
    const auto wider = largeFrame.subtractedFrom(app::constrainMainWindowResize(
        { 0, 0, 1300, 900 }, previous, largeFrame, limits, false, false, true, true));
    CHECK(wider.getWidth() == 1284);
    CHECK(keepsRatio(wider));

    // The height changes more here, so the height stays and the width follows it.
    const auto taller = largeFrame.subtractedFrom(app::constrainMainWindowResize(
        { 0, 0, 1210, 935 }, previous, largeFrame, limits, false, false, true, true));
    CHECK(taller.getHeight() >= 895);
    CHECK(taller.getWidth() > 1300);
    CHECK(keepsRatio(taller));
}

TEST_CASE("An edge drag keeps the client canvas ratio")
{
    const auto limits = largeDisplay();
    const auto previous = juce::Rectangle<int>(0, 0, 1200, 835);
    const auto right = app::constrainMainWindowResize(
        { 0, 0, 1300, 835 }, previous, largeFrame, limits, false, false, false, true);
    const auto bottom = app::constrainMainWindowResize(
        { 0, 0, 1200, 900 }, previous, largeFrame, limits, false, false, true, false);

    for (const auto constrained : { right, bottom })
        CHECK(keepsRatio(largeFrame.subtractedFrom(constrained)));
}

TEST_CASE("A resize below the minimum snaps to the minimum and a resize above the maximum snaps to the maximum")
{
    const auto limits = largeDisplay();
    const auto small = largeFrame.subtractedFrom(app::constrainMainWindowResize(
        { 0, 0, 500, 400 }, { 0, 0, 1200, 835 }, largeFrame, limits, false, false, true, true));

    CHECK(small.getWidth() >= limits.minimumWidth);
    CHECK(small.getHeight() >= limits.minimumHeight);
    CHECK(small.getHeight() <= limits.minimumHeight + 1);
    CHECK(keepsRatio(small));

    const auto large = largeFrame.subtractedFrom(app::constrainMainWindowResize(
        { 0, 0, 4000, 3000 }, { 0, 0, 1200, 835 }, largeFrame, limits, false, false, true, true));
    CHECK(large.getWidth() <= limits.maximumWidth);
    CHECK(large.getHeight() <= limits.maximumHeight);
    CHECK(keepsRatio(large));
}

TEST_CASE("An empty work area gives empty limits")
{
    CHECK(app::makeMainWindowLimits({}, largeFrame).launch.isEmpty());
    CHECK(app::makeMainWindowLimits({ 0, 0, 30, 20 }, largeFrame).launch.isEmpty());
}
