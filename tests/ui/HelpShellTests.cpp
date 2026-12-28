#include <doctest/doctest.h>

#include "DesktopTest.h"
#include "GallerySection.h"
#include "GeneratedLayoutContract.h"
#include "components/ComboBox.h"
#include "components/Knob.h"
#include "components/SelectorMenu.h"
#include "components/Tooltip.h"
#include "editor/HelpFixture.h"
#include "editor/PresetBrowserFixture.h"
#include "editor/SaveAsFixture.h"
#include "editor/TopBarFixture.h"
#include "panels/AboutPanel.h"
#include "panels/AppMenu.h"
#include "panels/AudioMidiSettings.h"
#include "panels/ControlFactory.h"
#include "panels/CoverCropPanel.h"
#include "panels/GlobalPanel.h"
#include "panels/InstallConfirmation.h"
#include "panels/InstallPage.h"
#include "panels/LowerWorkspace.h"
#include "panels/ModulationPopup.h"
#include "panels/NewPresetPanel.h"
#include "panels/OnboardingView.h"
#include "panels/PresetBrowserPage.h"
#include "panels/SaveAsPanel.h"
#include "schema/ControlCatalog.h"
#include "shell/AppShell.h"
#include "theme/SolsticeTheme.h"

#include <algorithm>
#include <array>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOGDI
#define NOGDI
#endif
#include <windows.h>

namespace
{
using namespace solstice;
namespace tokens = ui::tokens;
using gallery::editor::HelpFixture;
using gallery::editor::HelpFixtureView;

constexpr std::array<double, 2> scales { 1.0, 0.75 };

// Surfaces that have no help yet. Each line names the #63 slice that adds the help and removes the line. #63 ends
// with this empty list, so each new surface must come with its help.
constexpr std::array<std::string_view, 0> pendingHelpSurfaces {};

// JUCE sends focus callbacks as posted messages. The test runs no message loop, so it dispatches them here.
void dispatchPostedMessages()
{
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != 0)
    {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
}

class ScopedCursor
{
public:
    ScopedCursor() : previous_(juce::Desktop::getMousePosition()) {}
    ~ScopedCursor() { moveTo(previous_); }

    void moveTo(juce::Point<int> position) { juce::Desktop::setMousePosition(position); }

private:
    juce::Point<int> previous_;
};

bool nativePointerCanReach(juce::Component& shell, juce::Point<int> position)
{
    const auto physical = juce::Desktop::getInstance().getDisplays().logicalToPhysical(position);
    auto* native = static_cast<HWND>(shell.getWindowHandle());
    if (native == nullptr)
        return false;

    const POINT point { physical.x, physical.y };
    return WindowFromPoint(point) == native;
}

juce::Rectangle<int> canvasArea(ui::AppShell& shell, juce::Component& component)
{
    return shell.canvas().getLocalArea(&component, component.getLocalBounds());
}

juce::Rectangle<int> infoPanel()
{
    return ui::canvasRectangle(tokens::canvas::info);
}

bool hasFocus(juce::Component& component)
{
    return component.hasKeyboardFocus(true);
}

// The SYNTH topic from the catalog, as the app registration gives it.
std::optional<ui::HelpModel> synthTopic(const juce::String& pageName, const juce::Component* modal)
{
    if (modal != nullptr || pageName != "SYNTH")
        return std::nullopt;
    return ui::helpModel(*ui::findHelp("page.synth"));
}

// A page with one plain knob. The knob has getTooltip text and no help model.
struct PlainPage final : public juce::Component
{
    PlainPage()
    {
        ui::ControlModel model;
        model.id = "Filter 1 Cutoff";
        model.label = "Cutoff";
        model.valueText = "1.1 kHz";
        knob.setModel(model);
        addAndMakeVisible(knob);
    }

    void resized() override { knob.setBounds(getLocalBounds().withSizeKeepingCentre(tokens::size::knobDiameter * 2, knob.preferredHeight())); }

    ui::Knob knob;
};

// The knob takes the keyboard focus on its inner slider.
juce::Component& sliderOf(ui::Knob& knob)
{
    for (auto* child : knob.getChildren())
        if (dynamic_cast<juce::Slider*>(child) != nullptr)
            return *child;
    return knob;
}

std::string text(const juce::var& value)
{
    return value.toString().toStdString();
}

juce::String fromView(std::string_view value)
{
    return juce::String::fromUTF8(value.data(), static_cast<int>(value.size()));
}

// The nearest help above a component, in the same order as the shell finds it.
std::optional<ui::HelpModel> nearestHelp(juce::Component& component)
{
    for (auto* item = &component; item != nullptr; item = item->getParentComponent())
        if (const auto* target = dynamic_cast<const ui::HelpTarget*>(item))
            if (auto model = target->helpModel())
                return model;
    return std::nullopt;
}

// A generated control resolves to the catalog entry of its schema ID, not to a page topic.
void checkCatalogHelp(const ui::HelpModel& help, const juce::String& id)
{
    CAPTURE(id.toStdString());
    CHECK(help.id == id);
    const auto* topic = ui::findHelp(id.toStdString());
    REQUIRE(topic != nullptr);
    CHECK(help.title == fromView(topic->title));
    CHECK(help.summary.isNotEmpty());
    CHECK(help.detail.isNotEmpty());
}

const ui::HelpNotice* findNotice(const ui::HelpModel& help, ui::HelpNoticeKind kind)
{
    for (const auto& notice : help.notices)
        if (notice.kind == kind)
            return &notice;
    return nullptr;
}

const ui::ControlSpec* firstSpec(const std::function<bool(const ui::ControlSpec&)>& match)
{
    for (const auto& spec : ui::controlCatalog())
        if (spec.placement != ui::ControlPlacement::Hidden && match(spec))
            return &spec;
    return nullptr;
}

void collect(juce::Component& component, std::vector<juce::Component*>& components)
{
    components.push_back(&component);
    for (auto* child : component.getChildren())
        collect(*child, components);
}
} // namespace

TEST_CASE("placeTooltip puts the bubble next to the anchor and rejects every position that does not fit")
{
    const juce::Rectangle<int> area { 0, 0, 400, 300 };
    const juce::Point<int> size { 100, 40 };

    // Below the anchor first, one xs gap from it.
    const auto below = ui::placeTooltip(size, { 150, 100, 40, 40 }, area, {});
    REQUIRE(below.has_value());
    CHECK(below->getY() == 140 + tokens::space::xs);
    CHECK(area.contains(*below));

    // An anchor at the bottom puts the bubble above it.
    const auto above = ui::placeTooltip(size, { 150, 250, 40, 40 }, area, {});
    REQUIRE(above.has_value());
    CHECK(above->getBottom() == 250 - tokens::space::xs);

    // A rectangle to avoid under the anchor moves the bubble to another side.
    const auto avoided = ui::placeTooltip(size, { 150, 100, 40, 40 }, area, { { 0, 140, 400, 60 } });
    REQUIRE(avoided.has_value());
    CHECK_FALSE(avoided->intersects(juce::Rectangle<int>{ 0, 140, 400, 60 }));

    // An anchor that fills the corner leaves no position. The bubble then does not show.
    CHECK_FALSE(ui::placeTooltip(size, { 0, 0, 380, 280 }, area, {}).has_value());
}

TEST_CASE("The shell tooltip is a canvas child that stays out of the accessibility tree and the focus order")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    HelpFixture fixture(HelpFixtureView::Control, 1.0);
    auto& tooltip = fixture.shell().tooltip();
    CHECK(tooltip.getParentComponent() == &fixture.shell().canvas());
    CHECK_FALSE(tooltip.isAccessible());
    CHECK_FALSE(tooltip.getWantsKeyboardFocus());
    CHECK(tooltip.getAccessibilityHandler() == nullptr);
}

TEST_CASE("A pointer topic shows in the Info panel at once and the tooltip after the delay at both scales")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    for (const auto scale : scales)
    {
        CAPTURE(scale);
        HelpFixture fixture(HelpFixtureView::PageTopic, scale);
        auto& shell = fixture.shell();
        auto& view = shell.helpView();
        auto& tooltip = shell.tooltip();
        // Leave the pinned page topic of the fixture first.
        view.keyPressed(juce::KeyPress(juce::KeyPress::F1Key));
        REQUIRE_FALSE(view.isVisible());

        shell.setPointerTarget(&fixture.probe().knob());
        REQUIRE(shell.helpTopic().has_value());
        CHECK(shell.helpTopic()->id == "fixture.filter2.cutoff");
        CHECK(shell.helpPlace() == ui::HelpPlace::InfoPanel);
        CHECK(view.isVisible());
        CHECK(view.getBounds() == infoPanel());
        CHECK(view.getParentComponent() == &shell.canvas());
        // The tooltip waits for the delay. The test ends the delay without wall time.
        CHECK(shell.isTooltipPending());
        CHECK_FALSE(tooltip.isVisible());
        REQUIRE(shell.showPendingTooltip());
        CHECK(tooltip.isVisible());
        CHECK(tooltip.text() == ui::tooltipText(gallery::editor::helpFixtureModel()));
        CHECK(tooltip.getWidth() <= tokens::size::tooltipMaxWidth);

        const auto bubble = tooltip.getBounds();
        CHECK(shell.canvas().getLocalBounds().contains(bubble));
        CHECK_FALSE(bubble.intersects(canvasArea(shell, fixture.probe())));
        CHECK_FALSE(bubble.intersects(view.getBounds()));
        // The canvas transform scales the bubble with the canvas.
        const auto shown = shell.getLocalArea(&tooltip, tooltip.getLocalBounds().toFloat());
        CHECK(shown.getWidth() == doctest::Approx(tooltip.getWidth() * scale).epsilon(0.01));

        // CP09: when the pointer leaves, HelpView hides and the mode readout of the Info panel shows again.
        shell.setPointerTarget(nullptr);
        CHECK_FALSE(shell.helpTopic().has_value());
        CHECK_FALSE(view.isVisible());
        CHECK_FALSE(tooltip.isVisible());
        CHECK_FALSE(shell.isTooltipPending());
    }
}

TEST_CASE("A pending tooltip does not show after its control, page, or overlay goes away")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    HelpFixture fixture(HelpFixtureView::Control, 1.0);
    auto& shell = fixture.shell();
    shell.hideTooltip();

    SUBCASE("the control hides")
    {
        shell.setPointerTarget(nullptr);
        shell.setPointerTarget(&fixture.probe().knob());
        REQUIRE(shell.isTooltipPending());
        fixture.probe().setVisible(false);
        CHECK_FALSE(shell.showPendingTooltip());
        CHECK_FALSE(shell.tooltip().isVisible());
    }

    SUBCASE("the page changes")
    {
        shell.setPointerTarget(nullptr);
        shell.setPointerTarget(&fixture.probe().knob());
        REQUIRE(shell.isTooltipPending());
        juce::Component other;
        shell.setPage(&other, "ROUTING");
        CHECK_FALSE(shell.isTooltipPending());
        CHECK_FALSE(shell.showPendingTooltip());
        CHECK_FALSE(shell.helpTopic().has_value());
        shell.setPage(nullptr, {});
    }

    SUBCASE("an overlay opens")
    {
        shell.setPointerTarget(nullptr);
        shell.setPointerTarget(&fixture.probe().knob());
        REQUIRE(shell.isTooltipPending());
        ui::AboutPanel about;
        shell.showModal(&about, &shell.wordmarkButton());
        CHECK_FALSE(shell.isTooltipPending());
        CHECK_FALSE(shell.showPendingTooltip());
        // Controls under the overlay give no topic.
        shell.setPointerTarget(&fixture.probe().knob());
        CHECK_FALSE(shell.helpTopic().has_value());
        CHECK_FALSE(shell.isTooltipPending());
        shell.closeModal();
    }
}

TEST_CASE("Escape hides the tooltip and the same target does not show it again")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    HelpFixture fixture(HelpFixtureView::Control, 1.0);
    auto& shell = fixture.shell();
    REQUIRE(shell.tooltip().isVisible());

    CHECK_FALSE(shell.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    CHECK_FALSE(shell.tooltip().isVisible());
    CHECK_FALSE(shell.isTooltipPending());
    // The topic stays in HelpView.
    CHECK(shell.helpView().isVisible());

    shell.setPointerTarget(&fixture.probe());
    CHECK_FALSE(shell.isTooltipPending());
    shell.setPointerTarget(&fixture.shell().saveAsButton());
    shell.setPointerTarget(&fixture.probe().knob());
    CHECK(shell.isTooltipPending());
}

TEST_CASE("A target at the canvas corner with no free position shows no tooltip")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    HelpFixture fixture(HelpFixtureView::Control, 1.0);
    auto& shell = fixture.shell();
    shell.setPointerTarget(nullptr);
    // The probe covers the whole canvas, so no side has room for the bubble.
    fixture.probe().setBounds(0, -tokens::canvas::topPanel.y, tokens::canvas::width, tokens::canvas::height);
    shell.setPointerTarget(&fixture.probe().knob());
    REQUIRE(shell.isTooltipPending());
    CHECK_FALSE(shell.showPendingTooltip());
    CHECK_FALSE(shell.tooltip().isVisible());
}

