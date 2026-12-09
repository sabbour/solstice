#include <doctest/doctest.h>

#include "GeneratedLayoutContract.h"
#include "components/ComboBox.h"
#include "panels/ControlFactory.h"
#include "panels/EffectsPage.h"
#include "panels/LowerWorkspace.h"
#include "panels/RoutingPage.h"
#include "panels/SynthPage.h"
#include "shell/AppShell.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

namespace
{
using namespace solstice;
using namespace solstice::layout_contract;

struct ActualControl
{
    std::string page;
    std::string state;
    std::string region;
    std::string side;
    std::string occurrence;
    std::string label;
    std::string type;
};

struct Comparison
{
    bool pass;
    std::string error;
};

std::vector<Control> expectedControls(std::string_view page, std::string_view state, std::string_view region)
{
    std::vector<Control> result;
    for (const auto& control : controls)
    {
        if (control.page == page && control.region == region && (control.state == "All" || control.state == state))
            result.push_back(control);
    }
    return result;
}

std::string describe(const Control& control)
{
    return std::string(control.label) + " (" + std::string(control.type) + ")";
}

std::string describe(const ActualControl& control)
{
    return control.label + " (" + control.type + ")";
}

Comparison compareControls(std::string_view width,
                           const std::vector<Control>& expected,
                           const std::vector<ActualControl>& actual)
{
    const auto count = std::min(expected.size(), actual.size());
    for (std::size_t index = 0; index < count; ++index)
    {
        const auto& expectedControl = expected[index];
        const auto& actualControl = actual[index];
        if (expectedControl.page != actualControl.page
            || expectedControl.state != actualControl.state && expectedControl.state != "All"
            || expectedControl.region != actualControl.region
            || expectedControl.side != actualControl.side
            || expectedControl.occurrence != actualControl.occurrence
            || expectedControl.label != actualControl.label
            || expectedControl.type != actualControl.type)
        {
            return {
                false,
                "width=" + std::string(width) + " page=" + std::string(expectedControl.page)
                + " state=" + std::string(expectedControl.state) + " region="
                + std::string(expectedControl.region) + " side=" + std::string(expectedControl.side)
                + " occurrence=" + std::string(expectedControl.occurrence)
                + " position=" + std::to_string(index + 1) + " expected=" + describe(expectedControl)
                + " actual page=" + actualControl.page + " state=" + actualControl.state
                + " region=" + actualControl.region + " side=" + actualControl.side
                + " occurrence=" + actualControl.occurrence + " control=" + describe(actualControl)
            };
        }
    }

    if (expected.size() != actual.size())
    {
        return {
            false,
            "width=" + std::string(width) + " region control count expected="
            + std::to_string(expected.size()) + " actual=" + std::to_string(actual.size())
        };
    }
    return { true, {} };
}

std::array<float, 4> edges(const Rectangle& rectangle)
{
    return {
        static_cast<float>(rectangle.x),
        static_cast<float>(rectangle.y),
        static_cast<float>(rectangle.x + rectangle.width),
        static_cast<float>(rectangle.y + rectangle.height)
    };
}

Comparison compareBounds(const Rectangle& expected, const Rectangle& actual, float scale, float tolerance = 2.0f)
{
    const auto expectedEdges = edges(expected);
    const auto actualEdges = edges(actual);
    constexpr std::array<std::string_view, 4> edgeNames { "left", "top", "right", "bottom" };

    for (std::size_t index = 0; index < expectedEdges.size(); ++index)
    {
        const auto actualInCanvas = actualEdges[index] / scale;
        if (std::abs(expectedEdges[index] - actualInCanvas) > tolerance)
        {
            return {
                false,
                "panel=" + std::string(expected.panel) + " edge=" + std::string(edgeNames[index])
                + " expected=" + std::to_string(expectedEdges[index])
                + " actual=" + std::to_string(actualInCanvas)
            };
        }
    }
    return { true, {} };
}

std::vector<ActualControl> fileActions(ui::AppShell& shell, std::string_view region = "File actions")
{
    std::vector<juce::Button*> buttons {
        &shell.saveButton(),
        &shell.saveAsButton(),
        &shell.newButton()
    };
    std::sort(buttons.begin(), buttons.end(),
              [](const auto* left, const auto* right) { return left->getX() < right->getX(); });

    std::vector<ActualControl> result;
    for (auto* button : buttons)
    {
        if (button->isVisible())
        {
            const auto actualRegion = button->getParentComponent() == &shell.canvas() ? std::string(region) : "Other panel";
            result.push_back({
                "Shell",
                "Dirty",
                actualRegion,
                "Center",
                "—",
                button->getButtonText().toStdString(),
                dynamic_cast<ui::ActionButton*>(button) != nullptr ? "Button" : "Unknown button"
            });
        }
    }
    return result;
}

Rectangle atScale(const Rectangle& rectangle, float scale)
{
    const auto left = juce::roundToInt(static_cast<float>(rectangle.x) * scale);
    const auto top = juce::roundToInt(static_cast<float>(rectangle.y) * scale);
    const auto right = juce::roundToInt(static_cast<float>(rectangle.x + rectangle.width) * scale);
    const auto bottom = juce::roundToInt(static_cast<float>(rectangle.y + rectangle.height) * scale);
    return { rectangle.state, rectangle.panel, rectangle.occurrence, left, top, right - left, bottom - top,
             rectangle.evidence };
}

juce::MouseEvent mouseEvent(juce::Component& component, juce::Point<float> position)
{
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(),
             position,
             juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
             juce::MouseInputSource::defaultPressure,
             juce::MouseInputSource::defaultOrientation,
             juce::MouseInputSource::defaultRotation,
             juce::MouseInputSource::defaultTiltX,
             juce::MouseInputSource::defaultTiltY,
             &component,
             &component,
             now,
             position,
             now,
             1,
             false };
}

