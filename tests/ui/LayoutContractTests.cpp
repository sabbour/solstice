#include <doctest/doctest.h>

#include "GeneratedLayoutContract.h"
#include "components/ComboBox.h"
#include "panels/ControlFactory.h"
#include "components/Checkbox.h"
#include "components/LinkButton.h"
#include "components/ListRow.h"
#include "components/TextLine.h"
#include "editor/TopBarFixture.h"
#include "panels/EffectsPage.h"
#include "panels/LowerWorkspace.h"
#include "panels/RoutingPage.h"
#include "panels/SeaboardPage.h"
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
        // An actual state of "*" matches each state of a fixture that has more than one state.
        if (expectedControl.page != actualControl.page
            || expectedControl.state != actualControl.state && expectedControl.state != "All" && actualControl.state != "*"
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
            const auto* parent = button->getParentComponent();
            const auto actualRegion = parent != nullptr && parent->getTitle() == "File actions" ? std::string(region)
                                                                                                 : "Other panel";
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

TEST_CASE("The generated layout contract covers the spec and leaves no region pending")
{
    CHECK(controls.size() > 500);
    CHECK(rectangles.size() > 100);
    CHECK(geometryRules.size() > rectangles.size() / 3);
    CHECK(pendingRegions.empty());
    // CrossPanelTests.cpp checks the shared selection of Slice N live. The selector menu test below checks Slice J.
    // WorkspaceTests.cpp checks the lower workspace of Slice G live. SynthContractTests.cpp checks Slice D live.
    // RoutingContractTests.cpp checks Slice E live. EffectsContractTests.cpp checks Slice F live.
    // GlobalContractTests.cpp checks the GLOBAL modal of Slice H live. UnsavedDialogTests.cpp checks Slice K live.
    // CrossPanelTests.cpp checks the modulation pop-up of Slice I live. PresetBrowserTests.cpp checks the preset
    // browser of Slice L live. SaveAsPanelTests.cpp checks Slice M live. The shell checks in this file cover the
    // top bar of Slice C live.
    CHECK(std::all_of(controls.begin(), controls.end(),
                      [](const auto& control)
                      {
                          return !control.page.empty() && !control.state.empty() && !control.region.empty()
                              && !control.side.empty() && !control.label.empty() && !control.type.empty();
                      }));

    const auto active = expectedControls("Shell", "Dirty", "File actions");
    REQUIRE(active.size() == 3);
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

namespace
{
// Reads the visible children of the preset banner from left to right as layout contract rows.
std::vector<ActualControl> bannerControls(ui::AppShell& shell, std::string_view state)
{
    std::vector<juce::Component*> children;
    for (auto* child : shell.presetBanner().getChildren())
        if (child->isVisible())
            children.push_back(child);
    std::sort(children.begin(), children.end(),
              [](const auto* left, const auto* right) { return left->getX() < right->getX(); });

    std::vector<ActualControl> result;
    for (auto* child : children)
    {
        const auto type = child == &shell.presetBannerStatus()                  ? "Status banner"
                        : dynamic_cast<ui::ActionButton*>(child) != nullptr ? "Button"
                                                                              : "Unknown";
        const auto label = dynamic_cast<juce::Button*>(child) != nullptr
                             ? dynamic_cast<juce::Button*>(child)->getButtonText()
                             : child->getTitle();
        result.push_back({ "Shell", std::string(state), "Preset banner", "Full", "—", label.toStdString(), type });
    }
    return result;
}

ui::DocumentModel bannerDocument(bool factory)
{
    ui::DocumentModel model { factory ? "Init MPE" : "Old Keys", false, false, factory };
    model.bannerText = factory ? "Equator2 Factory - Pads - version 2.0.11" : "MPE - version 2.0.9";
    model.bannerReason = factory ? "Factory preset." : "Play only.";
    model.bannerTone = factory ? ui::StatusTone::Information : ui::StatusTone::Warning;
    return model;
}
} // namespace

TEST_CASE("The preset banner matches its contract rows and measured bounds for factory and play-only presets")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    ui::SynthPage synth;
    ui::LowerWorkspace workspace;

    for (const auto scale : { 1.0, 0.75 })
    {
        CAPTURE(scale);
        ui::AppShell shell;
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setPage(&synth, "SYNTH", &workspace);
        const auto height = ui::tokens::canvas::height + ui::tokens::canvas::presetBanner.height;
        shell.setSize(juce::roundToInt(1461 * scale), juce::roundToInt(height * scale));

        for (const auto* state : { "Factory read-only", "Play-only" })
        {
            CAPTURE(state);
            const auto factory = std::string_view(state) == "Factory read-only";
            shell.setDocument(bannerDocument(factory));
            REQUIRE(shell.isPresetBannerVisible());
            CHECK(shell.canvasScale() == doctest::Approx(scale).epsilon(0.001));

            const auto comparison = compareControls(scale == 1.0 ? "100%" : "75%",
                                                    expectedControls("Shell", state, "Preset banner"),
                                                    bannerControls(shell, state));
            CHECK_MESSAGE(comparison.pass, comparison.error);

            std::vector<LiveRegion> regions { { state, "Preset banner", "1", &shell.presetBanner() } };
            if (factory)
                regions.push_back({ state, "Preset banner", "2", &shell.presetBannerSaveAsButton() });
            checkRegions(shell, regions);
            // The page starts under the banner, so the measured page panels move down by the banner height.
            CHECK(shell.pageBounds().getY() == ui::tokens::canvas::presetBanner.y + ui::tokens::canvas::presetBanner.height);
        }

        shell.setDocument({ "Editable", false, true });
        CHECK_FALSE(shell.isPresetBannerVisible());
        CHECK_FALSE(shell.presetBanner().isVisible());
        CHECK(shell.pageBounds().getY() == ui::tokens::editor::topBarHeight);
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
        case ui::SelectorMenuStyle::EffectGrid:
            return "Effect tile";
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
// The contract type of a live control. It reads the class and the accessibility role of the component.
std::string controlType(juce::Component& control)
{
    if (auto* tab = dynamic_cast<ui::TabButton*>(&control))
        return tab->model().icon ? "Icon tab" : "Tab";
    if (auto* icon = dynamic_cast<ui::IconButton*>(&control))
        return icon->isToggleable() ? "Icon toggle" : "Icon button";
    if (dynamic_cast<ui::LinkButton*>(&control) != nullptr)
        return "Link";
    if (dynamic_cast<ui::SeaboardSurface*>(&control) != nullptr)
        return "Piano";
    if (dynamic_cast<ui::ComboBox*>(&control) != nullptr)
        return "Selector";
    if (dynamic_cast<ui::SegmentedSelector*>(&control) != nullptr)
        return "Segmented selector";
    if (dynamic_cast<ui::Checkbox*>(&control) != nullptr)
        return "Checkbox";
    if (dynamic_cast<ui::Toggle*>(&control) != nullptr)
        return "Toggle";
    if (dynamic_cast<ui::StatusBadge*>(&control) != nullptr)
        return "Status badge";
    if (dynamic_cast<ui::ListRow*>(&control) != nullptr)
        return "Selectable row";
    for (auto* child : control.getChildren())
        if (auto* slider = dynamic_cast<juce::Slider*>(child); slider != nullptr && slider->isRotary())
            return "Knob";

    // The panel is not on the desktop, so the test makes the handler to read the role.
    const auto handler = control.createAccessibilityHandler();
    const auto role = handler != nullptr ? handler->getRole() : juce::AccessibilityRole::unspecified;
    if (role == juce::AccessibilityRole::menuItem)
        return "Menu item";
    if (role == juce::AccessibilityRole::image)
        return "Image";
    if (role == juce::AccessibilityRole::progressBar)
        return "Meter";
    if (role == juce::AccessibilityRole::staticText)
        return "Read-only text";
    if (dynamic_cast<juce::Button*>(&control) != nullptr)
        return "Button";
    return "Unknown";
}

std::string label(const juce::Component& control)
{
    return control.getTitle().toStdString();
}

// Reads the shell regions from the top bar groups. Each child of a group is one region container.
std::vector<ActualControl> shellControls(ui::AppShell& shell, std::string_view region, std::string_view page = "Shell")
{
    constexpr std::array<std::pair<ui::TopBarSide, std::string_view>, 3> sides { { { ui::TopBarSide::Left, "Left" },
                                                                                   { ui::TopBarSide::Center, "Center" },
                                                                                   { ui::TopBarSide::Right, "Right" } } };
    std::vector<ActualControl> result;
    for (const auto& [side, sideName] : sides)
    {
        for (auto* container : shell.topBarGroup(side).getChildren())
        {
            if (container->getTitle().toStdString() != region || !container->isVisible())
                continue;
            std::vector<juce::Component*> children;
            for (auto* child : container->getChildren())
                if (child->isVisible())
                    children.push_back(child);
            std::sort(children.begin(), children.end(),
                      [](const auto* left, const auto* right) { return left->getX() < right->getX(); });
            for (auto* child : children)
                result.push_back({ std::string(page), "*", std::string(region), std::string(sideName), "\u2014", label(*child), controlType(*child) });
        }
    }
    return result;
}

std::vector<Control> expectedControls(std::string_view page, const std::vector<std::string_view>& states,
                                      std::string_view region)
{
    std::vector<Control> result;
    for (const auto& control : controls)
        if (control.page == page && control.region == region
            && (control.state == "All" || std::find(states.begin(), states.end(), control.state) != states.end()))
            result.push_back(control);
    return result;
}

// An overlay is one card. The test compares its controls in reading order by label and type. A row that repeats for
// each fixture item takes the label from the fixture.
void checkOverlay(std::string_view page, const std::vector<std::string_view>& states,
                  const std::vector<juce::Component*>& components, const std::vector<std::string>& fixtureLabels = {})
{
    std::vector<std::pair<std::string, std::string>> expected;
    std::size_t fixtureIndex = 0;
    std::vector<Control> eachRows;
    const auto flushEach = [&]
    {
        // The rows of one Each occurrence repeat together for each fixture item.
        while (!eachRows.empty() && fixtureIndex < fixtureLabels.size())
            for (const auto& row : eachRows)
                expected.emplace_back(fixtureIndex < fixtureLabels.size() ? fixtureLabels[fixtureIndex++] : "", std::string(row.type));
        eachRows.clear();
    };
    for (const auto& control : controls)
    {
        if (control.page != page
            || (control.state != "All" && std::find(states.begin(), states.end(), control.state) == states.end()))
            continue;
        if (control.occurrence.substr(0, 4) == "Each")
        {
            eachRows.push_back(control);
            continue;
        }
        flushEach();
        expected.emplace_back(juce::String::fromUTF8(control.label.data(), static_cast<int>(control.label.size())).toStdString(),
                              std::string(control.type));
    }
    flushEach();

    std::vector<std::pair<std::string, std::string>> actual;
    for (auto* component : components)
        if (component->isVisible())
            actual.emplace_back(label(*component), controlType(*component));

    CAPTURE(std::string(page));
    REQUIRE(actual.size() == expected.size());
    for (std::size_t index = 0; index < expected.size(); ++index)
    {
        CAPTURE(index);
        CHECK(actual[index].first == expected[index].first);
        CHECK(actual[index].second == expected[index].second);
    }
}

// The live bounds of a rectangle in a component, in client px relative to the canvas origin.
Rectangle liveArea(ui::AppShell& shell, juce::Component& component, juce::Rectangle<int> area)
{
    auto* holder = shell.canvas().getParentComponent();
    REQUIRE(holder != nullptr);
    const auto mapped = holder->getLocalArea(&component, area.toFloat());
    const auto left = juce::roundToInt(mapped.getX());
    const auto top = juce::roundToInt(mapped.getY());
    return { "", "", "", left, top, juce::roundToInt(mapped.getRight()) - left, juce::roundToInt(mapped.getBottom()) - top, "" };
}
} // namespace

TEST_CASE("The live shell regions match the layout contract at both canvas scales")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    constexpr std::array<std::string_view, 11> regions { "Wordmark", "Editor tabs", "Global", "Seaboard", "Preset navigation",
                                                         "File actions", "History", "Monitor", "App menu",
                                                         "Install and host", "Host recovery" };

    for (const auto scale : { 1.0, 0.75 })
    {
        for (const auto view : { gallery::editor::TopBarView::Editor, gallery::editor::TopBarView::HostError })
        {
            CAPTURE(scale);
            gallery::editor::TopBarFixture fixture(view, scale);
            auto& shell = fixture.shell();
            const std::vector<std::string_view> states { "Dirty", view == gallery::editor::TopBarView::HostError ? "Host error" : "Host ready" };
            for (const auto region : regions)
            {
                CAPTURE(std::string(region));
                const auto comparison = compareControls(scale == 1.0 ? "100%" : "75%", expectedControls("Shell", states, region),
                                                        shellControls(shell, region));
                CHECK_MESSAGE(comparison.pass, comparison.error);
            }

            // The three top bar groups have the measured rectangles of the reference.
            checkRegions(shell, {
                { "All", "Reference tab group", "1", &shell.topBarGroup(ui::TopBarSide::Left) },
                { "All", "Reference tab group", "2", &shell.topBarGroup(ui::TopBarSide::Center) },
                { "All", "Reference tab group", "3", &shell.topBarGroup(ui::TopBarSide::Right) },
            });
        }
    }
}

namespace
{
Rectangle canvasRectangle(int x, int y, int width, int height)
{
    return { "", "", "", x, y, width, height, "" };
}

void checkArea(ui::AppShell& shell, juce::Component& component, juce::Rectangle<int> area, const Rectangle& expected)
{
    const auto comparison = compareBounds(expected, liveArea(shell, component, area), static_cast<float>(shell.canvasScale()));
    CHECK_MESSAGE(comparison.pass, comparison.error);
}

void checkComponent(ui::AppShell& shell, juce::Component& component, const Rectangle& expected)
{
    REQUIRE(component.getParentComponent() != nullptr);
    checkArea(shell, *component.getParentComponent(), component.getBounds(), expected);
}

// The ComboBox shows its label above a 24 px box, so the box is the bottom 24 px of the selector.
void checkSelectorBox(ui::AppShell& shell, ui::ComboBox& selector, const Rectangle& expected)
{
    REQUIRE(selector.getParentComponent() != nullptr);
    checkArea(shell, *selector.getParentComponent(), selector.getBounds().withTop(selector.getBottom() - 24), expected);
}
} // namespace

TEST_CASE("The plug-in shell matches the layout contract and keeps the INSTALL slot empty at both canvas scales")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    using gallery::editor::TopBarView;
    constexpr std::array<std::string_view, 13> regions { "Wordmark", "Editor tabs", "Global", "Seaboard", "Preset navigation",
                                                         "File actions", "History", "Monitor", "App menu",
                                                         "Engine", "Engine recovery", "Install and host",
                                                         "Host recovery" };
    struct Case
    {
        TopBarView view;
        std::string_view state;
        Rectangle slot;
        Rectangle badge;
    };
    const std::array<Case, 3> cases { {
        { TopBarView::PluginShell, "Host ready", canvasRectangle(1308, 3, 57, 24), canvasRectangle(1373, 7, 80, 16) },
        { TopBarView::PluginShellLoading, "Host loading", canvasRectangle(1299, 3, 57, 24), canvasRectangle(1364, 7, 89, 16) },
        { TopBarView::PluginShellError, "Host error", canvasRectangle(1264, 3, 57, 24), canvasRectangle(1329, 7, 74, 16) },
    } };

    for (const auto scale : { 1.0, 0.75 })
    {
        for (const auto& item : cases)
        {
            CAPTURE(scale);
            CAPTURE(std::string(item.state));
            gallery::editor::TopBarFixture fixture(item.view, scale);
            auto& shell = fixture.shell();
            REQUIRE(shell.profile() == ui::ShellProfile::Plugin);
            const std::vector<std::string_view> states { item.state };
            for (const auto region : regions)
            {
                CAPTURE(std::string(region));
                const auto comparison = compareControls(scale == 1.0 ? "100%" : "75%",
                                                        expectedControls("Plug-in shell", states, region),
                                                        shellControls(shell, region, "Plug-in shell"));
                CHECK_MESSAGE(comparison.pass, comparison.error);
            }

            CHECK_FALSE(shell.installButton().isVisible());
            checkComponent(shell, shell.topBarGroup(ui::TopBarSide::Right), canvasRectangle(968, 0, 493, 30));
            checkComponent(shell, shell.menuButton(), canvasRectangle(1185, 3, 24, 24));
            checkComponent(shell, shell.installButton(), item.slot);
            checkComponent(shell, shell.hostBadge(), item.badge);
            CHECK(shell.selectPluginButton().isVisible() == (item.state == "Host error"));
            if (item.state == "Host error")
                checkComponent(shell, shell.selectPluginButton(), canvasRectangle(1411, 3, 42, 24));

            // The hidden INSTALL button and the desktop recovery label are not in the focus order.
            const auto traverser = shell.createKeyboardFocusTraverser();
            REQUIRE(traverser != nullptr);
            for (auto* component : traverser->getAllComponents(&shell))
            {
                CHECK(component != &shell.installButton());
                CHECK(component->getTitle() != "INSTALL");
                CHECK(component->getTitle() != "Select VST3");
            }
        }
    }
}