TEST_CASE("A control without a help model shows its getTooltip text and no HelpView")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    for (const auto scale : scales)
    {
        CAPTURE(scale);
        ui::AppShell shell;
        PlainPage page;
        ui::LowerWorkspace workspace;
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setPage(&page, "SYNTH", &workspace);
        shell.setSize(juce::roundToInt(tokens::canvas::width * scale), juce::roundToInt(tokens::canvas::height * scale));

        REQUIRE(page.knob.getTooltip().isNotEmpty());
        shell.setPointerTarget(&page.knob);
        CHECK_FALSE(shell.helpTopic().has_value());
        CHECK_FALSE(shell.helpView().isVisible());
        REQUIRE(shell.showPendingTooltip());
        CHECK(shell.tooltip().text() == page.knob.getTooltip());
        CHECK_FALSE(shell.tooltip().getBounds().intersects(canvasArea(shell, page.knob)));
        shell.setPage(nullptr, {});
    }
}

TEST_CASE("F1 pins the page topic with one announcement and F1 in HelpView returns")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    HelpFixture fixture(HelpFixtureView::PageTopic, 1.0);
    auto& shell = fixture.shell();
    auto& view = shell.helpView();

    REQUIRE(view.isVisible());
    REQUIRE(shell.helpTopic().has_value());
    CHECK(shell.helpTopic()->id == "page.synth");
    CHECK(view.announcementCount() == 1);

    // The pin keeps the topic while the pointer moves. A topic change makes no announcement.
    shell.setPointerTarget(&fixture.probe().knob());
    CHECK(shell.helpTopic()->id == "page.synth");
    CHECK(view.announcementCount() == 1);

    CHECK(view.keyPressed(juce::KeyPress(juce::KeyPress::F1Key)));
    REQUIRE(shell.helpTopic().has_value());
    CHECK(shell.helpTopic()->id == "fixture.filter2.cutoff");
    CHECK(view.announcementCount() == 1);
}

TEST_CASE("No overlay card covers the Info panel, so HelpView never hides an overlay control")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    HelpFixture fixture(HelpFixtureView::Control, 1.0);
    auto& shell = fixture.shell();
    shell.setPointerTarget(nullptr);

    ui::AboutPanel about;
    ui::AppMenu menu;
    ui::AudioMidiSettings audio;
    ui::CoverCropPanel crop;
    ui::GlobalPanel global;
    ui::InstallConfirmation confirmation;
    ui::ModulationPopup popup;
    ui::NewPresetPanel newPreset;

    const auto check = [&shell](juce::Component& panel, juce::Rectangle<int> card)
    {
        shell.showModal(&panel, &shell.menuButton());
        CHECK_FALSE(shell.canvas().getLocalArea(&panel, card).intersects(infoPanel()));
        CHECK(shell.helpPlace() == ui::HelpPlace::InfoPanel);
        // HelpView and the tooltip stay above the scrim.
        const auto& children = shell.canvas().getChildren();
        CHECK(children.indexOf(&shell.helpView()) > children.indexOf(&panel));
        CHECK(children.indexOf(&shell.tooltip()) > children.indexOf(&panel));
        shell.closeModal();
    };

    check(about, about.cardBounds());
    check(menu, menu.cardBounds());
    check(audio, audio.cardBounds());
    check(crop, crop.cardBounds());
    check(global, global.cardBounds());
    check(confirmation, confirmation.cardBounds());
    check(popup, popup.cardBounds());
    check(newPreset, newPreset.cardBounds());
    CHECK_FALSE(ui::canvasRectangle(tokens::canvas::unsaved::card).intersects(infoPanel()));
    CHECK_FALSE(ui::canvasRectangle(tokens::canvas::saveAs::tagColumn).intersects(infoPanel()));
    for (const auto& action : tokens::canvas::saveAs::actions)
        CHECK_FALSE(ui::canvasRectangle(action).intersects(infoPanel()));
}

TEST_CASE("INSTALL and onboarding end above the Help strip on the fixed canvas at both scales")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    for (const auto scale : scales)
    {
        for (const auto onboarding : { false, true })
        {
            CAPTURE(scale);
            CAPTURE(onboarding);
            ui::AppShell shell;
            juce::Component page;
            shell.setFixedCanvas(true);
            shell.setNavigationVisible(!onboarding);
            if (!onboarding)
                shell.setSelectedTab(ui::EditorTab::Install);
            shell.setPageHelp([](const juce::String& pageName, const juce::Component*) -> std::optional<ui::HelpModel>
            {
                const auto id = pageName == ui::OnboardingView::pageName ? "workflow.onboarding" : "page.install";
                return ui::helpModel(*ui::findHelp(id));
            });
            shell.setPage(&page, onboarding ? juce::String(ui::OnboardingView::pageName) : ui::editorTabName(ui::EditorTab::Install));
            shell.setSize(juce::roundToInt(tokens::canvas::width * scale), juce::roundToInt(tokens::canvas::height * scale));

            auto& view = shell.helpView();
            CHECK(shell.helpPlace() == ui::HelpPlace::Strip);
            REQUIRE(view.isVisible());
            REQUIRE(view.model().has_value());
            CHECK(view.model()->id == (onboarding ? "workflow.onboarding" : "page.install"));
            CHECK(text(view.getProperties()["solstice.page"]) == (onboarding ? "Onboarding" : "INSTALL"));
            CHECK(page.getBottom() <= view.getY());
            CHECK(view.getBottom() == shell.canvas().getHeight());
            CHECK(shell.pageBounds().getBottom() <= view.getY());
            shell.setPage(nullptr, {});
        }
    }
}

TEST_CASE("HelpView carries the Control help rows of the layout contract in each help place")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto row = [](std::string_view page, std::string_view region)
    {
        std::vector<layout_contract::Control> result;
        for (const auto& control : layout_contract::controls)
            if (control.page == page && control.region == region
                && (control.state == "Control help" || (control.state == "All" && control.label == "Help")))
                result.push_back(control);
        return result;
    };
    const auto check = [](ui::HelpView& view, const std::vector<layout_contract::Control>& expected)
    {
        REQUIRE(expected.size() == 1);
        const auto& properties = view.getProperties();
        CHECK(text(properties["solstice.page"]) == expected[0].page);
        CHECK(text(properties["solstice.region"]) == expected[0].region);
        CHECK(text(properties["solstice.side"]) == expected[0].side);
        CHECK(text(properties["solstice.occurrence"]) == expected[0].occurrence);
        CHECK(view.getTitle().toStdString() == expected[0].label);
        CHECK(text(properties["solstice.control"]) == expected[0].type);
    };

    HelpFixture fixture(HelpFixtureView::Control, 1.0);
    REQUIRE(fixture.shell().helpPlace() == ui::HelpPlace::InfoPanel);
    check(fixture.shell().helpView(), row("Lower workspace", "Footer/Info"));

    ui::HelpView view;
    view.setPlace(ui::HelpPlace::ModeBox);
    check(view, row("Preset browser", "Info"));
    view.setPlace(ui::HelpPlace::Strip, "INSTALL");
    check(view, row("INSTALL", "Help strip"));
    view.setPlace(ui::HelpPlace::Strip, "Onboarding");
    check(view, row("Onboarding", "Help strip"));
}

TEST_CASE("The list of surfaces without help is empty")
{
    // Slice D gives the last help, so no surface waits for help.
    CHECK(pendingHelpSurfaces.empty());
    // Slice B gives the page and dialog topics. The app registration reads these catalog entries.
    for (const auto id : { "page.synth", "page.routing", "page.effects", "page.install", "dialog.global", "workflow.open",
                           "workflow.save-as", "workflow.onboarding" })
    {
        CAPTURE(id);
        CHECK(ui::findHelp(id) != nullptr);
    }
}

TEST_CASE("Keyboard focus gives a topic, a click focus does not, and F1 moves into HelpView and back")
{
    // Keyboard focus and pointer events need a desktop peer.
    if (!test::desktopTestsEnabled())
        return;
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    HelpFixture fixture(HelpFixtureView::Control, 1.0);
    auto& shell = fixture.shell();
    auto& view = shell.helpView();
    shell.setPointerTarget(nullptr);

    SUBCASE("keyboard focus")
    {
        // The screen reader focus needs a native window.
        test::DesktopTestWindow window(shell);
        dispatchPostedMessages();
        auto& focusTarget = sliderOf(fixture.probe().knob());
        auto* handler = focusTarget.getAccessibilityHandler();
        REQUIRE(handler != nullptr);
        handler->grabFocus();
        dispatchPostedMessages();
        REQUIRE(shell.helpTopic().has_value());
        CHECK(shell.helpTopic()->id == "fixture.filter2.cutoff");
        CHECK(shell.isTooltipPending());

        // F1 pins the topic and moves the focus into HelpView. HelpView scrolls with the arrows.
        CHECK(shell.keyPressed(juce::KeyPress(juce::KeyPress::F1Key)));
        dispatchPostedMessages();
        CHECK(hasFocus(view));
        CHECK(view.announcementCount() == 1);
        CHECK(view.keyPressed(juce::KeyPress(juce::KeyPress::downKey)));

        // Escape in HelpView returns the focus to the same control.
        CHECK(view.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
        dispatchPostedMessages();
        CHECK(hasFocus(focusTarget));
        REQUIRE(shell.helpTopic().has_value());
        CHECK(shell.helpTopic()->id == "fixture.filter2.cutoff");
    }

    SUBCASE("a click focus and a drag")
    {
        test::PointerHost host(shell, true);
        dispatchPostedMessages();
        auto& knob = fixture.probe().knob();
        const auto centre = knob.getLocalBounds().getCentre().toFloat();
        host.send(knob, centre, false);
        host.send(knob, centre, true);
        dispatchPostedMessages();
        CHECK(shell.helpTopic().has_value());
        // During the drag the topic stays on the pressed control.
        host.send(shell.saveAsButton(), shell.saveAsButton().getLocalBounds().getCentre().toFloat(), true);
        REQUIRE(shell.helpTopic().has_value());
        CHECK(shell.helpTopic()->id == "fixture.filter2.cutoff");
        CHECK_FALSE(shell.isTooltipPending());

        // The release ends the drag. The click focus gives no topic, so the topic follows the pointer to SAVE AS.
        host.send(shell.saveAsButton(), shell.saveAsButton().getLocalBounds().getCentre().toFloat(), false);
        dispatchPostedMessages();
        REQUIRE(shell.helpTopic().has_value());
        CHECK(shell.helpTopic()->id == "file.save-as");
    }
}

TEST_CASE("GLOBAL: F1 puts HelpView above the scrim with focus and F1 returns to the same control")
{
    if (!test::desktopTestsEnabled())
        return;
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    HelpFixture fixture(HelpFixtureView::Control, 1.0);
    auto& shell = fixture.shell();
    auto& view = shell.helpView();
    CHECK(shell.helpPlace() == ui::HelpPlace::InfoPanel);
    CHECK(view.isVisible());
    shell.setPageHelp([](const juce::String&, const juce::Component* modal) -> std::optional<ui::HelpModel>
    {
        if (modal != nullptr)
            return ui::helpModel(*ui::findHelp("dialog.global"));
        return std::nullopt;
    });
    ui::GlobalPanel global;
    shell.setGlobalCallback([&shell, &global] { shell.showModal(&global, &shell.globalButton()); });
    // Windows can send a mouse move when the modal appears under the cursor. Keep this focus test outside the window.
    ScopedCursor cursor;
    shell.setTopLeftPosition(16, 16);
    cursor.moveTo({ 0, 0 });
    // The accessibility actions need a native window.
    test::DesktopTestWindow window(shell);
    window.activate();
    dispatchPostedMessages();
    shell.setPointerTarget(nullptr);

    auto& button = shell.globalButton();
    test::focus(button);
    dispatchPostedMessages();
    REQUIRE(hasFocus(button));

    // A press opens GLOBAL. The shell moves the focus to Close without selecting its help.
    REQUIRE(button.getAccessibilityHandler() != nullptr);
    REQUIRE(button.getAccessibilityHandler()->getActions().invoke(juce::AccessibilityActionType::press));
    dispatchPostedMessages();
    REQUIRE(shell.modal() == &global);
    CHECK_FALSE(view.isVisible());

    auto& close = global.closeButton();
    REQUIRE(close.getAccessibilityHandler() != nullptr);
    close.getAccessibilityHandler()->grabFocus();
    dispatchPostedMessages();

    CHECK(shell.keyPressed(juce::KeyPress(juce::KeyPress::F1Key)));
    dispatchPostedMessages();
    REQUIRE(view.isVisible());
    CHECK(hasFocus(view));
    CHECK(global.isParentOf(&close));
    const auto& children = shell.canvas().getChildren();
    CHECK(children.indexOf(&view) > children.indexOf(&global));

    // HelpView is not in the Tab order. Tab returns to the overlay.
    CHECK(view.keyPressed(juce::KeyPress(juce::KeyPress::tabKey)));
    dispatchPostedMessages();
    CHECK(hasFocus(global));

    CHECK(shell.keyPressed(juce::KeyPress(juce::KeyPress::F1Key)));
    dispatchPostedMessages();
    CHECK(hasFocus(view));
    CHECK(view.keyPressed(juce::KeyPress(juce::KeyPress::F1Key)));
    dispatchPostedMessages();
    CHECK(hasFocus(close));

    // GLOBAL closes. The focus that returns to GLOBAL selects no topic, so the mode readout shows.
    shell.closeModal();
    dispatchPostedMessages();
    CHECK(shell.modal() == nullptr);
    CHECK_FALSE(view.isVisible());
}

TEST_CASE("GLOBAL scrim shows the dialog topic on a deterministic pointer move")
{
    if (!test::desktopTestsEnabled())
        return;
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    HelpFixture fixture(HelpFixtureView::Control, 1.0);
    auto& shell = fixture.shell();
    auto& view = shell.helpView();
    ui::GlobalPanel global;
    test::PointerHost host(shell, true);
    shell.setPointerTarget(nullptr);

    shell.showModal(&global, &shell.globalButton());
    dispatchPostedMessages();
    CHECK_FALSE(view.isVisible());

    const auto point = global.getLocalArea(&shell.globalButton(), shell.globalButton().getLocalBounds()).getCentre().toFloat();
    REQUIRE(host.send(global, point, false));
    dispatchPostedMessages();
    REQUIRE(shell.helpTopic().has_value());
    CHECK(shell.helpTopic()->id == "dialog.global");
    CHECK(view.isVisible());

    shell.closeModal();
}

TEST_CASE("GLOBAL scrim handles a native Windows pointer move"
          * doctest::skip(!test::nativePointerTestsEnabled()))
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    HelpFixture fixture(HelpFixtureView::Control, 1.0);
    auto& shell = fixture.shell();
    auto& view = shell.helpView();
    ui::GlobalPanel global;
    ScopedCursor cursor;
    shell.setTopLeftPosition(16, 16);
    cursor.moveTo({ 0, 0 });
    test::DesktopTestWindow window(shell);
    window.activate();
    dispatchPostedMessages();
    shell.setPointerTarget(nullptr);

    const auto position = shell.globalButton().getScreenPosition() + shell.globalButton().getLocalBounds().getCentre();
    cursor.moveTo(position);
    dispatchPostedMessages();
    shell.showModal(&global, &shell.globalButton());
    CHECK_FALSE(view.isVisible());

    if (!nativePointerCanReach(shell, position))
        FAIL("Native pointer test unavailable: WindowFromPoint did not return the test window. "
             "Run the test on an unlocked, unobstructed desktop.");

    // The modal covers the same point as GLOBAL. Move the native cursor away and back to select the scrim.
    cursor.moveTo(position + juce::Point<int> { 1, 1 });
    dispatchPostedMessages();
    if (!nativePointerCanReach(shell, position))
        FAIL("Native pointer test unavailable: the test window lost the exact pointer window. "
             "Run the test on an unlocked, unobstructed desktop.");
    cursor.moveTo(position);
    dispatchPostedMessages();
    REQUIRE(shell.helpTopic().has_value());
    CHECK(shell.helpTopic()->id == "dialog.global");
    CHECK(view.isVisible());

    cursor.moveTo({ 0, 0 });
    dispatchPostedMessages();
    shell.closeModal();
}