void clickThroughCanvas(juce::Component& canvas, juce::Component& target)
{
    auto* current = &target;
    auto point = target.getLocalBounds().getCentre().toFloat();
    while (current != &canvas)
    {
        auto x = point.x;
        auto y = point.y;
        current->getTransform().transformPoint(x, y);
        point = { x + static_cast<float>(current->getX()), y + static_cast<float>(current->getY()) };
        current = current->getParentComponent();
        REQUIRE(current != nullptr);
    }

    const auto local = target.getLocalPoint(&canvas, point);
    target.mouseDown(mouseEvent(target, local));
    target.mouseUp(mouseEvent(target, local));
}
} // namespace

TEST_CASE("The generated layout contract covers the spec and keeps later regions pending")
{
    CHECK(controls.size() > 500);
    CHECK(rectangles.size() > 100);
    CHECK(geometryRules.size() > rectangles.size() / 3);
    CHECK(pendingRegions.size() == 1);
    // CrossPanelTests.cpp checks the shared selection of Slice N live. The selector menu test below checks Slice J.
    // WorkspaceTests.cpp checks the lower workspace of Slice G live. SynthContractTests.cpp checks Slice D live.
    // RoutingContractTests.cpp checks Slice E live. EffectsContractTests.cpp checks Slice F live.
    // GlobalContractTests.cpp checks the GLOBAL modal of Slice H live. UnsavedDialogTests.cpp checks Slice K live.
    // CrossPanelTests.cpp checks the modulation pop-up of Slice I live. PresetBrowserTests.cpp checks the preset
    // browser of Slice L live. SaveAsPanelTests.cpp checks Slice M live.
    CHECK(std::none_of(pendingRegions.begin(), pendingRegions.end(), [](const auto& region) {
        return region.slice == "B" || region.slice == "N" || region.slice == "J" || region.slice == "G"
            || region.slice == "D" || region.slice == "E" || region.slice == "F" || region.slice == "H"
            || region.slice == "K" || region.slice == "I" || region.slice == "L" || region.slice == "M";
    }));
    CHECK(std::all_of(controls.begin(), controls.end(),
                      [](const auto& control)
                      {
                          return !control.page.empty() && !control.state.empty() && !control.region.empty()
                              && !control.side.empty() && !control.label.empty() && !control.type.empty();
                      }));

    const auto active = expectedControls("Shell", "Dirty", "File actions");
    REQUIRE(active.size() == 3);
    CHECK(std::count_if(pendingRegions.begin(), pendingRegions.end(),
                        [](const auto& region) { return region.slice == "C"; })
          == 1);
}

TEST_CASE("The live dirty file actions match their component tree at both canvas scales")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    ui::AppShell shell;
    shell.setNavigationVisible(true);
    shell.setDocument({ "Edited preset", true, true });
    const auto expected = expectedControls("Shell", "Dirty", "File actions");

    for (const auto width : { 1461, 1096 })
    {
        CAPTURE(width);
        shell.setSize(width, 1461 == width ? 972 : 729);
        const auto comparison = compareControls(width == 1461 ? "100%" : "75%", expected, fileActions(shell));
        CHECK_MESSAGE(comparison.pass, comparison.error);
    }
}