TEST_CASE("The plug-in app menu and MIDI Settings match the layout contract at both canvas scales")
{
    juce::ScopedJuceInitialiser_GUI initialiser;

    for (const auto scale : { 1.0, 0.75 })
    {
        CAPTURE(scale);
        {
            gallery::editor::TopBarFixture fixture(gallery::editor::TopBarView::PluginAppMenu, scale);
            checkOverlay("Plug-in app menu", {}, fixture.menu().controls());
        }
        {
            gallery::editor::TopBarFixture fixture(gallery::editor::TopBarView::MidiSettings, scale);
            auto& shell = fixture.shell();
            auto& settings = fixture.midiSettings();
            CHECK(shell.modal() == &settings);
            checkOverlay("MIDI settings", {}, settings.controls());
            checkArea(shell, settings, settings.cardBounds(), canvasRectangle(490, 384, 480, 204));
            auto* toggleSwitch = settings.mpeToggle().getChildComponent(0);
            REQUIRE(toggleSwitch != nullptr);
            checkComponent(shell, *toggleSwitch, canvasRectangle(506, 450, 36, 20));
            checkSelectorBox(shell, settings.zoneSelector(), canvasRectangle(659, 448, 141, 24));
            checkSelectorBox(shell, settings.channelSelector(), canvasRectangle(812, 448, 142, 24));
            checkSelectorBox(shell, settings.tuningModeSelector(), canvasRectangle(506, 500, 141, 24));
            checkComponent(shell, settings.resetButton(), canvasRectangle(506, 548, 103, 24));
            checkComponent(shell, settings.doneButton(), canvasRectangle(858, 548, 96, 24));
        }
        {
            gallery::editor::TopBarFixture fixture(gallery::editor::TopBarView::MidiSettingsMaqam, scale);
            auto& shell = fixture.shell();
            auto& settings = fixture.midiSettings();
            checkOverlay("MIDI settings", { "Maqam" }, settings.controls());
            checkArea(shell, settings, settings.cardBounds(), canvasRectangle(490, 358, 480, 256));
            checkSelectorBox(shell, settings.tuningModeSelector(), canvasRectangle(506, 474, 141, 24));
            checkSelectorBox(shell, settings.maqamProfileSelector(), canvasRectangle(506, 526, 141, 24));
            checkSelectorBox(shell, settings.maqamTonicSelector(), canvasRectangle(659, 526, 141, 24));
            checkComponent(shell, settings.resetButton(), canvasRectangle(506, 574, 103, 24));
        }
    }
}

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