TEST_CASE("GLOBAL keeps the mode readout when its default focus arrives after the peer gains focus")
{
    if (!test::desktopTestsEnabled())
        return;
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    HelpFixture fixture(HelpFixtureView::Control, 1.0);
    auto& shell = fixture.shell();
    auto& view = shell.helpView();
    ui::GlobalPanel global;
    test::PointerHost host(shell, true);
    shell.setPointerTarget(nullptr);
    test::focus(shell.globalButton());
    dispatchPostedMessages();
    REQUIRE(hasFocus(shell.globalButton()));

    REQUIRE(host.setFocused(false));
    shell.showModal(&global, &shell.globalButton());
    dispatchPostedMessages();
    REQUIRE(test::focusedComponent() == nullptr);
    CHECK_FALSE(view.isVisible());

    REQUIRE(host.setFocused(true));
    test::focus(global.closeButton());
    dispatchPostedMessages();
    REQUIRE(hasFocus(global.closeButton()));
    CHECK_FALSE(view.isVisible());

    // A later keyboard focus on Close still gives its topic.
    test::focus(shell.globalButton());
    dispatchPostedMessages();
    test::focus(global.closeButton());
    dispatchPostedMessages();
    REQUIRE(shell.helpTopic().has_value());
    CHECK(shell.helpTopic()->id == "global.close");
    shell.closeModal();
}

TEST_CASE("C-controls: each generated control resolves to its catalog entry with a summary and a detail")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    auto count = 0;
    for (const auto& spec : ui::controlCatalog())
    {
        if (spec.placement == ui::ControlPlacement::Hidden)
            continue;
        auto control = ui::makeControl(spec, ui::makeControlModel(spec, spec.fixtureValue), {});
        const auto help = nearestHelp(*control);
        REQUIRE(help.has_value());
        checkCatalogHelp(*help, fromView(spec.schemaId));
        CHECK(help->value.has_value());
        // The inner focus target resolves to the same topic, so pointer and keyboard give the same help.
        for (auto* child : control->getChildren())
        {
            const auto inner = nearestHelp(*child);
            REQUIRE(inner.has_value());
            CHECK(inner->id == help->id);
        }
        ++count;
    }
    CHECK(count > 0);
}

TEST_CASE("C-controls: the selector gallery resolves each visible control and each open choice to the catalog")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto& sections = gallery::gallerySections();
    const auto entry = std::find_if(sections.begin(), sections.end(),
                                    [](const auto& item) { return std::string_view(item.name) == "selector-menus"; });
    REQUIRE(entry != sections.end());
    auto section = entry->create();
    section->setSize(1024, section->heightForWidth(1024));

    std::vector<juce::Component*> components;
    collect(*section, components);
    auto controls = 0;
    auto menus = 0;
    ui::ComboBox* editable = nullptr;
    for (auto* component : components)
    {
        if (!component->isVisible())
            continue;
        if (const auto* model = ui::controlModel(*component))
        {
            const auto help = nearestHelp(*component);
            REQUIRE(help.has_value());
            checkCatalogHelp(*help, model->id);
            ++controls;
            auto* box = dynamic_cast<ui::ComboBox*>(component);
            if (editable == nullptr && box != nullptr && model->enabled && !model->readOnly)
                editable = box;
        }
        if (auto* menu = dynamic_cast<ui::ChoiceMenu*>(component))
        {
            // The static menu of a panel shows the help of the selector in the same panel.
            const auto* selector = std::find_if(menu->getParentComponent()->getChildren().begin(),
                                                menu->getParentComponent()->getChildren().end(),
                                                [](auto* child) { return ui::controlModel(*child) != nullptr; });
            REQUIRE(selector != menu->getParentComponent()->getChildren().end());
            for (auto index = 0; index < menu->choiceCount(); ++index)
            {
                const auto help = nearestHelp(menu->choice(index));
                REQUIRE(help.has_value());
                checkCatalogHelp(*help, ui::controlModel(**selector)->id);
            }
            ++menus;
        }
    }
    CHECK(controls >= 16);
    CHECK(menus == 12);

    // The popup choices are canvas children, not children of the selector. They carry the selector help.
    REQUIRE(editable != nullptr);
    editable->showMenu();
    auto* open = editable->openMenu();
    REQUIRE(open != nullptr);
    for (auto index = 0; index < open->choiceCount(); ++index)
    {
        const auto help = nearestHelp(open->choice(index));
        REQUIRE(help.has_value());
        CHECK(help->id == editable->model().id);
    }
}

TEST_CASE("C-controls: an unavailable control gives the reason of its state and the next action")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;

    SUBCASE("A field that Solstice does not edit shows a labeled stored value")
    {
        const auto* spec = firstSpec([](const ui::ControlSpec& item)
                                     { return item.editability == ui::Editability::ReadOnly && item.choices.empty(); });
        REQUIRE(spec != nullptr);
        const auto model = ui::makeControlModel(*spec, spec->fixtureValue);
        REQUIRE(model.help.has_value());
        const auto* notice = findNotice(*model.help, ui::HelpNoticeKind::Unsupported);
        REQUIRE(notice != nullptr);
        CHECK(notice->reason.isNotEmpty());
        CHECK(notice->nextAction.isNotEmpty());
        REQUIRE(model.help->value.has_value());
        CHECK(*model.help->value == "stored value " + model.exactText);
        CHECK(std::holds_alternative<std::monostate>(model.help->domain));
    }

    SUBCASE("An inactive dependency names the setting that turns the control on")
    {
        const auto* spec = firstSpec([](const ui::ControlSpec& item)
                                     { return item.editability == ui::Editability::Editable && !item.dependencies.empty(); });
        REQUIRE(spec != nullptr);
        CAPTURE(spec->schemaId);
        const auto dependency = ui::findHelp(spec->dependencies.front().fieldId);
        REQUIRE(dependency != nullptr);

        ui::FieldValue blocked { spec->fixtureValue };
        blocked.dependenciesHold = false;
        auto control = ui::makeControl(*spec, ui::makeControlModel(*spec, blocked), {});
        const auto help = nearestHelp(*control);
        REQUIRE(help.has_value());
        checkCatalogHelp(*help, fromView(spec->schemaId));
        const auto* notice = findNotice(*help, ui::HelpNoticeKind::DisabledDependency);
        REQUIRE(notice != nullptr);
        CHECK(notice->reason.contains(fromView(dependency->title)));
        CHECK(notice->nextAction.startsWith("Set " + fromView(dependency->title) + " to "));

        // The same control with its dependency active names the active mode and has no notice.
        const auto active = ui::makeControlModel(*spec, spec->fixtureValue);
        REQUIRE(active.help.has_value());
        CHECK(active.help->notices.empty());
        CHECK(active.help->detail.contains("Active because " + fromView(dependency->title) + " is "));
    }

    SUBCASE("An invalid entry gives the error and the accepted range")
    {
        const auto* spec = ui::findControl("Filter 1 Cutoff");
        REQUIRE(spec != nullptr);
        ui::FieldValue field { 0.6 };
        field.error = "Enter a number.";
        const auto model = ui::makeControlModel(*spec, field);
        REQUIRE(model.help.has_value());
        const auto* notice = findNotice(*model.help, ui::HelpNoticeKind::InvalidInput);
        REQUIRE(notice != nullptr);
        CHECK(notice->reason == "Enter a number.");
        CHECK(notice->nextAction == "Enter a value from 20 Hz to 15.0 kHz.");
        const auto* endpoints = std::get_if<ui::HelpEndpoints>(&model.help->domain);
        REQUIRE(endpoints != nullptr);
        CHECK(endpoints->minimum == "20 Hz");
        CHECK(endpoints->maximum == "15.0 kHz");
        CHECK(endpoints->lowEffect.isNotEmpty());
        CHECK(endpoints->highEffect.isNotEmpty());
    }

    SUBCASE("An owner notice comes first and reaches the accessible description")
    {
        const auto* spec = ui::findControl("Filter 1 Cutoff");
        REQUIRE(spec != nullptr);
        ui::FieldValue field { 0.6 };
        field.notices.push_back({ ui::HelpNoticeKind::PlayOnly, "The preset is play-only.",
                                  "Use Save As to open an editable copy." });
        auto model = ui::makeControlModel(*spec, field);
        model.readOnly = true;
        ui::Knob knob;
        knob.setModel(model);
        const auto help = knob.helpModel();
        REQUIRE(help.has_value());
        REQUIRE_FALSE(help->notices.empty());
        CHECK(help->notices.front().kind == ui::HelpNoticeKind::PlayOnly);
        const auto description = sliderOf(knob).getDescription();
        CHECK(description.contains("The preset is play-only. Use Save As to open an editable copy."));
        CHECK(description.contains(help->summary));
    }

    SUBCASE("A selector lists its choices")
    {
        const auto* spec = ui::findControl("Filter 1 Type");
        REQUIRE(spec != nullptr);
        const auto model = ui::makeControlModel(*spec, spec->fixtureValue);
        REQUIRE(model.help.has_value());
        const auto* choices = std::get_if<ui::HelpChoices>(&model.help->domain);
        REQUIRE(choices != nullptr);
        CHECK(choices->labels.contains("LP24"));
    }
}