namespace
{
// Finds one measured rectangle. The panel names in the spec use typographic dashes, so the test matches an ASCII prefix.
const Rectangle& measured(std::string_view state, std::string_view panelPrefix, std::string_view occurrence)
{
    const auto found = std::find_if(rectangles.begin(), rectangles.end(), [&](const Rectangle& rectangle)
    {
        return rectangle.state == state && rectangle.panel.substr(0, panelPrefix.size()) == panelPrefix
            && rectangle.occurrence == occurrence;
    });
    REQUIRE_MESSAGE(found != rectangles.end(), std::string(state) << " / " << std::string(panelPrefix));
    return *found;
}

// The live bounds of a panel in client px relative to the canvas origin, read through the canvas transform.
Rectangle liveBounds(ui::AppShell& shell, juce::Component& panel)
{
    auto* holder = shell.canvas().getParentComponent();
    REQUIRE(holder != nullptr);
    const auto area = holder->getLocalArea(&panel, panel.getLocalBounds().toFloat());
    const auto left = juce::roundToInt(area.getX());
    const auto top = juce::roundToInt(area.getY());
    return { "", "", "", left, top, juce::roundToInt(area.getRight()) - left, juce::roundToInt(area.getBottom()) - top, "" };
}

struct LiveRegion
{
    std::string_view state;
    std::string_view panel;
    std::string_view occurrence;
    juce::Component* component;
};

void checkRegions(ui::AppShell& shell, const std::vector<LiveRegion>& regions)
{
    const auto scale = static_cast<float>(shell.canvasScale());
    for (const auto& region : regions)
    {
        CAPTURE(region.panel);
        CAPTURE(region.occurrence);
        REQUIRE(region.component != nullptr);
        CHECK((region.component == &shell.canvas() || shell.canvas().isParentOf(region.component)));
        const auto comparison = compareBounds(measured(region.state, region.panel, region.occurrence),
                                              liveBounds(shell, *region.component), scale);
        CHECK_MESSAGE(comparison.pass, comparison.error);
    }
}
} // namespace

TEST_CASE("The fixed canvas, the top bar, and the editor panels match the measured geometry at both scales")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    ui::SynthPage synth;
    ui::RoutingPage routing;
    ui::EffectsPage effects;
    ui::LowerWorkspace workspace;

    for (const auto scale : { 1.0, 0.75 })
    {
        CAPTURE(scale);
        ui::AppShell shell;
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setSize(juce::roundToInt(1461 * scale), juce::roundToInt(972 * scale));

        // The top bar is the canvas strip above the page.
        juce::Component topBar;
        shell.canvas().addAndMakeVisible(topBar);
        topBar.setBounds(shell.canvas().getLocalBounds().withBottom(shell.pageBounds().getY()));

        shell.setPage(&synth, "SYNTH", &workspace);
        checkRegions(shell, {
            { "All", "Client canvas", "1", &shell.canvas() },
            { "All", "Top bar", "1", &topBar },
            { "Analyzer", "Sources 1", "1", &synth.sourceStack(0) },
            { "Analyzer", "Sources 4", "1", &synth.sourceStack(1) },
            { "Analyzer", "Source 1, Source 2", "1", &synth.source(0) },
            { "Analyzer", "Source 1, Source 2", "2", &synth.source(1) },
            { "Analyzer", "Source 1, Source 2", "3", &synth.source(2) },
            { "Analyzer", "Source 4, Source 5", "1", &synth.source(3) },
            { "Analyzer", "Source 4, Source 5", "2", &synth.source(4) },
            { "Analyzer", "Source 4, Source 5", "3", &synth.source(5) },
            { "Analyzer", "Center", "1", &synth.center() },
            { "Analyzer", "Filter 1", "1", &synth.filter(0) },
            { "Analyzer", "Filter 2, its header", "1", &synth.filter(1) },
            { "MPE with dials", "Macros, header", "1", &workspace.panel(ui::WorkspacePanel::Macros) },
            { "MPE with dials", "Mod Panels tabs", "1", &workspace.panel(ui::WorkspacePanel::ModulationTabs) },
            { "MPE with dials", "Mod Panels tabs", "2", &workspace.panel(ui::WorkspacePanel::ModulationBody) },
            { "Math 1", "Math and Random panel", "1", &workspace.panel(ui::WorkspacePanel::Math) },
            { "AMP ENV, LFO 1", "Envelope and LFO groups", "1", &workspace.panel(ui::WorkspacePanel::Envelopes) },
            { "AMP ENV, LFO 1", "Envelope and LFO groups", "2", &workspace.panel(ui::WorkspacePanel::Lfos) },
            { "Shared", "Info and Keytracking panels", "1", &workspace.panel(ui::WorkspacePanel::Info) },
            { "Shared", "Info and Keytracking panels", "2", &workspace.panel(ui::WorkspacePanel::Keytracking) },
            { "Shared", "Keytracking note strip", "1", &workspace.panel(ui::WorkspacePanel::KeytrackingStrip) },
        });

        // The same workspace stays in place under ROUTING and EFFECTS.
        shell.setPage(&routing, "ROUTING", &workspace);
        checkRegions(shell, {
            { "Routing", "Top panel", "1", &routing },
            { "Shared", "Info and Keytracking panels", "2", &workspace.panel(ui::WorkspacePanel::Keytracking) },
        });

        shell.setPage(&effects, "EFFECTS", &workspace);
        checkRegions(shell, {
            { "All slots empty", "Top panel", "1", &effects },
            { "MPE with dials", "Macros, header", "1", &workspace.panel(ui::WorkspacePanel::Macros) },
        });

        shell.setPage(nullptr, {});
    }
}