TEST_CASE("About, the app menu, Audio and MIDI Settings, and New preset match the layout contract")
{
    juce::ScopedJuceInitialiser_GUI initialiser;

    for (const auto scale : { 1.0, 0.75 })
    {
        CAPTURE(scale);
        {
            gallery::editor::TopBarFixture fixture(gallery::editor::TopBarView::About, scale);
            auto& about = fixture.about();
            CHECK(fixture.shell().modal() == &about);
            checkOverlay("About", {}, about.controls());
            const auto comparison = compareBounds(measured("About", "Visible card", "1"),
                                                  liveArea(fixture.shell(), about, about.cardBounds()),
                                                  static_cast<float>(fixture.shell().canvasScale()));
            CHECK_MESSAGE(comparison.pass, comparison.error);
        }
        {
            gallery::editor::TopBarFixture fixture(gallery::editor::TopBarView::AppMenu, scale);
            auto& menu = fixture.menu();
            checkOverlay("App menu", {}, menu.controls());
            const auto comparison = compareBounds(measured("Solstice app menu", "Menu body", "1"),
                                                  liveArea(fixture.shell(), menu, menu.cardBounds()),
                                                  static_cast<float>(fixture.shell().canvasScale()));
            CHECK_MESSAGE(comparison.pass, comparison.error);
        }
        {
            // A touch screen adds Touch Settings before Manual.
            gallery::editor::TopBarFixture fixture(gallery::editor::TopBarView::TouchAppMenu, scale);
            checkOverlay("App menu", { "Touch screen" }, fixture.menu().controls());
        }
        {
            // A release build adds Check for Updates, and an offer adds View Release, before About Solstice.
            gallery::editor::TopBarFixture fixture(gallery::editor::TopBarView::UpdateAppMenu, scale);
            checkOverlay("App menu", { "Updates", "Update offer" }, fixture.menu().controls());
        }
        {
            gallery::editor::TopBarFixture fixture(gallery::editor::TopBarView::AudioMidi, scale);
            std::vector<std::string> inputs;
            for (const auto& input : gallery::editor::audioMidiFixture().inputs)
                inputs.push_back(input.name.toStdString());
            checkOverlay("Audio and MIDI settings", {}, fixture.audioMidi().controls(), inputs);
        }
        {
            gallery::editor::TopBarFixture fixture(gallery::editor::TopBarView::AudioMidiMaqam, scale);
            std::vector<std::string> inputs;
            for (const auto& input : gallery::editor::audioMidiFixture().inputs)
                inputs.push_back(input.name.toStdString());
            checkOverlay("Audio and MIDI settings", { "Maqam" }, fixture.audioMidi().controls(), inputs);
        }
        {
            gallery::editor::TopBarFixture fixture(gallery::editor::TopBarView::NewPreset, scale);
            std::vector<std::string> templates;
            for (const auto& item : gallery::editor::newPresetFixture().templates)
                templates.push_back(item.name.toStdString());
            checkOverlay("New preset", { "Dirty" }, fixture.newPreset().controls(), templates);
        }
    }
}