TEST_CASE("C-controls: a generated knob gives its catalog topic to the Info panel and the tooltip")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto* spec = ui::findControl("Filter 1 Cutoff");
    REQUIRE(spec != nullptr);
    ui::AppShell shell;
    PlainPage page;
    ui::LowerWorkspace workspace;
    ui::setControlModel(page.knob, ui::makeControlModel(*spec, 0.6));
    shell.setFixedCanvas(true);
    shell.setNavigationVisible(true);
    shell.setPage(&page, "SYNTH", &workspace);
    shell.setSize(tokens::canvas::width, tokens::canvas::height);

    shell.setPointerTarget(&sliderOf(page.knob));
    const auto topic = shell.helpTopic();
    REQUIRE(topic.has_value());
    checkCatalogHelp(*topic, "Filter 1 Cutoff");
    REQUIRE(topic->value.has_value());
    CHECK(topic->value->isNotEmpty());
    CHECK(shell.helpView().isVisible());
    REQUIRE(shell.showPendingTooltip());
    CHECK(shell.tooltip().text() == ui::tooltipText(*topic));
    shell.setPage(nullptr, {});
}

TEST_CASE("C-controls: reading the help and the accessible description of a generated control sends no action")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const std::array<const ui::ControlSpec*, 4> specs {
        ui::findControl("Filter 1 Cutoff"),
        ui::findControl("Filter 1 Type"),
        firstSpec([](const ui::ControlSpec& item) { return item.kind == ui::ControlKind::Toggle; }),
        firstSpec([](const ui::ControlSpec& item) { return item.kind == ui::ControlKind::Stepper && item.choices.empty(); }),
    };

    auto events = 0;
    auto handlers = 0;
    for (const auto* spec : specs)
    {
        REQUIRE(spec != nullptr);
        CAPTURE(spec->schemaId);
        auto control = ui::makeControl(*spec, ui::makeControlModel(*spec, spec->fixtureValue),
                                       [&events](const ui::ControlEvent&) { ++events; });
        const auto before = *ui::controlModel(*control);

        std::vector<juce::Component*> components;
        collect(*control, components);
        auto described = false;
        for (auto* component : components)
        {
            if (const auto* target = dynamic_cast<const ui::HelpTarget*>(component))
                if (const auto help = target->helpModel())
                {
                    (void) ui::tooltipText(*help);
                    (void) ui::helpText(*help);
                }
            const auto handler = component->createAccessibilityHandler();
            if (handler == nullptr)
                continue;
            ++handlers;
            (void) handler->getTitle();
            (void) handler->getHelp();
            const auto description = handler->getDescription();
            described = described || description.contains(ui::controlModel(*control)->help->summary);
            if (auto* value = handler->getValueInterface())
                (void) value->getCurrentValueAsString();
        }
        CHECK(described);
        CHECK(ui::controlModel(*control)->value == before.value);
    }
    CHECK(handlers > 0);
    CHECK(events == 0);
}
TEST_CASE("C-controls: a locked preset gives the owner reason and no dependency reason")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto* spec = firstSpec([](const ui::ControlSpec& item)
                                 { return item.editability == ui::Editability::Editable && !item.dependencies.empty(); });
    REQUIRE(spec != nullptr);
    ui::FieldValue field { spec->fixtureValue };
    field.dependenciesHold = false;
    field.presetLocked = true;
    field.notices.push_back({ ui::HelpNoticeKind::PlayOnly, "The preset is play-only.",
                              "Use Save As to open an editable copy." });
    const auto model = ui::makeControlModel(*spec, field);
    CHECK_FALSE(model.enabled);
    REQUIRE(model.help.has_value());
    REQUIRE(model.help->notices.size() == 1);
    CHECK(model.help->notices.front().kind == ui::HelpNoticeKind::PlayOnly);
    CHECK(findNotice(*model.help, ui::HelpNoticeKind::DisabledDependency) == nullptr);

    // The same field in an editable preset gives the dependency reason.
    field.presetLocked = false;
    field.notices.clear();
    const auto unlocked = ui::makeControlModel(*spec, field);
    REQUIRE(unlocked.help.has_value());
    CHECK(findNotice(*unlocked.help, ui::HelpNoticeKind::DisabledDependency) != nullptr);
}

TEST_CASE("C-controls: a disabled control keeps a focusable help target that accepts no edit")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const std::array<const ui::ControlSpec*, 4> specs {
        ui::findControl("Filter 1 Cutoff"),
        ui::findControl("Filter 1 Type"),
        firstSpec([](const ui::ControlSpec& item) { return item.kind == ui::ControlKind::Toggle; }),
        firstSpec([](const ui::ControlSpec& item) { return item.kind == ui::ControlKind::Stepper && item.choices.empty(); }),
    };

    for (const auto* spec : specs)
    {
        REQUIRE(spec != nullptr);
        CAPTURE(spec->schemaId);
        ui::FieldValue blocked { spec->fixtureValue };
        blocked.dependenciesHold = false;
        auto events = 0;
        auto control = ui::makeControl(*spec, ui::makeControlModel(*spec, blocked),
                                       [&events](const ui::ControlEvent&) { ++events; });
        control->setSize(tokens::size::knobDiameter * 3, ui::controlPreferredHeight(*control));
        const auto* model = ui::controlModel(*control);
        REQUIRE(model != nullptr);
        CHECK_FALSE(model->enabled);

        // The primitive stays enabled and takes the focus. Each editing child is disabled.
        CHECK(control->isEnabled());
        CHECK(control->getWantsKeyboardFocus());
        for (auto* child : control->getChildren())
            CHECK_FALSE(child->isEnabled());

        // A screen reader reads the label, the help, and the value. The handler offers no action.
        const auto handler = control->createAccessibilityHandler();
        REQUIRE(handler != nullptr);
        CHECK(handler->getRole() == juce::AccessibilityRole::group);
        CHECK(handler->getTitle() == model->label);
        const auto* notice = findNotice(*model->help, ui::HelpNoticeKind::DisabledDependency);
        REQUIRE(notice != nullptr);
        CHECK(handler->getDescription().contains(notice->reason));
        CHECK(handler->getDescription().contains(model->help->summary));
        for (const auto action : { juce::AccessibilityActionType::press, juce::AccessibilityActionType::toggle,
                                   juce::AccessibilityActionType::showMenu })
            CHECK_FALSE(handler->getActions().contains(action));
        auto* value = handler->getValueInterface();
        REQUIRE(value != nullptr);
        CHECK(value->isReadOnly());
        CHECK(value->getCurrentValueAsString().isNotEmpty());
        value->setValueAsString("1");

        // The keys of the focused primitive send no edit.
        for (const auto key : { juce::KeyPress::upKey, juce::KeyPress::downKey, juce::KeyPress::deleteKey,
                                juce::KeyPress::returnKey, juce::KeyPress::spaceKey })
            control->keyPressed(juce::KeyPress(key));
        CHECK(events == 0);

        // The help target resolves from the primitive itself.
        const auto help = nearestHelp(*control);
        REQUIRE(help.has_value());
        checkCatalogHelp(*help, fromView(spec->schemaId));

        // An active control gives the focus back to its editing child.
        ui::setControlModel(*control, ui::makeControlModel(*spec, spec->fixtureValue));
        CHECK_FALSE(control->getWantsKeyboardFocus());
        CHECK(control->createAccessibilityHandler()->getRole() == juce::AccessibilityRole::ignored);
        for (auto* child : control->getChildren())
            CHECK(child->isEnabled());
    }
}

TEST_CASE("C-controls: keyboard focus on a disabled control shows its help")
{
    if (!test::desktopTestsEnabled())
        return;
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto* spec = ui::findControl("Filter 1 Cutoff");
    REQUIRE(spec != nullptr);
    ui::AppShell shell;
    PlainPage page;
    ui::LowerWorkspace workspace;
    ui::FieldValue blocked { 0.6 };
    blocked.dependenciesHold = false;
    page.knob.setModel(ui::makeControlModel(*spec, blocked));
    shell.setFixedCanvas(true);
    shell.setNavigationVisible(true);
    shell.setPage(&page, "SYNTH", &workspace);
    shell.setSize(tokens::canvas::width, tokens::canvas::height);
    shell.setPointerTarget(nullptr);
    test::DesktopTestWindow window(shell);
    dispatchPostedMessages();

    auto* handler = page.knob.getAccessibilityHandler();
    REQUIRE(handler != nullptr);
    CHECK_FALSE(handler->isIgnored());
    handler->grabFocus();
    dispatchPostedMessages();
    CHECK(hasFocus(page.knob));
    const auto topic = shell.helpTopic();
    REQUIRE(topic.has_value());
    checkCatalogHelp(*topic, "Filter 1 Cutoff");
    CHECK(findNotice(*topic, ui::HelpNoticeKind::DisabledDependency) != nullptr);
    shell.setPage(nullptr, {});
}

TEST_CASE("C-controls: each popup choice has the accessible description of its selector")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto* spec = ui::findControl("Filter 1 Type");
    REQUIRE(spec != nullptr);
    juce::Component parent;
    parent.setSize(tokens::canvas::width, tokens::canvas::height);
    auto control = ui::makeControl(*spec, ui::makeControlModel(*spec, spec->fixtureValue), {});
    parent.addAndMakeVisible(*control);
    control->setBounds(0, 0, tokens::size::knobDiameter * 3, ui::controlPreferredHeight(*control));
    auto* box = dynamic_cast<ui::ComboBox*>(control.get());
    REQUIRE(box != nullptr);

    box->showMenu();
    auto* menu = box->openMenu();
    REQUIRE(menu != nullptr);
    REQUIRE(menu->choiceCount() > 0);
    const auto& summary = box->model().help->summary;
    for (auto index = 0; index < menu->choiceCount(); ++index)
    {
        const auto handler = static_cast<juce::Component&>(menu->choice(index)).createAccessibilityHandler();
        REQUIRE(handler != nullptr);
        CHECK(handler->getDescription().contains(summary));
    }
}

namespace
{

using gallery::editor::TopBarFixture;
using gallery::editor::TopBarView;

// The help topic that the shell gives for a pointer over the component.
std::optional<ui::HelpModel> pointerTopic(ui::AppShell& shell, juce::Component& component)
{
    shell.setPointerTarget(nullptr);
    shell.setPointerTarget(&component);
    return shell.helpTopic();
}

void checkCatalogTopic(const std::optional<ui::HelpModel>& topic, const juce::String& id)
{
    REQUIRE(topic.has_value());
    CHECK(topic->id == id);
    const auto* spec = ui::findHelp(id.toStdString());
    REQUIRE(spec != nullptr);
    CHECK(topic->summary.isNotEmpty());
    CHECK(topic->detail.isNotEmpty());
}

// Each visible control that a user can press or focus, below root. The shell walk skips the page, the workspace,
// and the help surfaces.
void collectControls(juce::Component& root, const std::vector<const juce::Component*>& skip,
                     std::vector<juce::Component*>& controls)
{
    for (auto* child : root.getChildren())
    {
        if (!child->isVisible() || std::find(skip.begin(), skip.end(), child) != skip.end())
            continue;
        if (child->getWantsKeyboardFocus() || dynamic_cast<juce::Button*>(child) != nullptr)
            controls.push_back(child);
        collectControls(*child, skip, controls);
    }
}

std::vector<juce::Component*> topBarControls(ui::AppShell& shell)
{
    std::vector<juce::Component*> controls;
    collectControls(shell.canvas(), { shell.page(), shell.workspace(), &shell.helpView(), &shell.tooltip(), shell.modal() },
                    controls);
    return controls;
}

std::vector<juce::Component*> modalControls(ui::AppShell& shell)
{
    std::vector<juce::Component*> controls;
    REQUIRE(shell.modal() != nullptr);
    collectControls(*shell.modal(), {}, controls);
    return controls;
}

// It returns a copy, because the callers pass a temporary topic.
ui::HelpNotice onlyNotice(const std::optional<ui::HelpModel>& topic)
{
    REQUIRE(topic.has_value());
    REQUIRE(topic->notices.size() == 1);
    return topic->notices.front();
}
} // namespace