TEST_CASE("The component comparison rejects placement, count, order, case, and type changes")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    ui::AppShell shell;
    shell.setNavigationVisible(true);
    shell.setDocument({ "Edited preset", true, true });
    const auto expected = expectedControls("Shell", "Dirty", "File actions");

    SUBCASE("a control in the wrong panel is missing from its expected panel")
    {
        const auto comparison = compareControls("100%", expected, fileActions(shell, "History"));
        CHECK_FALSE(comparison.pass);
        CHECK(comparison.error.find("region=File actions") != std::string::npos);
        CHECK(comparison.error.find("region=History") != std::string::npos);
    }

    SUBCASE("a missing control fails")
    {
        auto actual = fileActions(shell);
        actual.pop_back();
        CHECK_FALSE(compareControls("100%", expected, actual).pass);
    }

    SUBCASE("an extra control fails")
    {
        auto actual = fileActions(shell);
        actual.push_back(actual.front());
        CHECK_FALSE(compareControls("100%", expected, actual).pass);
    }

    SUBCASE("a swapped control fails")
    {
        auto actual = fileActions(shell);
        std::swap(actual[1], actual[2]);
        CHECK_FALSE(compareControls("100%", expected, actual).pass);
    }

    SUBCASE("a case change fails")
    {
        auto actual = fileActions(shell);
        actual[0].label = "Save";
        CHECK_FALSE(compareControls("100%", expected, actual).pass);
    }

    SUBCASE("a wrong type fails")
    {
        auto actual = fileActions(shell);
        actual[0].type = "Icon button";
        CHECK_FALSE(compareControls("100%", expected, actual).pass);
    }
}

TEST_CASE("The geometry comparison rejects a three canvas pixel edge change at both scales")
{
    REQUIRE_FALSE(rectangles.empty());
    const auto expected = rectangles.front();

    for (const auto scale : { 1.0f, 0.75f })
    {
        CAPTURE(scale);
        auto exact = atScale(expected, scale);
        CHECK(compareBounds(expected, exact, scale).pass);
        auto shifted = expected;
        shifted.x += 3;
        const auto comparison = compareBounds(expected, atScale(shifted, scale), scale);
        CHECK_FALSE(comparison.pass);
        CHECK(comparison.error.find("edge=left") != std::string::npos);
    }
}

TEST_CASE("The interaction harness activates the recorded save case at both scales")
{
    juce::ScopedJuceInitialiser_GUI initialiser;

    for (const auto scale : { 1.0f, 0.75f })
    {
        CAPTURE(scale);
        ui::AppShell shell;
        shell.setNavigationVisible(true);
        shell.setDocument({ "Edited preset", true, true });
        shell.setSize(1461, 972);

        juce::Component canvas;
        canvas.setSize(juce::roundToInt(1461 * scale), juce::roundToInt(972 * scale));
        canvas.addAndMakeVisible(shell);
        shell.setTransform(juce::AffineTransform::scale(scale));

        std::vector<ui::DocumentCommand> commands;
        shell.setDocumentCallback([&commands](ui::DocumentCommand command) { commands.push_back(command); });
        REQUIRE(shell.saveButton().isVisible());

        clickThroughCanvas(canvas, shell.saveButton());
        REQUIRE(commands.size() == 1);
        CHECK(commands.front() == ui::DocumentCommand::Save);
        CHECK(shell.isUnsaved());
    }
}