TEST_CASE("The SEABOARD page has only its four controls at the target bounds on both canvas scales")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto scale : { 1.0, 0.75 })
    {
        CAPTURE(scale);
        ui::AppShell shell;
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setDocument({ "Factory preset", false, false, true, "Equator2 Factory", "Save makes a copy." });
        shell.setSize(juce::roundToInt(1461 * scale), juce::roundToInt(972 * scale));
        ui::SeaboardPage page;
        page.setPresets({ { { "factory", "Factory preset" } }, "factory", "Factory preset" });
        shell.setSelectedTab(ui::EditorTab::Seaboard);
        shell.setPage(&page, ui::editorTabName(ui::EditorTab::Seaboard));

        // The page has no workspace, no preset banner, and no help panel. The top bar is the only chrome.
        CHECK(shell.workspace() == nullptr);
        CHECK_FALSE(shell.isPresetBannerVisible());
        CHECK(shell.helpPlace() == ui::HelpPlace::None);
        CHECK(shell.tabButton(ui::EditorTab::Seaboard).model().selected);

        // The contract rows are the focusable controls of the page, in Tab order. The box of the preset selector takes
        // the focus for the selector.
        const auto traverser = page.createKeyboardFocusTraverser();
        REQUIRE(traverser != nullptr);
        const auto focusable = traverser->getAllComponents(&page);
        REQUIRE(focusable.size() == 5);
        CHECK(page.keysSelector().isParentOf(focusable[0]));
        CHECK(page.presetSelector().isParentOf(focusable[1]));
        const std::vector<juce::Component*> controls { &page.keysSelector(), &page.presetSelector(), &page.octaveDown(), &page.surface(),
                                                       &page.octaveUp() };
        CHECK(std::equal(focusable.begin() + 2, focusable.end(), controls.begin() + 2));
        checkOverlay("Seaboard Block", { "All" }, controls);

        // The stage layer draws the body, so the body rectangle comes from the stage layer.
        const auto& stage = ui::tokens::canvas::seaboard::stage;
        const auto& body = ui::tokens::canvas::seaboard::body;
        checkArea(shell, page.stage(), { body.x - stage.x, body.y - stage.y, body.width, body.height },
                  measured("Seaboard", "Instrument body", "1"));
        checkRegions(shell, {
            { "Seaboard", "Stage", "1", &page.stage() },
            { "Seaboard", "Preset selector", "1", page.presetSelector().getParentComponent() },
            { "Seaboard", "Keys selector", "1", &page.keysSelector() },
            { "Seaboard", "Playing surface", "1", &page.surface() },
            { "Seaboard", "Octave chevrons", "1", &page.octaveDown() },
            { "Seaboard", "Octave chevrons", "2", &page.octaveUp() },
        });
        shell.setPage(nullptr, {});
    }
}