TEST_CASE("C-top-bar: each top bar control gives its catalog topic at both scales")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    for (const auto scale : scales)
    {
        CAPTURE(scale);
        TopBarFixture fixture(TopBarView::HostError, scale);
        auto& shell = fixture.shell();

        std::vector<std::pair<juce::Component*, juce::String>> expected {
            { &shell.wordmarkButton(), "wordmark" },     { &shell.globalButton(), "global" },
            { &shell.previousButton(), "preset.previous" }, { &shell.nextButton(), "preset.next" },
            { &shell.presetName(), "preset.name" },     { &shell.saveButton(), "file.save" },
            { &shell.saveAsButton(), "file.save-as" },  { &shell.newButton(), "file.new" },
            { &shell.undoButton(), "history.undo" },    { &shell.redoButton(), "history.redo" },
            { &shell.analyzerButton(), "monitor.analyzer" }, { &shell.masterKnob(), "master" },
            { &shell.midiResetButton(), "midi.reset" }, { &shell.menuButton(), "menu" },
            { &shell.installButton(), "tab.install" },  { &shell.hostBadge(), "host.status" },
            { &shell.selectPluginButton(), "host.select" },
            { &shell.tabButton(ui::EditorTab::Seaboard), "tab.seaboard" },
        };
        for (const auto tab : ui::editorTabs)
            expected.push_back({ &shell.tabButton(tab), ui::editorTabId(tab) });

        for (auto& [component, id] : expected)
        {
            CAPTURE(id);
            REQUIRE(component->isVisible());
            checkCatalogTopic(pointerTopic(shell, *component), id);
        }

        // No visible top bar control is without help, including the inner parts of the primitives.
        for (auto* control : topBarControls(shell))
        {
            CAPTURE(control->getTitle());
            CAPTURE(control->getName());
            const auto topic = pointerTopic(shell, *control);
            REQUIRE(topic.has_value());
            checkCatalogTopic(topic, topic->id);
        }

        // The value gives the full name that the slot cuts, with the unsaved marker.
        CHECK(pointerTopic(shell, shell.presetName())->value->startsWith("A preset name that is longer than the preset slot can show"));
        CHECK(pointerTopic(shell, shell.analyzerButton())->value.has_value());
        CHECK(pointerTopic(shell, shell.masterKnob())->value == juce::String("80%"));
    }
}

TEST_CASE("C-top-bar: each dialog and menu control gives its catalog topic and the card gives the dialog topic")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const std::array<std::pair<TopBarView, const char*>, 6> dialogs { {
        { TopBarView::About, "dialog.about" },
        { TopBarView::AppMenu, "dialog.app-menu" },
        { TopBarView::AudioMidi, "dialog.audio-midi" },
        { TopBarView::NewPreset, "dialog.new-preset" },
        { TopBarView::PluginAppMenu, "dialog.app-menu" },
        { TopBarView::MidiSettings, "dialog.midi-settings" },
    } };
    for (const auto scale : scales)
        for (const auto& [view, dialogId] : dialogs)
        {
            CAPTURE(scale);
            CAPTURE(dialogId);
            TopBarFixture fixture(view, scale);
            auto& shell = fixture.shell();
            REQUIRE(shell.modal() != nullptr);
            checkCatalogTopic(pointerTopic(shell, *shell.modal()), dialogId);
            // The controls under the modal give no topic.
            CHECK_FALSE(pointerTopic(shell, shell.saveAsButton()).has_value());

            const auto controls = modalControls(shell);
            REQUIRE_FALSE(controls.empty());
            for (auto* control : controls)
            {
                CAPTURE(control->getTitle());
                const auto topic = pointerTopic(shell, *control);
                REQUIRE(topic.has_value());
                CHECK(topic->id != juce::String(dialogId));
                checkCatalogTopic(topic, topic->id);
            }
        }

    TopBarFixture about(TopBarView::About, 1.0);
    checkCatalogTopic(pointerTopic(about.shell(), about.about().closeButton()), "about.close");
    checkCatalogTopic(pointerTopic(about.shell(), about.about().licensesLink()), "about.licenses");
    checkCatalogTopic(pointerTopic(about.shell(), about.about().repositoryLink()), "about.repository");
    checkCatalogTopic(pointerTopic(about.shell(), about.about().issuesLink()), "about.issues");

    TopBarFixture menu(TopBarView::AppMenu, 1.0);
    std::set<juce::String> menuIds;
    for (auto* control : menu.menu().controls())
        menuIds.insert(pointerTopic(menu.shell(), *control)->id);
    CHECK(menuIds == std::set<juce::String> {
        "menu.open", "menu.audio-midi", "menu.roli-setup", "menu.engine-solstice",
        "menu.engine-vst3", "menu.select-vst3", "menu.manual", "menu.support", "menu.about" });

    TopBarFixture pluginMenu(TopBarView::PluginAppMenu, 1.0);
    std::set<juce::String> pluginMenuIds;
    for (auto* control : pluginMenu.menu().controls())
        pluginMenuIds.insert(pointerTopic(pluginMenu.shell(), *control)->id);
    // The plug-in plays only its own engine, so its menu has no engine rows.
    CHECK(pluginMenuIds == std::set<juce::String> { "menu.open", "menu.midi-settings", "menu.manual",
                                                    "menu.support", "menu.about" });

    TopBarFixture midi(TopBarView::MidiSettings, 1.0);
    std::set<juce::String> midiIds;
    for (auto* control : midi.midiSettings().controls())
        midiIds.insert(pointerTopic(midi.shell(), *control)->id);
    CHECK(midiIds == std::set<juce::String> { "midi.mpe", "midi.mpeZone", "midi.mpeMemberChannels", "midi.tuningMode", "midi-settings.reset", "midi-settings.done" });

    TopBarFixture maqam(TopBarView::MidiSettingsMaqam, 1.0);
    std::set<juce::String> maqamIds;
    for (auto* control : maqam.midiSettings().controls())
        maqamIds.insert(pointerTopic(maqam.shell(), *control)->id);
    CHECK(maqamIds == std::set<juce::String> { "midi.mpe", "midi.mpeZone", "midi.mpeMemberChannels", "midi.tuningMode",
                                               "midi.maqamProfile", "midi.maqamTonic", "midi-settings.reset",
                                               "midi-settings.done" });
    const auto profile = pointerTopic(maqam.shell(), maqam.midiSettings().maqamProfileSelector());
    CHECK(profile->value == juce::String("Rast (Upper Rast)"));

    TopBarFixture audio(TopBarView::AudioMidi, 1.0);
    auto& settings = audio.audioMidi();
    std::set<juce::String> audioIds;
    for (auto* control : settings.controls())
        audioIds.insert(pointerTopic(audio.shell(), *control)->id);
    for (const auto* id : { "audio.driver", "audio.device", "audio.sampleRate", "audio.bufferSize", "audio.test-tone",
                            "audio.meter", "midi.mpe", "midi.mpeZone", "midi.mpeMemberChannels", "midi.tuningMode", "midi.input",
                            "audio.reset", "audio.done" })
    {
        CAPTURE(id);
        CHECK(audioIds.count(id) == 1);
    }
    const auto driver = pointerTopic(audio.shell(), *settings.controls().front());
    CHECK(driver->value == juce::String("Windows Audio"));
    CHECK(std::holds_alternative<ui::HelpChoices>(driver->domain));
    CHECK(pointerTopic(audio.shell(), settings.meter())->id == "audio.meter");

    TopBarFixture newPreset(TopBarView::NewPreset, 1.0);
    std::set<juce::String> newIds;
    for (auto* control : newPreset.newPreset().controls())
        newIds.insert(pointerTopic(newPreset.shell(), *control)->id);
    // The unsaved note is text, so it gives the dialog topic.
    CHECK(newIds == std::set<juce::String> { "new.blank", "new.template", "new.cancel", "new.create", "dialog.new-preset" });
}

TEST_CASE("C-top-bar: an unavailable control gives the reason and the next action in its help")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TopBarFixture fixture(TopBarView::Editor, 1.0);
    auto& shell = fixture.shell();

    // The fixture has no preset library and no redo step.
    for (auto* step : { static_cast<juce::Component*>(&shell.previousButton()), static_cast<juce::Component*>(&shell.nextButton()) })
    {
        REQUIRE_FALSE(step->isEnabled());
        const auto& notice = onlyNotice(pointerTopic(shell, *step));
        CHECK(notice.reason == shell.topBarModel().stepReason);
        CHECK(notice.nextAction == shell.topBarModel().stepAction);
        CHECK(notice.nextAction.isNotEmpty());
    }
    REQUIRE_FALSE(shell.redoButton().isEnabled());
    CHECK(onlyNotice(pointerTopic(shell, shell.redoButton())).nextAction.isNotEmpty());
    CHECK(pointerTopic(shell, shell.undoButton())->notices.empty());
    CHECK(pointerTopic(shell, shell.hostBadge())->notices.empty());
    CHECK_FALSE(shell.selectPluginButton().isVisible());

    // The app gives a notice for a read-only preset. Undo and Redo show it in place of the empty history text.
    auto model = shell.topBarModel();
    model.canUndo = false;
    model.canRedo = false;
    model.historyNotice = ui::HelpNotice { ui::HelpNoticeKind::PlayOnly, "Read-only.", "Use SAVE AS." };
    model.master.enabled = false;
    shell.setTopBarModel(model);
    for (auto* history : { &shell.undoButton(), &shell.redoButton() })
    {
        const auto& notice = onlyNotice(pointerTopic(shell, *history));
        CHECK(notice.kind == ui::HelpNoticeKind::PlayOnly);
        CHECK(notice.reason == "Read-only.");
        CHECK(notice.nextAction == "Use SAVE AS.");
    }
    const auto& master = onlyNotice(pointerTopic(shell, shell.masterKnob()));
    CHECK(master.reason == "The audio engine is not ready, so the app has no output level.");
    CHECK(master.nextAction == "Wait for the engine to be ready.");
    CHECK(pointerTopic(shell, shell.masterKnob())->detail.contains("active audio engine"));
    CHECK(pointerTopic(shell, shell.midiResetButton())->detail.contains("active audio engine"));

    shell.setHostStatus({ ui::HostState::Error, "VST3 Error", "The VST3 bundle is not patched." });
    const auto host = pointerTopic(shell, shell.hostBadge());
    CHECK(onlyNotice(host).reason == "The VST3 bundle is not patched.");
    CHECK(onlyNotice(host).nextAction.isNotEmpty());
    REQUIRE(shell.showPendingTooltip());
    CHECK(shell.tooltip().text().contains("The VST3 bundle is not patched."));
    CHECK(shell.tooltip().text() == ui::tooltipText(*host));

    shell.setHostStatus({ ui::HostState::Loading, "VST3 Loading", {} });
    const auto& loading = onlyNotice(pointerTopic(shell, shell.hostBadge()));
    CHECK(loading.reason.contains("audio engine"));
    CHECK(loading.nextAction == "Wait for the engine to be ready.");
}

TEST_CASE("C-top-bar: unavailable dialog controls give the reason and the next action in their help")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    {
        TopBarFixture fixture(TopBarView::AudioMidi, 1.0);
        auto& settings = fixture.audioMidi();
        auto model = gallery::editor::audioMidiFixture();
        model.available = false;
        model.unavailableText = "Audio output opens when the VST3 plugin is ready.";
        model.unavailableAction = "Close this dialog and wait for VST3 Ready.";
        model.mpe.enabled = false;
        settings.setModel(model);

        const auto controls = settings.controls();
        for (std::size_t index = 0; index < 4; ++index)
        {
            CAPTURE(index);
            const auto& notice = onlyNotice(pointerTopic(fixture.shell(), *controls[index]));
            CHECK(notice.reason == model.unavailableText);
            CHECK(notice.nextAction == model.unavailableAction);
        }
        CHECK(onlyNotice(pointerTopic(fixture.shell(), settings.testToneButton())).nextAction == model.unavailableAction);
        for (auto* selector : { &settings.zoneSelector(), &settings.channelSelector() })
        {
            const auto& notice = onlyNotice(pointerTopic(fixture.shell(), *selector));
            CHECK(notice.reason.isNotEmpty());
            CHECK(notice.nextAction.isNotEmpty());
        }
        CHECK(pointerTopic(fixture.shell(), settings.mpeToggle())->value == juce::String("Off"));
    }
}

TEST_CASE("C-top-bar: reading the help and the accessible text of each control sends no action")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    for (const auto view : { TopBarView::HostError, TopBarView::About, TopBarView::AppMenu, TopBarView::AudioMidi,
                             TopBarView::NewPreset })
    {
        CAPTURE(static_cast<int>(view));
        TopBarFixture fixture(view, 1.0);
        auto& shell = fixture.shell();
        int actions { 0 };
        shell.setTabCallback([&actions](ui::EditorTab) { ++actions; });
        shell.setGlobalCallback([&actions] { ++actions; });
        shell.setDocumentCallback([&actions](ui::DocumentCommand) { ++actions; });
        shell.setCommandCallback([&actions](ui::TopBarCommand) { ++actions; });
        shell.setMasterCallback([&actions](const ui::ControlEvent&) { ++actions; });
        shell.setSelectPluginCallback([&actions] { ++actions; });
        fixture.about().setActionCallback([&actions](const ui::AboutAction&) { ++actions; });
        fixture.menu().setCommandCallback([&actions](ui::AppMenuCommand) { ++actions; });
        fixture.audioMidi().setActionCallback([&actions](const ui::AudioMidiAction&) { ++actions; });
        fixture.newPreset().setActionCallback([&actions](const ui::NewPresetAction&) { ++actions; });

        auto controls = shell.modal() != nullptr ? modalControls(shell) : topBarControls(shell);
        int read { 0 };
        for (auto* control : controls)
        {
            for (auto* item = control; item != nullptr && item != &shell.canvas(); item = item->getParentComponent())
                if (const auto* target = dynamic_cast<const ui::HelpTarget*>(item); target != nullptr)
                    if (const auto help = target->helpModel(); help.has_value())
                    {
                        CHECK(ui::tooltipText(*help).isNotEmpty());
                        CHECK(ui::helpText(*help).isNotEmpty());
                        ++read;
                    }
            // A screen reader reads the help from the accessibility handler of the control.
            const auto handler = control->createAccessibilityHandler();
            REQUIRE(handler != nullptr);
            CHECK(handler->getDescription().isNotEmpty());
            juce::ignoreUnused(handler->getTitle(), handler->getHelp());
            pointerTopic(shell, *control);
        }
        shell.setPointerTarget(nullptr);
        CHECK(read >= static_cast<int>(controls.size()));
        CHECK(actions == 0);
    }
}