namespace
{
std::string typeOf(ui::SelectorMenuStyle style)
{
    switch (style)
    {
        case ui::SelectorMenuStyle::List:
            return "Menu item";
        case ui::SelectorMenuStyle::FilterGrid:
            return "Filter tile";
        case ui::SelectorMenuStyle::Waveforms:
            break;
    }
    return "Waveform button";
}

// Reads the controls of the open menu of a selector in layout order. The menu must be a canvas child that touches
// its opener, or its controls report another region and side.
std::vector<ActualControl> openChoices(ui::AppShell& shell, ui::ComboBox& selector, std::string_view state)
{
    std::vector<ActualControl> result;
    auto* menu = selector.openMenu();
    if (menu == nullptr)
        return result;

    const auto inCanvas = menu->getParentComponent() == &shell.canvas();
    const auto opener = shell.canvas().getLocalArea(&selector, selector.getLocalBounds());
    const auto anchored = menu->getBounds().expanded(1).intersects(opener);
    std::vector<juce::Button*> choices;
    for (int index = 0; index < menu->choiceCount(); ++index)
        choices.push_back(&menu->choice(index));
    std::stable_sort(choices.begin(), choices.end(), [](const auto* left, const auto* right)
                     { return left->getY() != right->getY() ? left->getY() < right->getY() : left->getX() < right->getX(); });

    // A text list repeats one contract row for each documented choice. The other menus number their controls.
    const auto list = menu->style() == ui::SelectorMenuStyle::List;
    for (std::size_t index = 0; index < choices.size(); ++index)
        result.push_back({ "Selector menu", std::string(state), inCanvas ? "Choices" : "Other panel",
                           anchored ? "Anchor" : "Detached", list ? "Each documented choice" : std::to_string(index + 1),
                           choices[index]->getTitle().toStdString(), typeOf(menu->style()) });
    return result;
}

// The Text list rows use one template row for each documented choice. The fixture supplies the labels.
std::vector<Control> expectedChoices(std::string_view state, const ui::ControlSpec& spec)
{
    auto rows = expectedControls("Selector menu", state, "Choices");
    if (rows.size() != 1 || rows.front().label != "Choice label")
        return rows;

    std::vector<Control> result;
    for (const auto& choice : spec.choices)
    {
        auto row = rows.front();
        row.label = choice.label;
        result.push_back(row);
    }
    return result;
}

struct SelectorPage final : public juce::Component
{
    SelectorPage()
    {
        for (const auto* id : { "Voice Mode", "Filter 1 Type", "LFO 1 Wave Shape" })
        {
            const auto* spec = ui::findControl(id);
            REQUIRE(spec != nullptr);
            specs.push_back(spec);
            controls.push_back(ui::makeControl(*spec, ui::makeControlModel(*spec, spec->fixtureValue), {}));
            addAndMakeVisible(*controls.back());
        }
    }

    void resized() override
    {
        for (std::size_t index = 0; index < controls.size(); ++index)
            controls[index]->setBounds(20 + static_cast<int>(index) * 480, 20, 200,
                                       ui::controlPreferredHeight(*controls[index]));
    }

    std::vector<const ui::ControlSpec*> specs;
    std::vector<std::unique_ptr<juce::Component>> controls;
};
} // namespace

TEST_CASE("The live selector menus match the contract at both canvas scales")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    constexpr std::array<std::string_view, 3> states { "Text list", "Filter grid", "LFO waves" };

    for (const auto scale : { 1.0, 0.75 })
    {
        CAPTURE(scale);
        SelectorPage page;
        ui::AppShell shell;
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setPage(&page, "SYNTH");
        shell.setSize(juce::roundToInt(1461 * scale), juce::roundToInt(972 * scale));

        for (std::size_t index = 0; index < states.size(); ++index)
        {
            CAPTURE(states[index]);
            auto* selector = dynamic_cast<ui::ComboBox*>(page.controls[index].get());
            REQUIRE(selector != nullptr);
            selector->showMenu();
            const auto expected = expectedChoices(states[index], *page.specs[index]);
            REQUIRE_FALSE(expected.empty());
            const auto actual = openChoices(shell, *selector, states[index]);
            const auto comparison = compareControls(scale == 1.0 ? "100%" : "75%", expected, actual);
            CHECK_MESSAGE(comparison.pass, comparison.error);
            selector->showMenu();
            REQUIRE(selector->openMenu() != nullptr);
            CHECK(selector->openMenu()->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
        }

        shell.setPage(nullptr, {});
    }
}