TEST_CASE("C-top-bar: a selector with no options or no selection names no value in its help")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TopBarFixture fixture(TopBarView::AudioMidi, 1.0);
    auto& settings = fixture.audioMidi();
    auto model = gallery::editor::audioMidiFixture();
    model.driver = {};
    model.device = { model.device.options, -1 };
    settings.setModel(model);

    const auto controls = settings.controls();
    for (std::size_t index = 0; index < 2; ++index)
    {
        CAPTURE(index);
        const auto topic = pointerTopic(fixture.shell(), *controls[index]);
        REQUIRE(topic.has_value());
        CHECK((!topic->value.has_value() || topic->value->isNotEmpty()));
        const auto firstLine = ui::tooltipText(*topic).upToFirstOccurrenceOf("\n", false, false);
        CHECK_FALSE(firstLine.trimEnd().endsWith(":"));
        CHECK_FALSE(ui::helpText(*topic).contains(": \n"));
    }
}

TEST_CASE("C-top-bar: a disabled button gives its notice and its help to the accessibility handler")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto checkDescription = [](juce::Component& control, const ui::HelpModel& topic)
    {
        CAPTURE(topic.id);
        const auto handler = control.createAccessibilityHandler();
        REQUIRE(handler != nullptr);
        const auto description = handler->getDescription();
        CHECK(description.contains(topic.summary));
        CHECK(description.contains(topic.detail));
        for (const auto& notice : topic.notices)
        {
            CHECK(description.contains(notice.reason));
            CHECK(description.contains(notice.nextAction));
        }
    };

    TopBarFixture fixture(TopBarView::Editor, 1.0);
    auto& shell = fixture.shell();
    auto model = shell.topBarModel();
    model.canUndo = false;
    model.canRedo = false;
    model.historyNotice = ui::HelpNotice { ui::HelpNoticeKind::PlayOnly, "Read-only.", "Use SAVE AS." };
    model.master.enabled = false;
    shell.setTopBarModel(model);
    for (auto* button : { &shell.undoButton(), &shell.redoButton(), &shell.previousButton(), &shell.nextButton() })
    {
        REQUIRE_FALSE(button->isEnabled());
        const auto topic = pointerTopic(shell, *button);
        REQUIRE(topic.has_value());
        REQUIRE_FALSE(topic->notices.empty());
        checkDescription(*button, *topic);
    }
    CHECK(static_cast<juce::Component&>(shell.undoButton()).createAccessibilityHandler()->getDescription().startsWith(
        "Play-only. Read-only. Use SAVE AS."));

    // An unavailable MASTER knob keeps the focus, so a keyboard user can reach its help.
    auto& master = shell.masterKnob();
    const auto masterTopic = pointerTopic(shell, master);
    REQUIRE(masterTopic.has_value());
    CHECK(master.getWantsKeyboardFocus());
    checkDescription(master, *masterTopic);

    TopBarFixture audio(TopBarView::AudioMidi, 1.0);
    auto settingsModel = gallery::editor::audioMidiFixture();
    settingsModel.available = false;
    settingsModel.unavailableText = "Audio output opens when the VST3 plugin is ready.";
    settingsModel.unavailableAction = "Close this dialog and wait for VST3 Ready.";
    audio.audioMidi().setModel(settingsModel);
    auto& testTone = audio.audioMidi().testToneButton();
    REQUIRE_FALSE(testTone.isEnabled());
    checkDescription(testTone, *pointerTopic(audio.shell(), testTone));
}

namespace
{
// The catalog ID of an INSTALL control. Most component IDs are the catalog IDs. The others map here.
std::optional<juce::String> installHelpId(const juce::String& id)
{
    static const std::vector<std::pair<juce::String, juce::String>> renamed {
        { "install.details.manifestId", "install.details.pack-id" },
        { "install.details.selectImage", "install.details.select-image" },
        { "install.presets.selectAll", "install.presets.select-all" },
        { "install.presets.addFromFile", "install.presets.add-from-file" },
        { "install.target.roli-setup", "install.target.setup" },
    };
    for (const auto& [component, help] : renamed)
        if (id == component)
            return help;
    for (const auto* row : { "install.library.pack", "install.presets.preset", "install.presets.type" })
        if (id.startsWith(juce::String(row) + "."))
            return juce::String(row);
    if (id.startsWith("install.") && ui::findHelp(id.toStdString()) != nullptr)
        return id;
    return std::nullopt;
}

// The catalog ID of the nearest ancestor with an INSTALL component ID. A clear button or an editor inside a field
// takes the ID of its field.
std::optional<juce::String> expectedInstallHelp(juce::Component& control)
{
    for (auto* item = &control; item != nullptr; item = item->getParentComponent())
        if (auto id = installHelpId(item->getComponentID()))
            return id;
    return std::nullopt;
}

// True when the component and each parent up to root are visible. The test shell has no desktop peer, so isShowing()
// is always false.
bool visibleIn(const juce::Component& component, const juce::Component& root)
{
    for (const auto* item = &component; item != nullptr && item != &root; item = item->getParentComponent())
        if (!item->isVisible())
            return false;
    return true;
}

juce::Component& byId(juce::Component& root, const juce::String& id)
{
    std::vector<juce::Component*> all;
    collect(root, all);
    for (auto* component : all)
        if (component->getComponentID() == id)
            return *component;
    FAIL("No component " << id.toStdString());
    throw std::logic_error("unreachable");
}

struct InstallShell
{
    explicit InstallShell(double scale, ui::InstallPageModel model = ui::makeInstallPageModel(ui::soundpackWorkspaceFixture()))
    {
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setSelectedTab(ui::EditorTab::Install);
        shell.setPageHelp([this](const juce::String&, const juce::Component*) { return page.pageHelp(); });
        page.setModel(std::move(model));
        page.setActionCallback([this](const ui::InstallPageAction&) { ++actions; });
        shell.setPage(&page, ui::editorTabName(ui::EditorTab::Install));
        shell.setSize(juce::roundToInt(tokens::canvas::width * scale), juce::roundToInt(tokens::canvas::height * scale));
    }

    ~InstallShell() { shell.setPage(nullptr, {}); }

    std::vector<juce::Component*> controls()
    {
        std::vector<juce::Component*> result;
        collectControls(page, {}, result);
        return result;
    }

    ui::AppShell shell;
    ui::InstallPage page;
    int actions { 0 };
};

ui::OnboardingTargetViewModel onboardingTarget(const char* label, ui::TargetState state)
{
    return { label, "C:\\Program Files\\ROLI\\ROLI Studio Player", "1.4.1", state, "a1b2c3d4", ui::BackupState::None };
}

// The onboarding states of mock 00 and mock 40: original files, a missing folder, and the Change button.
ui::OnboardingViewModel onboardingState(bool recovery, bool busy)
{
    ui::OnboardingViewModel model;
    model.exeTarget = onboardingTarget("ROLI Studio Player.exe", ui::TargetState::Original);
    model.vst3Target = onboardingTarget("ROLI Studio Player.vst3", ui::TargetState::Original);
    model.folders = { { { "Soundpacks", "C:\\Users\\Public\\Documents\\ROLI\\Soundpacks", ui::FolderState::Ready, false },
                        { "Equator2 presets", "C:\\Users\\me\\Documents\\Equator2", ui::FolderState::Missing, true } } };
    model.pendingRecovery = recovery;
    model.busy = busy;
    model.progress = busy ? 0.4 : 0.0;
    model.progressText = busy ? "Patching ROLI Studio Player.exe" : "";
    return model;
}

struct OnboardingShell
{
    explicit OnboardingShell(const ui::OnboardingViewModel& model, double scale = 1.0)
    {
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(false);
        shell.setPageHelp([this](const juce::String&, const juce::Component*) { return page.pageHelp(); });
        page.setViewModel(model);
        page.setActionCallback([this](const ui::OnboardingActionEvent&) { ++actions; });
        shell.setPage(&page, ui::OnboardingView::pageName);
        shell.setSize(juce::roundToInt(tokens::canvas::width * scale), juce::roundToInt(tokens::canvas::height * scale));
    }

    ~OnboardingShell() { shell.setPage(nullptr, {}); }

    // Each visible button and each file and folder row. A row is a help target and not a focus stop.
    std::vector<juce::Component*> controls()
    {
        std::vector<juce::Component*> result;
        collectControls(page, {}, result);
        std::vector<juce::Component*> all;
        collect(page, all);
        for (auto* component : all)
            if (const auto* target = dynamic_cast<const ui::HelpTarget*>(component); target != nullptr
                && visibleIn(*component, page) && target->helpModel().has_value()
                && dynamic_cast<juce::Button*>(component) == nullptr)
                result.push_back(component);
        return result;
    }

    juce::Button& button(const juce::String& text)
    {
        std::vector<juce::Component*> all;
        collect(page, all);
        for (auto* component : all)
            if (auto* item = dynamic_cast<juce::Button*>(component); item != nullptr && item->getButtonText() == text
                && visibleIn(*item, page))
                return *item;
        FAIL("No button " << text.toStdString());
        throw std::logic_error("unreachable");
    }

    ui::AppShell shell;
    ui::OnboardingView page;
    int actions { 0 };
};

std::optional<juce::String> expectedOnboardingHelp(juce::Component& control)
{
    if (auto* button = dynamic_cast<juce::Button*>(&control))
    {
        static const std::vector<std::pair<juce::String, juce::String>> buttons {
            { "Patch (administrator needed)", "onboarding.patch" },
            { "Recover Original Files", "onboarding.recover" },
            { "Create Folders", "onboarding.create-folders" },
            { "Check Again", "onboarding.retry" },
            { "Return to Editor", "onboarding.continue" },
            { "Change", "onboarding.change-folder" },
        };
        for (const auto& [label, help] : buttons)
            if (button->getButtonText() == label)
                return help;
        return std::nullopt;
    }
    if (control.getTitle() == "ROLI Studio Player.exe")
        return juce::String("onboarding.exe");
    if (control.getTitle() == "ROLI Studio Player.vst3")
        return juce::String("onboarding.vst3");
    if (control.getTitle() == "Soundpacks" || control.getTitle() == "Equator2 presets")
        return juce::String("onboarding.folder");
    return std::nullopt;
}

// The accessible description gives the summary, the detail, and each notice of the help. An inner part that is out of
// the accessibility tree, such as the check box of a row, leaves the description to the component that owns the help.
void checkAccessibleHelp(juce::Component& control, const ui::HelpModel& help)
{
    CAPTURE(help.id.toStdString());
    auto* owner = &control;
    while (owner != nullptr && dynamic_cast<const ui::HelpTarget*>(owner) == nullptr)
        owner = owner->getParentComponent();
    REQUIRE(owner != nullptr);
    const auto handler = owner->createAccessibilityHandler();
    REQUIRE(handler != nullptr);
    const auto description = handler->getDescription();
    CHECK(description.contains(help.summary));
    CHECK(description.contains(help.detail));
    for (const auto& notice : help.notices)
    {
        CHECK(description.contains(notice.reason));
        CHECK(description.contains(notice.nextAction));
    }
}

void checkNotice(const std::optional<ui::HelpModel>& topic, const juce::String& reason, const juce::String& nextAction)
{
    REQUIRE(topic.has_value());
    CAPTURE(topic->id.toStdString());
    const auto* notice = findNotice(*topic, ui::HelpNoticeKind::DisabledDependency);
    REQUIRE(notice != nullptr);
    CHECK(notice->reason == reason);
    CHECK(notice->nextAction == nextAction);
}
} // namespace

TEST_CASE("C-workflow: each INSTALL control gives its catalog topic at both scales")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    for (const auto scale : scales)
    {
        CAPTURE(scale);
        InstallShell fixture(scale);
        std::set<juce::String> seen;
        const auto controls = fixture.controls();
        REQUIRE(controls.size() > 20);
        for (auto* control : controls)
        {
            CAPTURE(control->getComponentID().toStdString());
            CAPTURE(control->getTitle().toStdString());
            const auto expected = expectedInstallHelp(*control);
            REQUIRE(expected.has_value());
            const auto topic = pointerTopic(fixture.shell, *control);
            REQUIRE(topic.has_value());
            CHECK(topic->id != "page.install");
            checkCatalogHelp(*topic, *expected);
            seen.insert(*expected);
        }

        // The patch badges take no focus. The pointer still finds their help.
        std::vector<juce::Component*> all;
        collect(fixture.page, all);
        for (auto* component : all)
            if (auto* badge = dynamic_cast<ui::StatusBadge*>(component); badge != nullptr && visibleIn(*badge, fixture.page)
                && badge->text().contains("Studio Player"))
            {
                const auto topic = pointerTopic(fixture.shell, *badge);
                REQUIRE(topic.has_value());
                checkCatalogHelp(*topic, "install.target.patch");
                CHECK(topic->value == badge->text());
                seen.insert(topic->id);
            }

        for (const auto* id : { "install.library.new", "install.library.duplicate", "install.library.delete",
                                "install.library.import", "install.library.pack", "install.details.name",
                                "install.details.pack-id", "install.details.version", "install.details.author",
                                "install.details.description", "install.details.select-image", "install.details.crop",
                                "install.details.save", "install.presets.search", "install.presets.select-all",
                                "install.presets.clear", "install.presets.add-from-file", "install.presets.preset",
                                "install.presets.type", "install.target.destination", "install.target.policy",
                                "install.target.install", "install.target.patch" })
        {
            CAPTURE(std::string(id));
            CHECK(seen.count(id) == 1);
        }

        // With no target, the strip explains the page.
        fixture.shell.setPointerTarget(nullptr);
        REQUIRE(fixture.shell.helpView().model().has_value());
        CHECK(fixture.shell.helpView().model()->id == "page.install");
        CHECK(fixture.actions == 0);
    }
}

TEST_CASE("C-workflow: an unavailable INSTALL control gives the reason and the next action")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    auto running = ui::makeInstallPageModel(ui::soundpackWorkspaceFixture());
    running.library.enabled = false;
    running.details.enabled = false;
    running.presets.enabled = false;
    running.target.installing = true;
    InstallShell fixture(1.0, running);

    int disabled { 0 };
    for (auto* control : fixture.controls())
    {
        if (control->isEnabled() || dynamic_cast<juce::Button*>(control) == nullptr)
            continue;
        CAPTURE(control->getComponentID().toStdString());
        const auto topic = pointerTopic(fixture.shell, *control);
        REQUIRE(topic.has_value());
        checkCatalogHelp(*topic, *expectedInstallHelp(*control));
        REQUIRE_FALSE(topic->notices.empty());
        CHECK(topic->notices.front().reason.isNotEmpty());
        CHECK(topic->notices.front().nextAction == "Wait for the install to end.");
        checkAccessibleHelp(*control, *topic);
        ++disabled;
    }
    CHECK(disabled >= 8);
    checkNotice(fixture.page.pageHelp(), "Solstice is installing the selected packs.", "Wait for the install to end.");

    // Each rule gives its own reason.
    auto model = ui::makeInstallPageModel(ui::soundpackWorkspaceFixture());
    model.target.selectedPackIds.clear();
    model.details.coverArt = {};
    model.details.canSave = false;
    fixture.page.setModel(model);
    auto& install = byId(fixture.page, "install.target.install");
    REQUIRE_FALSE(install.isEnabled());
    checkNotice(pointerTopic(fixture.shell, install), "No pack is selected.", "Select one or more packs in the library.");
    checkNotice(fixture.page.pageHelp(), "No pack is selected.", "Select one or more packs in the library.");
    checkAccessibleHelp(install, *pointerTopic(fixture.shell, install));
    checkNotice(pointerTopic(fixture.shell, byId(fixture.page, "install.details.crop")),
                "The pack has no cover art.", "Use Select Image to add an image.");
    const auto save = pointerTopic(fixture.shell, byId(fixture.page, "install.details.save"));
    checkNotice(save, "The pack has no unsaved changes.", {});

    // The strip shows the page topic with the reason when the pointer leaves the controls.
    fixture.shell.setPointerTarget(nullptr);
    REQUIRE(fixture.shell.helpView().model().has_value());
    CHECK(fixture.shell.helpView().model()->id == "page.install");
    CHECK(fixture.shell.helpView().model()->notices.size() == 1);
    CHECK(fixture.actions == 0);
}

TEST_CASE("C-workflow: each crop control gives its catalog topic and a reason when there is no image")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    ui::CoverCropPanel panel;
    int actions { 0 };
    panel.setEventCallback([&actions](const ui::CoverCropEvent&) { ++actions; });
    panel.setSize(1200, 800);

    const std::vector<std::pair<juce::Component*, juce::String>> expected {
        { &panel.cropEditor(), "crop.frame" },   { &panel.zoomSlider(), "crop.zoom" },
        { &panel.resetButton(), "crop.reset" },  { &panel.cancelButton(), "crop.cancel" },
        { &panel.applyButton(), "crop.apply" },  { &panel.closeButton(), "crop.close" },
    };

    // With no image, each crop control gives the reason. Cancel and Close stay available.
    for (const auto& [control, id] : expected)
    {
        CAPTURE(id.toStdString());
        const auto help = nearestHelp(*control);
        REQUIRE(help.has_value());
        checkCatalogHelp(*help, id);
        const auto available = id == "crop.cancel" || id == "crop.close";
        CHECK(help->notices.empty() == available);
        if (!available)
            checkNotice(help, "The pack has no cover art.", "Use Select Image to add an image.");
    }
    for (auto* button : { static_cast<juce::Component*>(&panel.resetButton()), static_cast<juce::Component*>(&panel.applyButton()) })
        checkAccessibleHelp(*button, *nearestHelp(*button));

    ui::CoverCropModel model;
    model.id = "crop";
    model.image = juce::Image(juce::Image::RGB, 130, 200, true);
    model.sourceWidth = 130;
    model.sourceHeight = 200;
    model.sourceName = "cover.png";
    panel.setModel(model);

    // Each visible control and each crop handle resolves to its own entry.
    std::vector<juce::Component*> controls;
    collectControls(panel, {}, controls);
    REQUIRE(controls.size() >= expected.size());
    for (auto* control : controls)
    {
        CAPTURE(control->getTitle().toStdString());
        const auto help = nearestHelp(*control);
        REQUIRE(help.has_value());
        CHECK(help->id.startsWith("crop."));
        CHECK(help->notices.empty());
        checkCatalogHelp(*help, help->id);
    }
    for (const auto corner : ui::cropCorners)
        checkCatalogHelp(*nearestHelp(panel.cropEditor().handle(corner)), "crop.frame");
    CHECK(actions == 0);
}

TEST_CASE("C-workflow: each onboarding control gives its catalog topic in the default, recovery, and busy states")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    for (const auto scale : scales)
    {
        for (const auto [recovery, busy] : { std::pair { false, false }, std::pair { true, false }, std::pair { false, true } })
        {
            CAPTURE(scale);
            CAPTURE(recovery);
            CAPTURE(busy);
            OnboardingShell fixture(onboardingState(recovery, busy), scale);
            std::set<juce::String> seen;
            for (auto* control : fixture.controls())
            {
                CAPTURE(control->getTitle().toStdString());
                const auto expected = expectedOnboardingHelp(*control);
                REQUIRE(expected.has_value());
                const auto topic = pointerTopic(fixture.shell, *control);
                REQUIRE(topic.has_value());
                CHECK(topic->id != "workflow.onboarding");
                checkCatalogHelp(*topic, *expected);
                seen.insert(*expected);
            }
            for (const auto* id : { "onboarding.exe", "onboarding.vst3", "onboarding.folder", "onboarding.change-folder",
                                    "onboarding.patch", "onboarding.create-folders", "onboarding.continue" })
            {
                CAPTURE(std::string(id));
                CHECK(seen.count(id) == 1);
            }
            CHECK(seen.count("onboarding.recover") == (recovery ? 1u : 0u));

            fixture.shell.setPointerTarget(nullptr);
            REQUIRE(fixture.shell.helpView().model().has_value());
            CHECK(fixture.shell.helpView().model()->id == "workflow.onboarding");
            CHECK(fixture.actions == 0);
        }
    }
}

TEST_CASE("C-workflow: an unavailable onboarding control gives the reason and the next action")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    {
        // Mock 00: the files are original, but native playback can use the editor.
        OnboardingShell fixture(onboardingState(false, false));
        auto& next = fixture.button("Return to Editor");
        REQUIRE(next.isEnabled());
        const auto topic = pointerTopic(fixture.shell, next);
        CHECK(topic->notices.empty());
        checkAccessibleHelp(next, *topic);
        CHECK(fixture.page.pageHelp()->notices.empty());
        CHECK(pointerTopic(fixture.shell, fixture.button("Patch (administrator needed)"))->notices.empty());
    }
    {
        // Mock 40: setup stopped, so Patch and Continue wait for the recovery.
        OnboardingShell fixture(onboardingState(true, false));
        auto& patch = fixture.button("Patch (administrator needed)");
        REQUIRE_FALSE(patch.isEnabled());
        checkNotice(pointerTopic(fixture.shell, patch), "Setup stopped before it was complete.",
                    "Recover the original files first.");
        checkAccessibleHelp(patch, *pointerTopic(fixture.shell, patch));
        checkNotice(pointerTopic(fixture.shell, fixture.button("Return to Editor")),
                    "Setup stopped before it was complete.", "Recover the original files.");
        CHECK(pointerTopic(fixture.shell, fixture.button("Recover Original Files"))->notices.empty());
    }
    {
        // A running task blocks each action.
        OnboardingShell fixture(onboardingState(false, true));
        for (const auto* label : { "Patch (administrator needed)", "Create Folders", "Change" })
        {
            CAPTURE(std::string(label));
            auto& button = fixture.button(label);
            REQUIRE_FALSE(button.isEnabled());
            const auto topic = pointerTopic(fixture.shell, button);
            checkNotice(topic, "Setup is running.", "Wait for the current task to end.");
            checkAccessibleHelp(button, *topic);
        }
    }
    {
        // A folder path that is not valid blocks Create Folders.
        auto model = onboardingState(false, false);
        model.folders[0].state = ui::FolderState::Invalid;
        OnboardingShell fixture(model);
        auto& create = fixture.button("Create Folders");
        REQUIRE_FALSE(create.isEnabled());
        checkNotice(pointerTopic(fixture.shell, create), "A folder path is not valid.", "Change the folder that is not valid.");
        CHECK(fixture.actions == 0);
    }
}

TEST_CASE("C-workflow: reading the help and the accessible description of each control sends no action")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto read = [](ui::AppShell& shell, const std::vector<juce::Component*>& controls)
    {
        for (auto* control : controls)
        {
            if (const auto help = nearestHelp(*control))
            {
                CHECK(ui::tooltipText(*help).isNotEmpty());
                CHECK(ui::helpText(*help).isNotEmpty());
            }
            if (const auto handler = control->createAccessibilityHandler())
                juce::ignoreUnused(handler->getTitle(), handler->getDescription(), handler->getHelp());
            pointerTopic(shell, *control);
        }
        shell.setPointerTarget(nullptr);
    };

    InstallShell install(1.0);
    read(install.shell, install.controls());
    CHECK(install.actions == 0);

    for (const auto recovery : { false, true })
    {
        OnboardingShell onboarding(onboardingState(recovery, false));
        read(onboarding.shell, onboarding.controls());
        CHECK(onboarding.actions == 0);
    }

    ui::CoverCropPanel panel;
    int cropActions { 0 };
    panel.setEventCallback([&cropActions](const ui::CoverCropEvent&) { ++cropActions; });
    std::vector<juce::Component*> controls;
    collectControls(panel, {}, controls);
    for (auto* control : controls)
    {
        juce::ignoreUnused(nearestHelp(*control));
        if (const auto handler = control->createAccessibilityHandler())
            juce::ignoreUnused(handler->getDescription());
    }
    CHECK(cropActions == 0);
}

namespace
{
// The catalog IDs that start with prefix.
std::set<juce::String> catalogIds(std::string_view prefix)
{
    std::set<juce::String> ids;
    for (const auto& topic : ui::helpCatalog())
        if (topic.id.substr(0, prefix.size()) == prefix)
            ids.insert(fromView(topic.id));
    return ids;
}

// Each visible control and each help target with a model below root. A row or an area is a help target and not
// always a focus stop. A scroll viewport only holds the rows and the tiles, so it is not a control.
std::vector<juce::Component*> helpControls(juce::Component& root)
{
    std::vector<juce::Component*> result;
    collectControls(root, {}, result);
    result.erase(std::remove_if(result.begin(), result.end(),
                                [](juce::Component* item) { return dynamic_cast<juce::Viewport*>(item) != nullptr; }),
                 result.end());
    std::vector<juce::Component*> all;
    collect(root, all);
    for (auto* component : all)
        if (const auto* target = dynamic_cast<const ui::HelpTarget*>(component); target != nullptr
            && visibleIn(*component, root) && target->helpModel().has_value()
            && std::find(result.begin(), result.end(), component) == result.end())
            result.push_back(component);
    return result;
}

// Shows one gallery browser state on the fixed canvas the same way as the app, and counts each action.
struct BrowserShell
{
    explicit BrowserShell(std::string_view name, std::vector<ui::HelpNotice> auditionNotices = {})
    {
        for (auto& candidate : gallery::editor::presetBrowserStates())
            if (candidate.name == name)
                state = candidate;
        REQUIRE(state.name != nullptr);
        state.model.auditionNotices = std::move(auditionNotices);
        page.setModel(state.model);
        if (!state.playlist.empty())
            page.openPlaylist(state.playlist);
        page.showView(state.view);
        page.setActionCallback([this](const ui::PresetBrowserPageAction&) { ++actions; });
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        if (state.document.bannerText.isNotEmpty())
            shell.setDocument(state.document);
        banner = state.document.bannerText.isEmpty() ? 0 : tokens::canvas::presetBanner.height;
        shell.setPage(&page, "PRESETS", nullptr);
        shell.setSize(tokens::canvas::width, tokens::canvas::height + banner);
    }

    ~BrowserShell() { shell.setPage(nullptr, {}); }

    juce::Component& row(std::size_t index)
    {
        return byId(page, juce::String::fromUTF8(state.model.library.rows[index].id.c_str()));
    }

    gallery::editor::PresetBrowserState state { nullptr, {} };
    ui::AppShell shell;
    ui::PresetBrowserPage page;
    int banner { 0 };
    int actions { 0 };
};

// True when the component or a child has an accessible description with the summary and each notice of the help. A
// knob gives the description to its inner slider.
bool describes(juce::Component& component, const ui::HelpModel& help)
{
    std::vector<juce::Component*> all;
    collect(component, all);
    for (const auto* item : all)
    {
        const auto description = item->getDescription();
        auto complete = description.contains(help.summary);
        for (const auto& notice : help.notices)
            complete = complete && description.contains(notice.reason) && description.contains(notice.nextAction);
        if (complete)
            return true;
    }
    return false;
}

constexpr std::array<std::string_view, 6> browserStates { "browser", "browser-read-error", "playlists", "edit-playlist",
                                                          "read-only", "factory" };

ui::HelpNotice auditionNotice()
{
    return { ui::HelpNoticeKind::LivePerformance, "The VST3 audition engine is not ready.", "Wait for VST3 Ready." };
}

// Shows SAVE AS over a page the same way as the top bar, and counts each action.
struct SaveAsShell
{
    explicit SaveAsShell(ui::SaveAsModel model)
    {
        panel.setModel(std::move(model));
        panel.setActionCallback([this](const ui::SaveAsAction&) { ++actions; });
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setPage(&page, "SYNTH");
        shell.setSize(tokens::canvas::width, tokens::canvas::height);
        shell.showModal(&panel, &shell.saveAsButton());
    }

    ~SaveAsShell()
    {
        shell.closeModal();
        shell.setPage(nullptr, {});
    }

    PlainPage page;
    ui::SaveAsPanel panel;
    ui::AppShell shell;
    int actions { 0 };
};
} // namespace

TEST_CASE("D: each preset browser control, row, heart, chip, macro, and the piano gives its catalog topic")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    std::set<juce::String> seen;
    for (const auto name : browserStates)
    {
        CAPTURE(std::string(name));
        BrowserShell fixture(name);
        CHECK(fixture.shell.helpPlace() == ui::HelpPlace::ModeBox);
        const auto controls = helpControls(fixture.page);
        REQUIRE_FALSE(controls.empty());
        for (auto* control : controls)
        {
            CAPTURE(control->getComponentID().toStdString());
            CAPTURE(control->getTitle().toStdString());
            CAPTURE(std::string(typeid(*control).name()));
            CAPTURE(control->getParentComponent()->getComponentID().toStdString());
            const auto topic = pointerTopic(fixture.shell, *control);
            REQUIRE(topic.has_value());
            CHECK(topic->id.startsWith("browser."));
            checkCatalogTopic(topic, topic->id);
            seen.insert(topic->id);
        }
        fixture.shell.setPointerTarget(nullptr);
    }
    // The six states show each browser topic of the catalog at least one time.
    CHECK(seen == catalogIds("browser."));
}

TEST_CASE("D: pointing at a row shows its help in the mode box and leaving shows the mode values")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    for (const auto* name : { "browser", "factory" })
    {
        CAPTURE(name);
        BrowserShell fixture(name);
        auto& view = fixture.shell.helpView();
        const auto box = ui::canvasRectangle(tokens::canvas::browser::modeBox).translated(0, fixture.banner);
        CHECK(canvasArea(fixture.shell, fixture.page.modeBox()) == box);

        fixture.shell.setPointerTarget(&fixture.row(0));
        const auto topic = fixture.shell.helpTopic();
        REQUIRE(topic.has_value());
        CHECK(topic->id == "browser.preset");
        CHECK(topic->value == juce::String::fromUTF8(fixture.state.model.library.rows[0].name.c_str()));
        CHECK(view.isVisible());
        CHECK(view.getBounds() == box);
        CHECK(view.getParentComponent() == &fixture.shell.canvas());

        fixture.shell.setPointerTarget(nullptr);
        CHECK_FALSE(fixture.shell.helpTopic().has_value());
        CHECK_FALSE(view.isVisible());
        CHECK(fixture.page.modeBox().isVisible());
        CHECK(fixture.actions == 0);
    }
}

TEST_CASE("D: factory rows are editable, and play-only and unreadable rows give their reason and the next action")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    BrowserShell library("browser");
    const auto editable = pointerTopic(library.shell, library.row(0));
    REQUIRE(editable.has_value());
    CHECK(editable->notices.empty());

    // A factory preset is editable in place, so its row has no notice.
    const auto factory = pointerTopic(library.shell, library.row(8));
    REQUIRE(factory.has_value());
    CHECK(factory->notices.empty());
    const auto playOnlyTopic = pointerTopic(library.shell, library.row(9));
    const auto& playOnly = onlyNotice(playOnlyTopic);
    CHECK(playOnly.kind == ui::HelpNoticeKind::PlayOnly);
    CHECK(playOnly.reason.contains("2.0.11"));

    BrowserShell broken("browser-read-error");
    auto& row = broken.row(broken.state.model.library.rows.size() - 1);
    // The unreadable row stays disabled and still gives its help to the pointer and the accessibility handler.
    CHECK_FALSE(row.isEnabled());
    const auto topic = pointerTopic(broken.shell, row);
    const auto& unreadable = onlyNotice(topic);
    CHECK(unreadable.kind == ui::HelpNoticeKind::InvalidInput);
    CHECK(unreadable.reason == "The file is not a preset.");
    CHECK(unreadable.nextAction.isNotEmpty());
    checkAccessibleHelp(row, *topic);
    CHECK(broken.actions == 0);
}

TEST_CASE("D: the macros and the piano give the audition notice only while the audition engine is not ready")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    for (const auto ready : { true, false })
    {
        CAPTURE(ready);
        BrowserShell fixture("browser", ready ? std::vector<ui::HelpNotice> {} : std::vector<ui::HelpNotice> { auditionNotice() });
        std::vector<juce::Component*> targets { &byId(fixture.page, "browser.piano") };
        for (const auto* id : { "browser.macro.1", "browser.macro.2", "browser.macro.3", "browser.macro.4", "browser.macro.5" })
            targets.push_back(&byId(fixture.page, id));
        for (auto* target : targets)
        {
            CAPTURE(target->getComponentID().toStdString());
            const auto topic = pointerTopic(fixture.shell, *target);
            REQUIRE(topic.has_value());
            checkCatalogTopic(topic, topic->id);
            if (ready)
            {
                CHECK(topic->notices.empty());
            }
            else
            {
                CHECK(onlyNotice(topic).kind == ui::HelpNoticeKind::LivePerformance);
                CHECK(describes(*target, *topic));
            }
        }
        CHECK(fixture.actions == 0);
    }
}

TEST_CASE("D: each SAVE AS control gives its catalog topic and an unavailable target gives its error")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    std::set<juce::String> seen;
    for (const auto& state : gallery::editor::saveAsStates())
    {
        CAPTURE(state.name);
        SaveAsShell fixture(state.model);
        CHECK(fixture.shell.helpPlace() == ui::HelpPlace::InfoPanel);
        for (auto* control : modalControls(fixture.shell))
        {
            CAPTURE(control->getComponentID().toStdString());
            const auto topic = pointerTopic(fixture.shell, *control);
            REQUIRE(topic.has_value());
            CHECK(topic->id.startsWith("saveas."));
            checkCatalogTopic(topic, topic->id);
            seen.insert(topic->id);
        }
        fixture.shell.setPointerTarget(nullptr);
        // Auto Detect stays off and gives the reason. SAVE AS has no type detection.
        checkNotice(pointerTopic(fixture.shell, fixture.panel.autoDetect()), "SAVE AS has no type detection.",
                    "Choose MPE or Standard.");
        CHECK(fixture.actions == 0);
    }
    CHECK(seen == catalogIds("saveas."));

    auto invalid = gallery::editor::saveAsStates().front().model;
    invalid.available = false;
    invalid.error = "The name has a character that Windows does not allow.";
    SaveAsShell fixture(invalid);
    for (auto* control : std::initializer_list<juce::Component*> { &fixture.panel.nameField(), &fixture.panel.saveButton() })
    {
        const auto topic = pointerTopic(fixture.shell, *control);
        REQUIRE(topic.has_value());
        const auto* notice = findNotice(*topic, ui::HelpNoticeKind::InvalidInput);
        REQUIRE(notice != nullptr);
        CHECK(notice->reason == juce::String(invalid.error));
        CHECK(notice->nextAction.isNotEmpty());
        CHECK(describes(*control, *topic));
    }
    CHECK(fixture.actions == 0);
}

TEST_CASE("D: reading the browser and SAVE AS help and the accessible text sends no action")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto read = [](ui::AppShell& shell, const std::vector<juce::Component*>& controls)
    {
        for (auto* control : controls)
        {
            if (const auto handler = control->createAccessibilityHandler())
                juce::ignoreUnused(handler->getTitle(), handler->getDescription(), handler->getHelp());
            pointerTopic(shell, *control);
        }
        shell.setPointerTarget(nullptr);
    };
    for (const auto name : browserStates)
    {
        CAPTURE(std::string(name));
        BrowserShell fixture(name, { auditionNotice() });
        const auto before = fixture.page.model().library.loadedId;
        read(fixture.shell, helpControls(fixture.page));
        CHECK(fixture.actions == 0);
        CHECK(fixture.page.model().library.loadedId == before);
        CHECK(fixture.page.view() == fixture.state.view);
    }
    for (const auto& state : gallery::editor::saveAsStates())
    {
        SaveAsShell fixture(state.model);
        read(fixture.shell, modalControls(fixture.shell));
        CHECK(fixture.actions == 0);
        CHECK(fixture.panel.currentRequest().name == state.model.request.name);
    }
}

TEST_CASE("D: both Save As buttons give the notice of a factory or play-only document")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TopBarFixture fixture(TopBarView::Editor, 1.0);
    auto& shell = fixture.shell();

    const ui::HelpNotice unreadable { ui::HelpNoticeKind::InvalidInput, "The file did not open.",
                                      "Fix or replace the file." };
    const ui::HelpNotice playOnly { ui::HelpNoticeKind::PlayOnly, "The preset is play-only.",
                                    "Open a format 2.0.11 preset to edit." };
    for (const auto& expected : { unreadable, playOnly })
    {
        CAPTURE(expected.reason);
        ui::DocumentModel document;
        document.name = "Locked";
        document.canSave = false;
        document.bannerText = expected.reason;
        document.notices = { expected };
        shell.setDocument(document);
        REQUIRE(shell.presetBannerSaveAsButton().isVisible());

        const auto topBar = pointerTopic(shell, shell.saveAsButton());
        checkCatalogTopic(topBar, "file.save-as");
        CHECK(onlyNotice(topBar).kind == expected.kind);
        CHECK(onlyNotice(topBar).reason == expected.reason);
        CHECK(onlyNotice(topBar).nextAction == expected.nextAction);

        const auto banner = pointerTopic(shell, shell.presetBannerSaveAsButton());
        checkCatalogTopic(banner, "preset.banner.save-as");
        CHECK(onlyNotice(banner).kind == expected.kind);
        CHECK(onlyNotice(banner).reason == expected.reason);
        CHECK(onlyNotice(banner).nextAction == expected.nextAction);
    }

    // An editable document has no notice on Save As.
    shell.setDocument(ui::DocumentModel {});
    const auto editable = pointerTopic(shell, shell.saveAsButton());
    checkCatalogTopic(editable, "file.save-as");
    CHECK(editable->notices.empty());
    shell.setPointerTarget(nullptr);
}
