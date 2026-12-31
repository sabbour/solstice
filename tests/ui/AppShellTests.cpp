#include <doctest/doctest.h>

#include "components/ActionButton.h"
#include "DesktopTest.h"
#include "panels/MidiSettingsPanel.h"
#include "panels/PrismJobTray.h"
#include "panels/PrismPanel.h"
#include "panels/TuningButton.h"
#include "shell/AppShell.h"

#include <algorithm>
#include <vector>

namespace
{
using namespace solstice::ui;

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

void click(juce::Component& component)
{
    const auto centre = component.getLocalBounds().getCentre().toFloat();
    component.mouseDown(mouseEvent(component, centre));
    component.mouseUp(mouseEvent(component, centre));
}

// The bounds of a top bar control in shell coordinates. Each control is in a region container of a top bar group.
juce::Rectangle<int> area(AppShell& shell, juce::Component& component)
{
    return shell.getLocalArea(&component, component.getLocalBounds());
}

// A page with two focusable controls, so the test can see where Tab goes.
struct TestPage final : public juce::Component
{
    TestPage()
    {
        for (auto* control : { &first, &second })
        {
            control->setWantsKeyboardFocus(true);
            addAndMakeVisible(*control);
        }
    }

    void resized() override
    {
        first.setBounds(0, 0, 40, 20);
        second.setBounds(50, 0, 40, 20);
    }

    juce::Component first;
    juce::Component second;
};

// A PRISM page below the narrow breakpoint shows one column.
constexpr int narrowPageWidth { tokens::size::workflowNarrowWidth - 1 };

// The shell is the owner of the selection in this test, as the app is in the product.
struct Fixture
{
    Fixture()
    {
        shell.setNavigationVisible(true);
        shell.setPage(&page, "SYNTH");
        shell.setSize(1024, 600);
        shell.setTabCallback([this](EditorTab tab)
        {
            selected.push_back(tab);
            shell.setSelectedTab(tab);
        });
    }

    AppShell shell;
    TestPage page;
    std::vector<EditorTab> selected;
};
} // namespace

TEST_CASE("A tab click and the arrow keys send the selected tab")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Fixture fixture;
    auto& shell = fixture.shell;

    click(shell.tabButton(EditorTab::Routing));
    REQUIRE(fixture.selected == std::vector<EditorTab> { EditorTab::Routing });
    CHECK(shell.tabButton(EditorTab::Routing).model().selected);
    CHECK_FALSE(shell.tabButton(EditorTab::Synth).model().selected);

    CHECK(shell.tabButton(EditorTab::Routing).keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    CHECK(fixture.selected.back() == EditorTab::Effects);

    // Left from the first tab wraps to the last tab. INSTALL is a button, not a tab.
    shell.setSelectedTab(EditorTab::Synth);
    CHECK(shell.tabButton(EditorTab::Synth).keyPressed(juce::KeyPress(juce::KeyPress::leftKey)));
    CHECK(fixture.selected.back() == EditorTab::Effects);
    CHECK(shell.selectedTab() == EditorTab::Effects);

    click(shell.installButton());
    CHECK(fixture.selected.back() == EditorTab::Install);
    CHECK(shell.selectedTab() == EditorTab::Install);
    for (const auto tab : editorTabs)
        CHECK_FALSE(shell.tabButton(tab).model().selected);
}

TEST_CASE("The SEABOARD tab starts the center group, opens its page, and hides the banner and the help panel")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Fixture fixture;
    auto& shell = fixture.shell;
    shell.setFixedCanvas(true);
    shell.setSize(1461, 972);
    shell.setDocument({ "Factory preset", false, false, true, "Equator2 Factory", "Save makes a copy." });
    REQUIRE(shell.isPresetBannerVisible());

    // The tab is the first control of the center group and sits before the previous preset button.
    auto& seaboard = shell.tabButton(EditorTab::Seaboard);
    REQUIRE(seaboard.isVisible());
    CHECK(seaboard.getParentComponent()->getParentComponent() == &shell.topBarGroup(TopBarSide::Center));
    CHECK(seaboard.getTitle() == "SEABOARD");
    CHECK(seaboard.model().icon == Icon::Seaboard);
    CHECK(area(shell, seaboard).getRight() < area(shell, shell.previousButton()).getX());

    click(seaboard);
    CHECK(fixture.selected.back() == EditorTab::Seaboard);
    CHECK(seaboard.model().selected);
    for (const auto tab : editorTabs)
        CHECK_FALSE(shell.tabButton(tab).model().selected);
    // SEABOARD is not in the arrow group of the editor tabs.
    CHECK(seaboard.keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    CHECK(fixture.selected.back() == EditorTab::Seaboard);

    // The page alone fills the area under the top bar. The banner and the help panel would put chrome on the stage.
    TestPage page;
    shell.setPage(&page, editorTabName(EditorTab::Seaboard));
    CHECK_FALSE(shell.isPresetBannerVisible());
    CHECK(shell.helpPlace() == HelpPlace::None);
    CHECK(shell.pageBounds() == juce::Rectangle<int>(0, 30, 1461, 942));

    // The preset browser can open over the page with its own name. It shows the banner and its help again.
    shell.setPage(&fixture.page, "PRESETS");
    CHECK(shell.isPresetBannerVisible());
    CHECK(shell.helpPlace() == HelpPlace::ModeBox);

    // While SEABOARD is selected, the SYNTH tab is the Tab stop of the editor tabs.
    const auto traverser = shell.createKeyboardFocusTraverser();
    CHECK(traverser->getNextComponent(&shell.wordmarkButton()) == &shell.tabButton(EditorTab::Synth));
    shell.setPage(nullptr, {});
}

TEST_CASE("Tab moves through the left group into the page, then through the preset and app groups")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Fixture fixture;
    auto& shell = fixture.shell;
    shell.setSelectedTab(EditorTab::Effects);

    const auto traverser = shell.createKeyboardFocusTraverser();
    const auto all = traverser->getAllComponents(&shell);
    CHECK(std::count(all.begin(), all.end(), &shell.tabButton(EditorTab::Effects)) == 1);
    CHECK(std::count(all.begin(), all.end(), &shell.tabButton(EditorTab::Synth)) == 0);

    CHECK(traverser->getNextComponent(&shell.wordmarkButton()) == &shell.tabButton(EditorTab::Effects));
    CHECK(traverser->getNextComponent(&shell.tabButton(EditorTab::Effects)) == &shell.globalButton());
    CHECK(traverser->getNextComponent(&shell.globalButton()) == &fixture.page.first);
    CHECK(traverser->getNextComponent(&fixture.page.first) == &fixture.page.second);
    CHECK(traverser->getPreviousComponent(&fixture.page.first) == &shell.globalButton());
    // A tab that is not selected moves from the place of the selected tab.
    CHECK(traverser->getNextComponent(&shell.tabButton(EditorTab::Synth)) == &shell.globalButton());
    // The preset group follows the page, then the app group. Tab then wraps to the wordmark.
    CHECK(traverser->getNextComponent(&fixture.page.second) == &shell.presetName());
    CHECK(traverser->getNextComponent(&shell.presetName()) == &shell.saveAsButton());
    CHECK(traverser->getNextComponent(&shell.saveAsButton()) == &shell.newButton());
    CHECK(traverser->getNextComponent(&shell.newButton()) == &shell.menuButton());
    CHECK(traverser->getNextComponent(&shell.menuButton()) == &shell.installButton());
    CHECK(traverser->getNextComponent(&shell.installButton()) == &shell.wordmarkButton());

    // While INSTALL shows, the SYNTH tab is the Tab stop of the tabs.
    shell.setSelectedTab(EditorTab::Install);
    CHECK(traverser->getNextComponent(&shell.wordmarkButton()) == &shell.tabButton(EditorTab::Synth));
}

TEST_CASE("The navigation hides for onboarding and the GLOBAL button sends a request")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Fixture fixture;
    auto& shell = fixture.shell;

    auto requests = 0;
    shell.setGlobalCallback([&requests] { ++requests; });
    REQUIRE(shell.globalButton().onClick != nullptr);
    shell.globalButton().onClick();
    CHECK(requests == 1);

    juce::Component modal;
    shell.showModal(&modal, &shell.globalButton());
    CHECK(shell.modal() == &modal);
    CHECK(modal.getParentComponent() == &shell.canvas());
    CHECK(modal.getBounds() == shell.getLocalBounds());

    shell.setUnsaved(true);
    shell.setNavigationVisible(false);
    CHECK(shell.modal() == nullptr);
    CHECK(modal.getParentComponent() == nullptr);
    CHECK_FALSE(shell.tabButton(EditorTab::Synth).getParentComponent()->isVisible());
    CHECK_FALSE(shell.globalButton().isVisible());

    // The wordmark stays for onboarding and opens About Solstice.
    const auto all = shell.createKeyboardFocusTraverser()->getAllComponents(&shell);
    CHECK(all == std::vector<juce::Component*> { &shell.wordmarkButton(), &fixture.page.first, &fixture.page.second });
}

TEST_CASE("The VST3 badge text and tone follow each host state")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Fixture fixture;
    auto& shell = fixture.shell;

    CHECK(shell.hostBadge().isVisible());
    CHECK(shell.hostBadge().text() == "VST3 Loading");
    CHECK(shell.hostBadge().tone() == StatusTone::Caption);

    shell.setHostStatus({ HostState::Ready, "VST3 Ready", "Equator2 is loaded." });
    CHECK(shell.hostBadge().text() == "VST3 Ready");
    CHECK(shell.hostBadge().getTitle() == "VST3 Ready");
    CHECK(shell.hostBadge().tone() == StatusTone::Success);
    auto help = shell.hostBadge().helpModel();
    REQUIRE(help.has_value());
    CHECK(help->id == "host.status");
    CHECK(help->value == juce::String("VST3 Ready: Equator2 is loaded."));
    CHECK(help->notices.empty());

    shell.setHostStatus({ HostState::Error, "VST3 Error", "The VST3 bundle is not patched." });
    CHECK(shell.hostBadge().text() == "VST3 Error");
    CHECK(shell.hostBadge().tone() == StatusTone::Error);
    help = shell.hostBadge().helpModel();
    REQUIRE(help.has_value());
    CHECK(help->value == juce::String("VST3 Error"));
    REQUIRE(help->notices.size() == 1);
    CHECK(help->notices.front().reason == "The VST3 bundle is not patched.");
    CHECK(help->notices.front().nextAction.isNotEmpty());

    shell.setHostStatus({ HostState::Loading, "VST3 Loading", {} });
    CHECK(shell.hostBadge().tone() == StatusTone::Caption);
    help = shell.hostBadge().helpModel();
    REQUIRE(help.has_value());
    CHECK(help->value == juce::String("VST3 Loading"));
    CHECK(help->notices.size() == 1);
}

TEST_CASE("Select VST3 shows only for the Error state and sends one request for each press")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Fixture fixture;
    auto& shell = fixture.shell;
    auto& button = shell.selectPluginButton();

    auto requests = 0;
    shell.setSelectPluginCallback([&requests] { ++requests; });
    CHECK_FALSE(button.isVisible());

    shell.setHostStatus({ HostState::Ready, "VST3 Ready", {} });
    CHECK_FALSE(button.isVisible());

    shell.setHostStatus({ HostState::Error, "VST3 Error", "No VST3 bundle." });
    REQUIRE(button.isVisible());
    CHECK(button.getButtonText() == "Select VST3");
    click(button);
    CHECK(requests == 1);
    click(button);
    CHECK(requests == 2);

    // Select VST3 follows INSTALL in the Tab order. Only the selected tab stays in the Tab order.
    const auto traverser = shell.createKeyboardFocusTraverser();
    CHECK(traverser->getNextComponent(&shell.installButton()) == &button);
    CHECK(traverser->getNextComponent(&button) == &shell.wordmarkButton());
    const auto all = traverser->getAllComponents(&shell);
    CHECK(std::count(all.begin(), all.end(), &shell.tabButton(EditorTab::Routing)) == 0);

    shell.setHostStatus({ HostState::Loading, "VST3 Loading", {} });
    CHECK_FALSE(button.isVisible());
    CHECK(requests == 2);
}

TEST_CASE("The Plugin profile hides INSTALL in place, and Retry sends the select request")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Fixture fixture;
    auto& shell = fixture.shell;
    shell.setHostStatus({ HostState::Error, "VST3 Error", "No VST3 bundle." });
    const auto badgeArea = area(shell, shell.hostBadge());

    auto requests = 0;
    shell.setSelectPluginCallback([&requests] { ++requests; });
    shell.setProfile(ShellProfile::Plugin);
    shell.setHostStatus({ HostState::Error, "Engine Error", "The Solstice engine did not start." });

    CHECK_FALSE(shell.installButton().isVisible());
    CHECK_FALSE(area(shell, shell.installButton()).isEmpty());
    CHECK(area(shell, shell.installButton()).getRight() < area(shell, shell.hostBadge()).getX());
    CHECK(shell.hostBadge().getTitle() == "Engine Error");
    auto& retry = shell.selectPluginButton();
    REQUIRE(retry.isVisible());
    CHECK(retry.getButtonText() == "Retry");
    click(retry);
    CHECK(requests == 1);

    const auto traverser = shell.createKeyboardFocusTraverser();
    const auto all = traverser->getAllComponents(&shell);
    CHECK(std::count(all.begin(), all.end(), &shell.installButton()) == 0);
    CHECK(std::count(all.begin(), all.end(), &retry) == 1);

    // The Desktop profile gives back the INSTALL button and the Select VST3 label.
    shell.setProfile(ShellProfile::Desktop);
    shell.setHostStatus({ HostState::Error, "VST3 Error", "No VST3 bundle." });
    CHECK(shell.installButton().isVisible());
    CHECK(retry.getButtonText() == "Select VST3");
    CHECK(area(shell, shell.hostBadge()) == badgeArea);
}

TEST_CASE("The VST3 status hides while the navigation hides")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Fixture fixture;
    auto& shell = fixture.shell;

    shell.setHostStatus({ HostState::Error, "VST3 Error", {} });
    shell.setNavigationVisible(false);
    CHECK_FALSE(shell.hostBadge().isVisible());
    CHECK_FALSE(shell.selectPluginButton().isVisible());

    shell.setNavigationVisible(true);
    CHECK(shell.hostBadge().isVisible());
    CHECK(shell.selectPluginButton().isVisible());
}

TEST_CASE("The top bar items do not overlap at the normal and minimum widths")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Fixture fixture;
    auto& shell = fixture.shell;
    shell.setDocument({ "A preset name that is longer than the top bar can show", true, true });

    for (const auto width : { 1024, tokens::size::workflowNarrowWidth - 1, tokens::size::workflowMinWidth })
    {
        for (const auto state : { HostState::Loading, HostState::Ready, HostState::Error })
        {
            CAPTURE(width);
            CAPTURE(static_cast<int>(state));
            shell.setSize(width, 600);
            shell.setHostStatus({ state, state == HostState::Loading ? "VST3 Loading" : state == HostState::Ready ? "VST3 Ready" : "VST3 Error", {} });

            std::vector<juce::Component*> items { shell.tabButton(EditorTab::Synth).getParentComponent(),
                                                  &shell.globalButton(), &shell.presetName(), &shell.saveButton(),
                                                  &shell.saveAsButton(), &shell.newButton(), &shell.hostBadge(),
                                                  &shell.menuButton(), &shell.installButton() };
            if (state == HostState::Error)
                items.push_back(&shell.selectPluginButton());

            const auto topBar = shell.getLocalBounds().removeFromTop(shell.topBarHeight(width));
            CHECK(shell.pageBounds().getY() == topBar.getBottom());
            for (std::size_t i = 0; i < items.size(); ++i)
            {
                CAPTURE(i);
                CHECK(items[i]->isVisible());
                CHECK(items[i]->getWidth() > 0);
                CHECK(topBar.contains(area(shell, *items[i])));
                for (auto j = i + 1; j < items.size(); ++j)
                    CHECK_FALSE(area(shell, *items[i]).intersects(area(shell, *items[j])));
            }

            // Each button keeps its full width, so no label is cut. A long preset name gets the rest of the row.
            CHECK(shell.hostBadge().getWidth() == shell.hostBadge().preferredWidth());
            for (auto* button : { &shell.saveButton(), &shell.saveAsButton(), &shell.newButton() })
                CHECK(button->getHeight() == shell.globalButton().getHeight());
            CHECK(shell.presetName().getWidth() >= tokens::size::controlColumn);
            // Select VST3 uses the same label role as GLOBAL.
            CHECK(shell.selectPluginButton().getProperties()["solstice.compact"]
                  == shell.globalButton().getProperties()["solstice.compact"]);
            if (state == HostState::Error)
                CHECK(shell.selectPluginButton().getHeight() == shell.globalButton().getHeight());
        }
    }

    // The normal width keeps one row. The minimum width moves the preset name and the file buttons to a second row.
    shell.setHostStatus({ HostState::Ready, "VST3 Ready", {} });
    CHECK(shell.topBarHeight(1024) == tokens::size::topBarHeight);
    CHECK(shell.topBarHeight(tokens::size::workflowMinWidth) == tokens::size::topBarHeight * 2);
}

TEST_CASE("The wordmark shows at 1024 px with unsaved edits, and a host error uses a second row first")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Fixture fixture;
    auto& shell = fixture.shell;
    shell.setHostStatus({ HostState::Ready, "VST3 Ready", {} });
    shell.setDocument({ "init MPE", true, true });
    shell.setSize(1024, 600);

    REQUIRE(shell.saveButton().isVisible());
    CHECK(shell.isWordmarkVisible());
    CHECK(shell.topBarHeight(1024) == tokens::size::topBarHeight);
    CHECK(shell.presetName().getWidth() >= tokens::size::controlColumn);
    // The tabs and the file buttons use md padding at the normal width.
    const auto& tab = shell.tabButton(EditorTab::Synth);
    CHECK(tab.getWidth() == tab.preferredWidth(tokens::space::md));
    CHECK(shell.saveAsButton().getWidth() == dynamic_cast<ActionButton&>(shell.saveAsButton()).preferredWidth(tokens::space::md));

    // Select VST3 does not fit in one row beside the wordmark. The file actions move to a second row and the wordmark stays.
    shell.setHostStatus({ HostState::Error, "VST3 Error", {} });
    CHECK(shell.topBarHeight(1024) == tokens::size::topBarHeight * 2);
    CHECK(shell.isWordmarkVisible());
    CHECK(area(shell, shell.saveButton()).getY() >= tokens::size::topBarHeight);
    CHECK(shell.pageBounds().getY() == tokens::size::topBarHeight * 2);

    shell.setHostStatus({ HostState::Ready, "VST3 Ready", {} });
    CHECK(shell.topBarHeight(1024) == tokens::size::topBarHeight);
    CHECK(shell.isWordmarkVisible());
}

TEST_CASE("SAVE shows only while the preset has edits and supports Save")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Fixture fixture;
    auto& shell = fixture.shell;

    shell.setDocument({ "Glass Pad", false, true });
    CHECK_FALSE(shell.saveButton().isVisible());
    CHECK(shell.saveAsButton().isVisible());
    CHECK(shell.newButton().isVisible());

    // SAVE takes its place without a move of the tabs or the other file buttons.
    const auto tabs = area(shell, *shell.tabButton(EditorTab::Synth).getParentComponent());
    const auto saveAs = area(shell, shell.saveAsButton());
    shell.setUnsaved(true);
    CHECK(shell.saveButton().isVisible());
    CHECK(area(shell, *shell.tabButton(EditorTab::Synth).getParentComponent()) == tabs);
    CHECK(area(shell, shell.saveAsButton()) == saveAs);

    // A factory preset does not support Save. SAVE AS stays available.
    shell.setDocument({ "Factory Bells", true, false });
    CHECK_FALSE(shell.saveButton().isVisible());
    CHECK(shell.saveAsButton().isVisible());

    shell.setDocument({ "Glass Pad", true, true });
    shell.setNavigationVisible(false);
    CHECK_FALSE(shell.saveButton().isVisible());
    CHECK_FALSE(shell.saveAsButton().isVisible());
    CHECK_FALSE(shell.newButton().isVisible());
    CHECK_FALSE(shell.presetName().isVisible());
}

TEST_CASE("The preset name shows the unsaved marker while the preset has edits")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Fixture fixture;
    auto& shell = fixture.shell;

    shell.setDocument({ "Glass Pad", false, true });
    CHECK(shell.presetNameText() == "Glass Pad");
    // The accessible name stays fixed. The description reads the name and the marker, then the help.
    CHECK(shell.presetName().getTitle() == "Preset name");
    CHECK(shell.presetName().getDescription().upToFirstOccurrenceOf("\n", false, false) == "Glass Pad");

    shell.setUnsaved(true);
    CHECK(shell.presetNameText() == "Glass Pad *");
    CHECK(shell.presetName().getDescription().upToFirstOccurrenceOf("\n", false, false) == "Glass Pad *");

    shell.setUnsaved(false);
    CHECK(shell.presetNameText() == "Glass Pad");
}

TEST_CASE("The file buttons and the top bar commands send one typed action for each press")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Fixture fixture;
    auto& shell = fixture.shell;
    shell.setFixedCanvas(true);
    shell.setDocument({ "Glass Pad", true, true });

    std::vector<DocumentCommand> documents;
    shell.setDocumentCallback([&documents](DocumentCommand command) { documents.push_back(command); });
    std::vector<TopBarCommand> commands;
    shell.setCommandCallback([&commands](TopBarCommand command) { commands.push_back(command); });

    CHECK(shell.newButton().getButtonText() == "NEW");
    CHECK(shell.saveButton().getButtonText() == "SAVE");
    CHECK(shell.saveAsButton().getButtonText() == "SAVE AS");
    click(shell.newButton());
    click(shell.saveButton());
    click(shell.saveAsButton());
    CHECK(documents == std::vector { DocumentCommand::New, DocumentCommand::Save, DocumentCommand::SaveAs });

    // Undo, Redo, and the preset steps send nothing until the model makes them available.
    for (auto* button : { &shell.undoButton(), &shell.redoButton(), &shell.previousButton(), &shell.nextButton() })
    {
        CHECK_FALSE(button->isEnabled());
        button->press();
    }
    CHECK(commands.empty());

    TopBarModel model;
    model.canUndo = model.canRedo = model.canStep = true;
    shell.setTopBarModel(model);
    click(shell.wordmarkButton());
    for (auto* button : { &shell.previousButton(), &shell.nextButton(), &shell.undoButton(), &shell.redoButton(),
                          &shell.analyzerButton(), &shell.midiResetButton(), &shell.menuButton() })
        button->press();
    click(shell.presetName());
    CHECK(commands
          == std::vector { TopBarCommand::About, TopBarCommand::PreviousPreset, TopBarCommand::NextPreset, TopBarCommand::Undo,
                           TopBarCommand::Redo, TopBarCommand::Analyzer, TopBarCommand::MidiReset, TopBarCommand::Menu,
                           TopBarCommand::Browse });
    CHECK(documents.size() == 3);
}

TEST_CASE("The banner Save As shows only for a factory 2.0.11 preset and sends the top bar action")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Fixture fixture;
    auto& shell = fixture.shell;
    shell.setFixedCanvas(true);
    std::vector<DocumentCommand> documents;
    shell.setDocumentCallback([&documents](DocumentCommand command) { documents.push_back(command); });

    DocumentModel factory { "Init MPE", false, false, true };
    factory.bannerText = "Equator2 Factory - Pads - version 2.0.11";
    factory.bannerReason = "Factory preset.";
    shell.setDocument(factory);
    REQUIRE(shell.isPresetBannerVisible());
    REQUIRE(shell.presetBanner().isVisible());
    REQUIRE(shell.presetBannerSaveAsButton().isVisible());
    CHECK(shell.presetBannerSaveAsButton().getButtonText() == "Save As");
    CHECK(shell.saveAsButton().isEnabled());
    CHECK(shell.presetBannerStatus().getDescription().contains("version 2.0.11"));
    click(shell.saveAsButton());
    click(shell.presetBannerSaveAsButton());
    CHECK(documents == std::vector { DocumentCommand::SaveAs, DocumentCommand::SaveAs });

    // Tab moves from the left group into the banner, then into the page.
    const auto traverser = shell.createKeyboardFocusTraverser();
    CHECK(traverser->getNextComponent(&shell.globalButton()) == &shell.presetBannerSaveAsButton());
    CHECK(traverser->getNextComponent(&shell.presetBannerSaveAsButton()) == &fixture.page.first);

    // A play-only preset shows the banner with no Save As, and the top bar SAVE AS is disabled.
    DocumentModel playOnly { "Old Keys", false, false, false };
    playOnly.bannerText = "MPE - version 2.0.9";
    playOnly.bannerTone = StatusTone::Warning;
    shell.setDocument(playOnly);
    CHECK(shell.isPresetBannerVisible());
    CHECK_FALSE(shell.presetBannerSaveAsButton().isVisible());
    CHECK_FALSE(shell.saveAsButton().isEnabled());
    click(shell.saveAsButton());
    CHECK(documents.size() == 2);

    // An editable preset has no banner. INSTALL hides the banner too.
    shell.setDocument({ "Glass Pad", false, true });
    CHECK_FALSE(shell.isPresetBannerVisible());
    CHECK_FALSE(shell.presetBanner().isVisible());
    shell.setDocument(factory);
    shell.setSelectedTab(EditorTab::Install);
    CHECK_FALSE(shell.isPresetBannerVisible());
    CHECK_FALSE(shell.presetBanner().isVisible());
}

TEST_CASE("The fixed top bar keeps one row at both scales with edits, a long name, and Select VST3")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Fixture fixture;
    auto& shell = fixture.shell;
    shell.setFixedCanvas(true);
    shell.setHostStatus({ HostState::Error, "VST3 Error", "No VST3 bundle." });
    shell.setDocument({ "A preset name that is longer than the preset slot of the top bar can show", true, true });
    shell.setPrismCallback([] {});

    const std::array<tokens::canvas::Bounds, 3> groups { tokens::canvas::topBarLeft, tokens::canvas::topBarCenter,
                                                        tokens::canvas::topBarRight };
    for (const auto scale : { 1.0, 0.75 })
    {
        CAPTURE(scale);
        shell.setSize(juce::roundToInt(tokens::canvas::width * scale), juce::roundToInt(tokens::canvas::height * scale));
        REQUIRE(shell.canvasScale() == doctest::Approx(scale));
        CHECK(shell.topBarHeight(tokens::canvas::width) == tokens::editor::topBarHeight);
        CHECK(shell.pageBounds().getY() == tokens::editor::topBarHeight);

        std::vector<juce::Component*> controls;
        for (std::size_t side = 0; side < groups.size(); ++side)
        {
            auto& group = shell.topBarGroup(static_cast<TopBarSide>(side));
            const juce::Rectangle<int> expected { groups[side].x, groups[side].y, groups[side].width, groups[side].height };
            CHECK(group.getBounds() == expected);
            for (auto* region : group.getChildren())
                for (auto* control : region->getChildren())
                    if (control->isVisible())
                    {
                        // Each control stays inside its group, so the row has one line and no overlap.
                        const auto bounds = shell.canvas().getLocalArea(control, control->getLocalBounds());
                        CAPTURE(control->getTitle());
                        CHECK(expected.contains(bounds));
                        controls.push_back(control);
                    }
        }

        CHECK(std::count(controls.begin(), controls.end(), &shell.selectPluginButton()) == 1);
        CHECK(std::count(controls.begin(), controls.end(), &shell.saveButton()) == 1);
        CHECK(std::count(controls.begin(), controls.end(), &shell.tabButton(EditorTab::Seaboard)) == 1);
        CHECK(std::count(controls.begin(), controls.end(), &shell.prismButton()) == 1);
        CHECK(controls.size() == 22);
        for (std::size_t i = 0; i < controls.size(); ++i)
            for (auto j = i + 1; j < controls.size(); ++j)
            {
                const auto first = shell.canvas().getLocalArea(controls[i], controls[i]->getLocalBounds());
                const auto second = shell.canvas().getLocalArea(controls[j], controls[j]->getLocalBounds());
                CAPTURE(controls[i]->getTitle());
                CAPTURE(controls[j]->getTitle());
                CHECK_FALSE(first.intersects(second));
            }

        // The name shortens inside its slot. The marker stays visible.
        CHECK(shell.presetNameText().endsWith(" *"));
        CHECK(shell.presetName().getWidth() < textWidth(shell.presetNameText(), tokens::type::itemTitle));
    }
}

TEST_CASE("The PRISM page uses the full editor canvas and keeps PRISM selected under PRESETS")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Fixture fixture;
    auto& shell = fixture.shell;
    shell.setFixedCanvas(true);
    CHECK_FALSE(shell.prismButton().isVisible());
    auto presses = 0;
    shell.setPrismCallback([&presses] { ++presses; });
    CHECK(shell.prismButton().isVisible());
    shell.prismButton().onClick();
    CHECK(presses == 1);
    auto pageChanges = 0;
    shell.setPageCallback([&pageChanges] { ++pageChanges; });

    shell.setSize(tokens::canvas::width, tokens::canvas::height);
    DocumentModel document;
    document.bannerText = "Factory Library, version 2.0.11";
    shell.setDocument(document);
    REQUIRE(shell.isPresetBannerVisible());

    // The PRISM page replaces the editor page. The canvas keeps its width, and the page gets the full area.
    TestPage prism;
    shell.setSelectedTab(EditorTab::Prism);
    shell.setPage(&prism, editorTabName(EditorTab::Prism));
    CHECK(pageChanges == 1);
    CHECK(shell.canvas().getWidth() == tokens::canvas::width);
    CHECK_FALSE(shell.isPresetBannerVisible());
    CHECK(prism.getBounds() == shell.pageBounds());
    CHECK(prism.getWidth() == tokens::canvas::width);
    CHECK(prism.getBottom() == shell.canvas().getHeight());
    CHECK(shell.helpPlace() == HelpPlace::None);
    for (const auto tab : editorTabs)
        CHECK_FALSE(shell.tabButton(tab).model().selected);

    // PRESETS opens over PRISM with its own name. PRISM stays selected, so the return shows the PRISM page again.
    juce::Component presets;
    shell.setPage(&presets, "PRESETS");
    CHECK(pageChanges == 2);
    CHECK(shell.selectedTab() == EditorTab::Prism);
    CHECK(shell.isPresetBannerVisible());
    shell.setPage(&prism, editorTabName(shell.selectedTab()));
    CHECK(pageChanges == 3);
    CHECK(shell.page() == &prism);
    CHECK_FALSE(shell.isPresetBannerVisible());
    // The same page again is no page change.
    shell.setPage(&prism, editorTabName(EditorTab::Prism));
    CHECK(pageChanges == 3);

    shell.setPageCallback({});
    shell.setPage(&fixture.page, "SYNTH");
    shell.setNavigationVisible(false);
    CHECK_FALSE(shell.prismButton().isVisible());
}

TEST_CASE("Focus in the PRISM page goes to the PRISM button when PRESETS replaces it and when PRISM comes back")
{
    if (!solstice::test::desktopTestsEnabled())
        return;
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Fixture fixture;
    auto& shell = fixture.shell;
    shell.setPrismCallback([] {});
    solstice::test::PointerHost host(shell, true);
    TestPage prism;
    shell.setSelectedTab(EditorTab::Prism);
    shell.setPage(&prism, editorTabName(EditorTab::Prism));
    solstice::test::focus(prism.first);
    REQUIRE(prism.first.hasKeyboardFocus(false));

    TestPage presets;
    shell.setPage(&presets, "PRESETS");
    CHECK(shell.prismButton().hasKeyboardFocus(false));
    solstice::test::focus(presets.first);
    shell.setPage(&prism, editorTabName(shell.selectedTab()));
    CHECK(shell.prismButton().hasKeyboardFocus(false));
    shell.setPage(&fixture.page, "SYNTH");
}

TEST_CASE("The PRISM job tray shows over each page except the PRISM page, and the badge counts running jobs")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Fixture fixture;
    auto& shell = fixture.shell;
    shell.setFixedCanvas(true);
    shell.setPrismCallback([] {});
    shell.setSize(tokens::canvas::width, tokens::canvas::height);
    juce::Component page;
    shell.setPage(&page, "SYNTH");

    CHECK_FALSE(shell.prismJobBadge().isVisible());
    shell.setHostStatus({ HostState::Ready, "VST3 Ready", {} });
    shell.setPrismJobCount(1);
    CHECK(shell.prismJobBadge().isVisible());
    CHECK(shell.prismJobBadge().text() == "1");
    CHECK(shell.prismJobBadge().getScreenBounds().getX() > shell.prismButton().getScreenBounds().getRight());
    CHECK_FALSE(shell.prismJobBadge().getScreenBounds().intersects(shell.installButton().getScreenBounds()));
    // Select VST3 takes room in the group. The badge never covers the menu or the PRISM button.
    shell.setHostStatus({ HostState::Error, "VST3 Error", "The VST3 did not load." });
    for (auto* control : { static_cast<juce::Component*>(&shell.menuButton()), static_cast<juce::Component*>(&shell.prismButton()) })
        CHECK_FALSE(shell.prismJobBadge().getScreenBounds().intersects(control->getScreenBounds()));
    shell.setHostStatus({ HostState::Ready, "VST3 Ready", {} });
    CHECK_FALSE(shell.prismJobBadge().getBounds().isEmpty());

    juce::Component tray;
    tray.setSize(0, 120);
    shell.setJobTray(&tray);
    CHECK(tray.isVisible());
    CHECK(tray.getHeight() == 120);
    CHECK(tray.getWidth() == tokens::canvas::jobTrayWidth);
    CHECK(tray.getRight() == shell.canvas().getWidth() - tokens::space::sm);
    CHECK(tray.getY() > shell.pageBounds().getY());
    CHECK(shell.canvas().getIndexOfChildComponent(&tray) > shell.canvas().getIndexOfChildComponent(&page));
    // A new page stays below the tray.
    juce::Component next;
    shell.setPage(&next, "ROUTING");
    CHECK(shell.canvas().getIndexOfChildComponent(&tray) > shell.canvas().getIndexOfChildComponent(&next));

    juce::Component prism;
    shell.setSelectedTab(EditorTab::Prism);
    shell.setPage(&prism, editorTabName(EditorTab::Prism));
    CHECK_FALSE(tray.isVisible());
    // PRESETS over PRISM and INSTALL are other pages, so the tray shows there.
    juce::Component presets;
    shell.setPage(&presets, "PRESETS");
    CHECK(tray.isVisible());
    shell.setPage(&prism, editorTabName(EditorTab::Prism));
    CHECK_FALSE(tray.isVisible());
    shell.setSelectedTab(EditorTab::Install);
    shell.setPage(&next, editorTabName(EditorTab::Install));
    CHECK(tray.isVisible());

    shell.setPrismJobCount(0);
    CHECK_FALSE(shell.prismJobBadge().isVisible());
    shell.setJobTray(nullptr);
    CHECK(tray.getParentComponent() == nullptr);
    shell.setPage(nullptr, {});
}

// A tray with one running job. The tray records each action that it sends.
struct TrayFixture
{
    PrismJobTray tray;
    std::vector<PrismAction> actions;

    TrayFixture()
    {
        tray.setSize(tokens::canvas::jobTrayWidth, 0);
        tray.setActionCallback([this](const PrismAction& action) { actions.push_back(action); });
        show("7");
    }

    void show(const juce::String& id)
    {
        PrismJobTrayModel model;
        model.current = PrismJobRow { id, "Separating 0:00.0 to 0:00.1", {}, PrismJobState::Running };
        tray.setModel(model);
    }
};

TEST_CASE("The PRISM job tray Cancel sends the job that shows for a key or an accessibility press")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TrayFixture fixture;
    auto& cancel = fixture.tray.cancelButton();
    REQUIRE(cancel.isVisible());
    REQUIRE(cancel.getWantsKeyboardFocus());
    fixture.show("8");
    // Return, Space, and the accessibility press all call the button click without a mouse press.
    cancel.onClick();
    REQUIRE(fixture.actions.size() == 1);
    CHECK(fixture.actions[0].kind == PrismActionKind::Cancel);
    CHECK(fixture.actions[0].value == "8");
}

TEST_CASE("The PRISM job tray Cancel keeps the job of the mouse press when the next job starts before release")
{
    if (!solstice::test::desktopTestsEnabled())
        return;
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TrayFixture fixture;
    auto& cancel = fixture.tray.cancelButton();
    solstice::test::PointerHost host(fixture.tray, true);
    const auto centre = cancel.getLocalBounds().getCentre().toFloat();

    // The job ends and the next one starts while the button is held. The release cancels only the old job.
    REQUIRE(host.send(cancel, centre, true));
    fixture.show("8");
    REQUIRE(host.send(cancel, centre, false));
    REQUIRE(fixture.actions.size() == 1);
    CHECK(fixture.actions[0].value == "7");

    // A press that leaves the button sends nothing and leaves no old job for the next key press.
    REQUIRE(host.send(cancel, centre, true));
    REQUIRE(host.send(cancel, { -10.0f, -10.0f }, true));
    REQUIRE(host.send(cancel, { -10.0f, -10.0f }, false));
    CHECK(fixture.actions.size() == 1);
    fixture.show("9");
    cancel.onClick();
    REQUIRE(fixture.actions.size() == 2);
    CHECK(fixture.actions[1].value == "9");

    // A plain click sends the job that shows.
    REQUIRE(host.send(cancel, centre, true));
    REQUIRE(host.send(cancel, centre, false));
    REQUIRE(fixture.actions.size() == 3);
    CHECK(fixture.actions[2].value == "9");
}

TEST_CASE("MuScriptor links to Settings while the model and token are missing")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PrismPanel panel;
    PrismPanelModel model;
    panel.setSize(narrowPageWidth, tokens::canvas::height);
    auto& button = panel.tokenSettingsButton();
    auto* banner = button.getParentComponent();
    REQUIRE(banner != nullptr);
    CHECK_FALSE(banner->isVisible());
    model.needsHuggingFaceToken = true;
    panel.setModel(model);
    REQUIRE(banner->isVisible());
    CHECK(banner->getLocalBounds().contains(button.getBounds()));
    CHECK(banner->getBottom() <= panel.openButton().getY());
    PrismAction action;
    panel.setActionCallback([&](const PrismAction& value) { action = value; });
    button.onClick();
    CHECK(action.kind == PrismActionKind::OpenHuggingFaceSettings);
    CHECK(action.value.isEmpty());
    model.needsHuggingFaceToken = false;
    panel.setModel(model);
    CHECK_FALSE(banner->isVisible());
}

TEST_CASE("MuScriptor settings select the note model and protect the token")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    AudioMidiSettings panel;
    panel.setSize(tokens::canvas::width, tokens::canvas::height);
    using Kind = AudioMidiAction::Kind;
    std::vector<Kind> actions;
    panel.showPrismSettings();
    auto controls = panel.controls();
    REQUIRE(controls.size() == 8);
    auto& selector = dynamic_cast<ComboBox&>(*controls[0]);
    auto& field = dynamic_cast<juce::TextEditor&>(*controls[3]);
    auto& save = dynamic_cast<juce::Button&>(*controls[4]);
    auto& remove = dynamic_cast<juce::Button&>(*controls[5]);
    for (auto* control : controls)
    {
        CHECK(panel.cardBounds().contains(control->getBounds()));
        for (auto* other : controls)
            if (other != control)
                CHECK_FALSE(control->getBounds().intersects(other->getBounds()));
    }
    panel.setActionCallback([&](const AudioMidiAction& action)
    {
        CHECK(field.isEmpty());
        if (action.kind == Kind::NoteModel)
        {
            CHECK(action.index == 1);
            auto changed = panel.model();
            changed.noteModel = action.index;
            panel.setModel(changed);
        }
        if (action.kind == Kind::SaveHuggingFaceToken)
            CHECK(action.huggingFaceToken == "test-value");
        else
            CHECK(action.huggingFaceToken.isEmpty());
        actions.push_back(action.kind);
    });
    CHECK_FALSE(save.isEnabled());
    CHECK_FALSE(remove.isEnabled());
    CHECK(selector.getTitle() == "Note model");
    CHECK(selector.shownText() == "Large (5.47 GB)");
    CHECK(selector.keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    CHECK(selector.shownText() == "Medium (1.23 GB)");
    auto locked = panel.model();
    locked.noteModelLocked = true;
    panel.setModel(locked);
    selector.keyPressed(juce::KeyPress(juce::KeyPress::downKey));
    CHECK(selector.shownText() == "Medium (1.23 GB)");
    dynamic_cast<juce::Button&>(*controls[1]).onClick();
    dynamic_cast<juce::Button&>(*controls[2]).onClick();
    field.setText(" test-value ");
    REQUIRE(field.getPasswordCharacter() != 0);
    const auto handler = field.createAccessibilityHandler();
    auto* text = handler->getTextInterface();
    REQUIRE(text != nullptr);
    CHECK(text->isDisplayingProtectedText());
    CHECK_FALSE(text->getAllText().contains("test-value"));
    field.onReturnKey();
    field.onReturnKey();
    AudioMidiModel model;
    model.hasHuggingFaceToken = true;
    panel.setModel(model);
    CHECK(field.isEmpty());
    CHECK(remove.isEnabled());
    CHECK(save.getButtonText() == "Replace token");
    field.setText("test-value");
    save.onClick();
    field.setText("discard");
    remove.onClick();
    field.setText("discard");
    panel.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
    const std::vector<Kind> expected { Kind::NoteModel, Kind::OpenMuScriptorLicense, Kind::OpenHuggingFaceTokens,
                                      Kind::SaveHuggingFaceToken, Kind::SaveHuggingFaceToken,
                                      Kind::RemoveHuggingFaceToken, Kind::Done };
    CHECK(actions == expected);
}

TEST_CASE("The PRISM YouTube section shows the search at once and sends typed row actions")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PrismPanel panel;
    panel.setSize(narrowPageWidth, tokens::canvas::height);
    std::vector<PrismAction> actions;
    panel.setActionCallback([&actions](const PrismAction& action) { actions.push_back(action); });

    CHECK_FALSE(panel.searchField().isVisible());

    PrismPanelModel model;
    model.youtube.state = PrismYouTubeState::Ready;
    panel.setModel(model);
    REQUIRE(panel.searchField().isVisible());
    CHECK(panel.searchField().model().detail == "The first search downloads yt-dlp, Deno, and FFmpeg.");
    CHECK(panel.searchField().model().placeholder == "Search YouTube or paste a link");
    CHECK_FALSE(panel.resultRow(0).isVisible());
    model.youtube.toolsReady = true;
    panel.setModel(model);
    CHECK(panel.searchField().model().detail == "Only the search text goes to YouTube.");

    for (int index = 0; index < PrismPanel::maximumSearchRows; ++index)
        model.youtube.results.push_back({ "Video" + juce::String(index).paddedLeft('0', 6), "Title " + juce::String(index),
                                          "Channel, 3:58", index % 2 == 0 ? "YouTube" : "YouTube Music" });
    model.youtube.results[0].id = "AbCdEf123_-";
    model.youtube.results[1].id = "ZyXwVu987_-";
    for (int index = 0; index < PrismPanel::maximumRecentRows; ++index)
        model.recent.push_back({ juce::String(index), "Source " + juce::String(index), "0:10, 48.0 kHz, mono, cached" });
    model.sourceId = "0";
    model.sourceName = "Source 0";
    model.waveform.assign(64, { -0.5f, 0.5f });
    panel.setModel(model);
    CHECK_FALSE(panel.searchField().isVisible());
    CHECK_FALSE(panel.recentRow(0).isVisible());
    panel.changeSourceButton().onClick();
    CHECK(panel.searchField().isVisible());
    CHECK(panel.recentRow(0).isVisible());
    for (int index = 0; index < PrismPanel::maximumSearchRows; ++index)
    {
        const auto row = static_cast<std::size_t>(index);
        REQUIRE(panel.resultRow(row).isVisible());
        REQUIRE(panel.importButton(row).isVisible());
        CHECK(panel.importButton(row).isEnabled());
        // Import sits inside its row, at the right of the title and the source badge.
        CHECK(panel.resultRow(row).getBounds().contains(panel.importButton(row).getBounds()));
    }
    CHECK(panel.resultRow(1).model().statusText == "YouTube Music");
    CHECK(panel.importButton(1).getTitle() == "Import Title 1");
    // The still sits in the row leading area. A row without an image keeps an empty well in the same place.
    CHECK_FALSE(panel.thumbnailImage(1).isValid());
    REQUIRE(panel.thumbnailView(1).isVisible());
    CHECK(panel.resultRow(1).getBounds().contains(panel.thumbnailView(1).getBounds()));
    CHECK(panel.thumbnailView(1).getWidth() == tokens::canvas::prism::thumbnailWidth);
    CHECK(panel.resultRow(1).model().leadingWidth >= tokens::canvas::prism::thumbnailWidth);
    model.youtube.results[1].thumbnail = juce::Image(juce::Image::RGB, 128, 72, true, juce::SoftwareImageType());
    panel.setModel(model);
    CHECK(panel.thumbnailImage(1).isValid());

    const auto waveformBounds = panel.waveformView().getBounds();
    model.youtube.selectedId = "AbCdEf123_-";
    panel.setModel(model);
    CHECK(panel.resultRow(0).model().selected);
    CHECK(panel.waveformView().getBounds() == waveformBounds);

    const auto& page = *panel.waveformView().getParentComponent();
    const auto footerTop = page.getHeight() - tokens::space::lg - tokens::type::caption.lineHeight;
    for (auto* child : page.getChildren())
        if (child->isVisible())
            CHECK(child->getBottom() <= footerTop);
    CHECK(panel.waveformView().getY() > panel.resultRow(PrismPanel::maximumSearchRows - 1).getBottom());
    CHECK(page.getHeight() > panel.getHeight());

    actions.clear();
    panel.importButton(1).onClick();
    REQUIRE(actions.size() == 1);
    CHECK(actions.back().kind == PrismActionKind::ImportResult);
    CHECK(actions.back().value == "ZyXwVu987_-");
    panel.resultRow(1).select();
    REQUIRE(actions.size() == 2);
    CHECK(actions.back().kind == PrismActionKind::SelectResult);
    CHECK(actions.back().value == "ZyXwVu987_-");

    model.state = PrismImportState::Importing;
    panel.setModel(model);
    CHECK_FALSE(panel.importButton(0).isEnabled());
    CHECK_FALSE(panel.searchButton().isEnabled());
    model.sourceId = "imported";
    panel.setModel(model);
    CHECK_FALSE(panel.searchField().isVisible());
    CHECK_FALSE(panel.recentRow(0).isVisible());
}

TEST_CASE("Each PRISM recent source row has a Remove button that names the source and works during a job")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PrismPanel panel;
    std::vector<PrismAction> actions;
    panel.setActionCallback([&actions](const PrismAction& action) { actions.push_back(action); });
    PrismPanelModel model;
    model.recent = { { "a1", "Lead.wav", "0:48, 44.1 kHz, stereo, cached" },
                     { "b2", "Pad.wav", "0:12, 48.0 kHz, mono, cached" } };
    panel.setModel(model);
    panel.setSize(tokens::canvas::width, tokens::canvas::height - tokens::editor::topBarHeight);

    auto& row = panel.recentRow(1);
    auto& remove = panel.recentRemoveButton(1);
    REQUIRE(row.isVisible());
    REQUIRE(remove.isVisible());
    CHECK(remove.model().label == "Remove Pad.wav");
    // The button sits in the trailing area of its row, so it never covers the title or the detail.
    CHECK(row.getBounds().contains(remove.getBounds()));
    CHECK(remove.getX() >= row.getRight() - row.model().trailingWidth);
    CHECK_FALSE(panel.recentRemoveButton(2).isVisible());

    // A row cannot open a source during a job, but Remove still works.
    model.state = PrismImportState::Importing;
    panel.setModel(model);
    CHECK_FALSE(row.model().enabled);
    remove.press();
    REQUIRE(actions.size() == 1);
    CHECK(actions.back().kind == PrismActionKind::RemoveSource);
    CHECK(actions.back().value == "b2");
}

TEST_CASE("The PRISM panel shows the notes of the selected stem as readable static text")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PrismPanel panel;
    panel.setSize(narrowPageWidth, tokens::canvas::height);
    PrismPanelModel model;
    model.sourceId = "a1";
    model.sourceName = "Lead.wav";
    model.sampleRate = 44100.0;
    model.frameCount = 48 * 44100;
    model.clipStart = 12 * 44100;
    model.clipEnd = model.clipStart + 44100;
    model.waveform.assign(64, { -0.5f, 0.5f });
    model.stems = { { "bass", "Bass" }, { "other", "Other" } };
    model.selectedStem = "other";
    model.noteModel = "MuScriptor Large";
    model.notesState = PrismNotesState::Running;
    panel.setModel(model);
    CHECK(panel.notesCaption().getText() == "MuScriptor Large is finding notes in Other.");
    model.activity = "Downloading MuScriptor Large";
    panel.setModel(model);
    CHECK(panel.notesCaption().getText() == "Downloading MuScriptor Large.");
    model.activity.clear();
    panel.setModel(model);
    CHECK_FALSE(panel.noteLine(0).isVisible());

    model.notesState = PrismNotesState::Ready;
    model.notes = { { 69, 440.0, 12.1, 12.9 }, { 61, 277.18, 12.25, 13.0 } };
    panel.setModel(model);

    REQUIRE(panel.noteLine(0).isVisible());
    CHECK(panel.noteLine(0).getText() == "A4, 440.0 Hz, 0:12.10 to 0:12.90");
    CHECK(panel.noteLine(1).getText() == "C#4, 277.2 Hz, 0:12.25 to 0:13.00");
    CHECK(panel.noteLine(0).getTitle() == panel.noteLine(0).getText());
    CHECK(panel.noteLine(0).createAccessibilityHandler()->getRole() == juce::AccessibilityRole::staticText);
    CHECK_FALSE(panel.noteLine(2).isVisible());
    CHECK(panel.notesCaption().getText() == "MuScriptor Large found 2 notes in Other.");
    CHECK_FALSE(panel.noNotesBanner().isVisible());
    CHECK(panel.noteLine(0).getY() > panel.stemChip(0).getBottom());

    model.notes.assign(static_cast<std::size_t>(PrismPanel::maximumNoteRows) + 2, { 60, 261.63, 12.0, 12.5 });
    panel.setModel(model);
    CHECK(panel.noteLine(static_cast<std::size_t>(PrismPanel::maximumNoteRows) - 1).isVisible());
    CHECK(panel.notesCaption().getText() == "MuScriptor Large found 8 notes in Other. The first 6 show here.");
    const auto footerTop = panel.getHeight() - tokens::space::xl - tokens::type::caption.lineHeight;
    CHECK(panel.noteLine(static_cast<std::size_t>(PrismPanel::maximumNoteRows) - 1).getBottom() <= footerTop);

    model.notes.clear();
    panel.setSize(1024, tokens::canvas::height);
    panel.setModel(model);
    CHECK(panel.noNotesBanner().isVisible());
    CHECK(panel.noNotesBanner().getHeight() == panel.noNotesBanner().wrappedHeight(panel.noNotesBanner().getWidth()));
    CHECK(panel.noNotesBanner().getTitle() == "MuScriptor Large found no notes in Other. Mark another clip or select another stem.");
    CHECK_FALSE(panel.notesCaption().isVisible());
    CHECK_FALSE(panel.noteLine(0).isVisible());

    model.notesState = PrismNotesState::Stopped;
    panel.setModel(model);
    CHECK_FALSE(panel.noNotesBanner().isVisible());
    CHECK(panel.notesCaption().getText() == "Note analysis stopped. Select Other again to find the notes.");

    model.notesState = PrismNotesState::Failed;
    panel.setModel(model);
    CHECK_FALSE(panel.noNotesBanner().isVisible());
    CHECK(panel.notesCaption().getText()
          == "MuScriptor Large did not find the notes in Other. Read the message, then select Other again.");

    // Notes show only for a selected stem of the open source.
    model.notesState = PrismNotesState::Ready;
    model.notes = { { 69, 440.0, 12.1, 12.9 } };
    model.selectedStem.clear();
    panel.setModel(model);
    CHECK_FALSE(panel.noteLine(0).isVisible());
    CHECK_FALSE(panel.notesCaption().isVisible());
    model.notesState = PrismNotesState::None;
    model.selectedStem = "other";
    panel.setModel(model);
    CHECK_FALSE(panel.noteLine(0).isVisible());
}

TEST_CASE("The PRISM transport sends Play, Seek, and Space marks, and Separate stems shows for waiting clips")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PrismPanel panel;
    panel.setSize(narrowPageWidth, tokens::canvas::height);
    std::vector<PrismAction> actions;
    panel.setActionCallback([&actions](const PrismAction& action) { actions.push_back(action); });

    // Without a source, the keys stay with the page owner.
    CHECK_FALSE(panel.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    CHECK_FALSE(panel.keyPressed(juce::KeyPress('p')));
    CHECK_FALSE(panel.playSourceButton().isVisible());

    PrismPanelModel model;
    model.sourceId = "a1";
    model.sourceName = "Lead.wav";
    model.sampleRate = 44100.0;
    model.frameCount = 48 * 44100;
    model.durationSeconds = 48.0;
    model.waveform.assign(64, { -0.5f, 0.5f });
    panel.setModel(model);
    REQUIRE(panel.playSourceButton().isVisible());
    CHECK_FALSE(panel.playSourceButton().isEnabled());
    CHECK_FALSE(panel.playClipButton().isVisible());
    CHECK_FALSE(panel.playStemButton().isVisible());
    CHECK_FALSE(panel.separateButton().isVisible());
    CHECK(panel.playSourceButton().getY() > panel.waveformView().getBottom());
    CHECK(panel.timeText() == "0:00.0 / 0:48.0");

    // P and Space go to the owner. Escape goes only while a clip start waits. A modifier keeps the key for others.
    CHECK(panel.keyPressed(juce::KeyPress('p')));
    CHECK(panel.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    CHECK_FALSE(panel.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    CHECK_FALSE(panel.keyPressed(juce::KeyPress('p', juce::ModifierKeys::ctrlModifier, 0)));
    REQUIRE(actions.size() == 2);
    CHECK(actions[0].kind == PrismActionKind::PlaySource);
    CHECK(actions[1].kind == PrismActionKind::MarkPoint);
    // The waveform passes the keys to the page.
    CHECK_FALSE(panel.waveformView().keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));

    actions.clear();
    model.listen.canPlay = true;
    model.listen.playing = PrismListenState::Source;
    model.listen.marking = true;
    model.listen.markIn = 12 * 44100;
    model.listen.playhead = 13 * 44100;
    panel.setModel(model);
    CHECK(panel.playSourceButton().isEnabled());
    CHECK(panel.playSourceButton().getButtonText() == "Pause");
    CHECK(panel.timeText() == "0:13.0 / 0:48.0");
    CHECK(panel.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    REQUIRE(actions.size() == 1);
    CHECK(actions[0].kind == PrismActionKind::CancelMark);
    panel.setPlayhead(24 * 44100);
    CHECK(panel.model().listen.playhead == 24 * 44100);
    CHECK(panel.timeText() == "0:24.0 / 0:48.0");
    juce::Image image(juce::Image::ARGB, panel.getWidth(), panel.getHeight(), true);
    juce::Graphics graphics(image);
    panel.paintEntireComponent(graphics, false);

    // A click on the waveform moves the playhead and marks nothing. The time strip scrubs on each drag step.
    actions.clear();
    auto& waveform = panel.waveformView();
    click(waveform);
    REQUIRE(actions.size() == 1);
    CHECK(actions[0].kind == PrismActionKind::Seek);
    const auto middle = actions[0].value.getLargeIntValue();
    CHECK(middle > 23 * 44100);
    CHECK(middle < 25 * 44100);
    actions.clear();
    waveform.mouseDown(mouseEvent(waveform, { 10.0f, 6.0f }));
    waveform.mouseDrag(mouseEvent(waveform, { static_cast<float>(waveform.getWidth()) - 10.0f, 6.0f }));
    waveform.mouseUp(mouseEvent(waveform, { static_cast<float>(waveform.getWidth()) - 10.0f, 6.0f }));
    REQUIRE(actions.size() == 2);
    CHECK(actions[0].kind == PrismActionKind::Seek);
    CHECK(actions[1].kind == PrismActionKind::Seek);
    CHECK(actions[0].value.getLargeIntValue() < actions[1].value.getLargeIntValue());

    // A marked clip shows Play clip, a stem shows Play stem, and waiting clips show Separate.
    actions.clear();
    model.listen = {};
    model.listen.canPlay = true;
    model.listen.canPlayStem = true;
    model.clips = { { 12 * 44100, 13 * 44100 } };
    model.clipStart = model.clips[0].start;
    model.clipEnd = model.clips[0].end;
    model.pendingClips = 1;
    panel.setModel(model);
    CHECK(panel.playSourceButton().getButtonText() == "Play");
    REQUIRE(panel.playClipButton().isVisible());
    REQUIRE(panel.playStemButton().isVisible());
    REQUIRE(panel.separateButton().isVisible());
    CHECK(panel.separateButton().getButtonText() == "Separate stems");
    click(panel.playClipButton());
    click(panel.playStemButton());
    click(panel.separateButton());
    REQUIRE(actions.size() == 3);
    CHECK(actions[0].kind == PrismActionKind::PlayClip);
    CHECK(actions[0].value == "0");
    CHECK(actions[1].kind == PrismActionKind::PlayStem);
    CHECK(actions[2].kind == PrismActionKind::SeparateClips);
    model.listen.playing = PrismListenState::Clip;
    model.listen.clip = 0;
    model.pendingClips = 2;
    panel.setModel(model);
    CHECK(panel.playClipButton().getButtonText() == "Stop clip");
    CHECK(panel.separateButton().getButtonText() == "Separate stems");
}

TEST_CASE("The PRISM clip chips select a clip slot, Add clip adds one, and both wait while a job runs")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PrismPanel panel;
    panel.setSize(narrowPageWidth, tokens::canvas::height);
    std::vector<PrismAction> actions;
    panel.setActionCallback([&actions](const PrismAction& action) { actions.push_back(action); });
    PrismPanelModel model;
    model.sourceId = "a1";
    model.sourceName = "Lead.wav";
    model.sampleRate = 44100.0;
    model.frameCount = 48 * 44100;
    model.waveform.assign(64, { -0.5f, 0.5f });
    panel.setModel(model);
    CHECK_FALSE(panel.clipChip(0).isVisible());
    CHECK_FALSE(panel.addClipButton().isVisible());

    // One empty slot shows its chip. Add clip shows only after the clip is marked.
    model.clips = { PrismClipRow {} };
    panel.setModel(model);
    CHECK(panel.clipChip(0).isVisible());
    CHECK_FALSE(panel.clipChip(1).isVisible());
    CHECK_FALSE(panel.addClipButton().isVisible());
    model.clips = { { 12 * 44100, 13 * 44100 } };
    model.clipStart = model.clips[0].start;
    model.clipEnd = model.clips[0].end;
    panel.setModel(model);
    CHECK(panel.clipChip(0).getButtonText() == "Clip 1");
    CHECK(panel.clipChip(0).isSelected());
    REQUIRE(panel.addClipButton().isVisible());
    CHECK(panel.clipChip(0).getY() > panel.waveformView().getBottom());
    click(panel.addClipButton());
    REQUIRE(actions.size() == 1);
    CHECK(actions[0].kind == PrismActionKind::AddClip);

    // Two slots with the second selected. The waveform paints both clips and edits only the second.
    actions.clear();
    model.clips.push_back({ 20 * 44100, 21 * 44100 });
    model.selectedClip = 1;
    model.clipStart = model.clips[1].start;
    model.clipEnd = model.clips[1].end;
    model.stems = { { "other", "Other" } };
    panel.setModel(model);
    CHECK(panel.clipChip(1).isVisible());
    CHECK(panel.clipChip(1).isSelected());
    CHECK_FALSE(panel.clipChip(0).isSelected());
    CHECK_FALSE(panel.addClipButton().isVisible());
    CHECK(panel.stemChip(0).getY() > panel.clipChip(1).getBottom());
    CHECK(panel.waveformView().getDescription().endsWith("Clip 2: 0:20.0 to 0:21.0, 1.0 s"));
    juce::Image image(juce::Image::ARGB, panel.getWidth(), panel.getHeight(), true);
    juce::Graphics graphics(image);
    panel.paintEntireComponent(graphics, false);
    click(panel.clipChip(0));
    REQUIRE(actions.size() == 1);
    CHECK(actions[0].kind == PrismActionKind::SelectClip);
    CHECK(actions[0].value == "0");
    CHECK(panel.waveformView().keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    REQUIRE(actions.size() == 2);
    CHECK(actions[1].kind == PrismActionKind::MarkClip);
    CHECK(actions[1].value == juce::String(20 * 44100) + "-" + juce::String(21 * 44100));

    // An empty second slot asks for a mark with a gap.
    model.clips[1] = {};
    model.clipStart = model.clipEnd = 0;
    panel.setModel(model);
    CHECK(panel.waveformView().getDescription().endsWith("Drag across the waveform to mark clip 2. Leave a gap between the two clips."));

    actions.clear();
    model.clips = { { 12 * 44100, 13 * 44100 } };
    model.selectedClip = 0;
    model.state = PrismImportState::Importing;
    panel.setModel(model);
    CHECK_FALSE(panel.clipChip(0).isEnabled());
    CHECK_FALSE(panel.addClipButton().isEnabled());
    click(panel.clipChip(0));
    click(panel.addClipButton());
    CHECK(actions.empty());
}

TEST_CASE("The PRISM SEPARATOR row shows the model of the clip, sends a change, and waits while a job runs")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PrismPanel panel;
    panel.setSize(narrowPageWidth, tokens::canvas::height);
    std::vector<PrismAction> actions;
    panel.setActionCallback([&actions](const PrismAction& action) { actions.push_back(action); });
    PrismPanelModel model;
    model.sourceId = "a1";
    model.sourceName = "Lead.wav";
    model.sampleRate = 44100.0;
    model.frameCount = 48 * 44100;
    model.waveform.assign(64, { -0.5f, 0.5f });
    model.clips = { { 12 * 44100, 13 * 44100 } };
    model.clipStart = model.clips[0].start;
    model.clipEnd = model.clips[0].end;
    model.stems = { { "other", "Other" } };
    panel.setModel(model);
    CHECK_FALSE(panel.separatorSelector().isVisible());
    CHECK_FALSE(panel.separatorCaption().isVisible());

    model.canChooseSeparator = true;
    panel.setModel(model);
    REQUIRE(panel.separatorSelector().isVisible());
    CHECK(panel.separatorSelector().model().value == 0.0);
    CHECK(panel.separatorCaption().getText()
          == "The first DeFormer use downloads about 330 MB.");
    CHECK(panel.separatorSelector().getY() > panel.clipChip(0).getBottom());
    CHECK(panel.separatorCaption().getY() >= panel.separatorSelector().getBottom());
    CHECK(panel.stemChip(0).getY() > panel.separatorCaption().getBottom());

    panel.separatorSelector().keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
    REQUIRE(actions.size() == 1);
    CHECK(actions[0].kind == PrismActionKind::SelectSeparator);
    CHECK(actions[0].value == "deformer");

    model.separator = "deformer";
    panel.setModel(model);
    CHECK(panel.separatorSelector().model().value == 1.0);
    panel.separatorSelector().keyPressed(juce::KeyPress(juce::KeyPress::leftKey));
    REQUIRE(actions.size() == 2);
    CHECK(actions[1].value == "htdemucs");

    actions.clear();
    model.state = PrismImportState::Importing;
    panel.setModel(model);
    CHECK_FALSE(panel.separatorSelector().model().enabled);
    panel.separatorSelector().keyPressed(juce::KeyPress(juce::KeyPress::leftKey));
    CHECK(actions.empty());
}

TEST_CASE("The PRISM panel shows the 12 DeFormer stems in wrapped rows and the progress of the job")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PrismPanel panel;
    panel.setSize(tokens::canvas::width, tokens::canvas::height - tokens::editor::topBarHeight);
    std::vector<PrismAction> actions;
    panel.setActionCallback([&actions](const PrismAction& action) { actions.push_back(action); });
    PrismPanelModel model;
    model.sourceId = "a1";
    model.sourceName = "Lead.wav";
    model.sampleRate = 44100.0;
    model.frameCount = 48 * 44100;
    model.clipStart = 12 * 44100;
    model.clipEnd = model.clipStart + 44100;
    model.waveform.assign(64, { -0.5f, 0.5f });
    model.stems = { { "drums", "Drums" }, { "bass", "Bass" }, { "vocals", "Vocals" }, { "piano", "Piano" },
                    { "ac_guitar", "Acoustic guitar" }, { "el_guitar", "Electric guitar" }, { "wind", "Wind" },
                    { "pitched_perc", "Pitched percussion" }, { "keys", "Keys" }, { "sitar", "Sitar" },
                    { "fx", "Effects" }, { "strings", "Strings" } };
    model.selectedStem = "keys";
    panel.setModel(model);

    REQUIRE(model.stems.size() == static_cast<std::size_t>(PrismPanel::maximumStems));
    for (std::size_t index = 0; index < model.stems.size(); ++index)
    {
        REQUIRE(panel.stemChip(index).isVisible());
        CHECK(panel.stemChip(index).getButtonText() == model.stems[index].name);
        CHECK(panel.getLocalBounds().contains(panel.stemChip(index).getBounds()));
    }
    CHECK(panel.stemChip(8).isSelected());
    CHECK(panel.stemChip(11).getY() > panel.stemChip(0).getBottom());
    click(panel.stemChip(4));
    REQUIRE(actions.size() == 1);
    CHECK(actions[0].kind == PrismActionKind::SelectStem);
    CHECK(actions[0].value == "ac_guitar");

    // The model starts before it reports a fraction.
    model.state = PrismImportState::Importing;
    model.activity = "Separating 0:12.0 to 0:13.0 with DeFormer";
    panel.setModel(model);
    CHECK_FALSE(panel.activityProgressBar().isVisible());
    model.activityElapsed = "0:03 elapsed";
    panel.setModel(model);
    REQUIRE(panel.activityProgressBar().isVisible());
    CHECK(panel.activityProgressBar().isIndeterminate());
    CHECK(panel.activityProgressBar().createAccessibilityHandler()->getValueInterface() == nullptr);
    model.activityProgress = 0.25;
    panel.setModel(model);
    REQUIRE(panel.activityProgressBar().isVisible());
    CHECK(panel.activityProgressBar().getValue() == 0.25);
    CHECK_FALSE(panel.activityProgressBar().isIndeterminate());
    CHECK(panel.activityProgressBar().createAccessibilityHandler()->getValueInterface() != nullptr);
    CHECK(panel.activityProgressBar().getY() >= panel.cancelButton().getBottom());
    model.state = PrismImportState::Idle;
    panel.setModel(model);
    CHECK_FALSE(panel.activityProgressBar().isVisible());
}

TEST_CASE("The PRISM job tray shows the progress of the current job below its row")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PrismJobTray tray;
    tray.setSize(tokens::canvas::jobTrayWidth, 0);
    PrismJobTrayModel model;
    model.current = PrismJobRow { "7", "Downloading DeFormer", {}, PrismJobState::Running };
    tray.setModel(model);
    CHECK_FALSE(tray.currentProgressBar().isVisible());
    const auto height = tray.getHeight();

    model.current->elapsed = "0:08 elapsed";
    tray.setModel(model);
    CHECK(tray.currentProgressBar().isIndeterminate());
    CHECK(tray.currentRow().model().statusText == "0:08 elapsed");
    CHECK(tray.cancelButton().isEnabled());
    const auto movingHeight = tray.getHeight();
    model.current->progress = 0.5;
    tray.setModel(model);
    REQUIRE(tray.currentProgressBar().isVisible());
    CHECK(tray.currentProgressBar().getValue() == 0.5);
    CHECK_FALSE(tray.currentProgressBar().isIndeterminate());
    CHECK(tray.getHeight() == movingHeight);
    CHECK(tray.currentProgressBar().getY() >= tray.currentRow().getBottom());
    CHECK(tray.getHeight() > height);
    CHECK(tray.getLocalBounds().contains(tray.currentProgressBar().getBounds()));
}

TEST_CASE("The PRISM note actions send their semitones, and a note above MIDI 127 is unavailable")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PrismPanel panel;
    panel.setSize(narrowPageWidth, tokens::canvas::height);
    std::vector<PrismAction> actions;
    panel.setActionCallback([&actions](const PrismAction& action) { actions.push_back(action); });
    PrismPanelModel model;
    model.sourceId = "a1";
    model.sourceName = "Lead.wav";
    model.sampleRate = 44100.0;
    model.frameCount = 48 * 44100;
    model.clipStart = 12 * 44100;
    model.clipEnd = model.clipStart + 44100;
    model.waveform.assign(64, { -0.5f, 0.5f });
    model.stems = { { "other", "Other" } };
    model.selectedStem = "other";
    model.match = { PrismMatchState::Improved, 48, 96, "Filter 1 Cutoff", "105 Hz", "1.5 kHz", "Filter 1" };
    model.match.canPlay = true;
    panel.setModel(model);
    // Without a root note, the note actions stay hidden.
    CHECK(panel.playCandidateButton().isVisible());
    CHECK_FALSE(panel.noteButton(0).isVisible());

    model.match.rootNote = 60;
    panel.setModel(model);
    for (std::size_t index = 0; index < prismNoteOffsets.size(); ++index)
    {
        REQUIRE(panel.noteButton(index).isVisible());
        CHECK(panel.noteButton(index).isEnabled());
        click(panel.noteButton(index));
    }
    REQUIRE(actions.size() == 4);
    CHECK(actions[2].kind == PrismActionKind::PlayNote);
    CHECK(actions[2].value == "7");
    CHECK(actions[3].value == "12");
    CHECK(panel.noteButton(0).getY() > panel.playCandidateButton().getBottom());
    CHECK(panel.matchCaption().getY() > panel.noteButton(0).getBottom());

    model.match.playing = PrismAuditionState::Note;
    model.match.playingOffset = 7;
    panel.setModel(model);
    CHECK(panel.matchCaption().getText() == "Playing +5th, G4, on the candidate. Live sound is paused until it stops.");
    CHECK(panel.stopPlaybackButton().isEnabled());

    // +Oct of G#8, MIDI 116, is MIDI 128, so it is unavailable. A running job disables every note.
    actions.clear();
    model.match.playing = PrismAuditionState::None;
    model.match.rootNote = 116;
    panel.setModel(model);
    CHECK(panel.noteButton(2).isEnabled());
    CHECK_FALSE(panel.noteButton(3).isEnabled());
    click(panel.noteButton(3));
    CHECK(actions.empty());
    model.state = PrismImportState::Importing;
    panel.setModel(model);
    CHECK_FALSE(panel.noteButton(0).isEnabled());
}

TEST_CASE("PRISM uses the full waveform width and stacks setup and results on narrow pages")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PrismPanel panel;
    PrismPanelModel model;
    model.sourceId = "a1";
    model.sourceName = "Lead.wav";
    model.sampleRate = 44100.0;
    model.frameCount = 48 * 44100;
    model.clipStart = 12 * 44100;
    model.clipEnd = model.clipStart + 44100;
    model.waveform.assign(64, { -0.5f, 0.5f });
    model.recent = { { "a1", "Lead.wav", "0:48, 44.1 kHz, stereo, cached" } };
    model.stems = { { "other", "Other" } };
    model.selectedStem = "other";
    model.notesState = PrismNotesState::Ready;
    model.notes = { { 69, 440.0, 12.1, 12.9 } };
    model.match = { PrismMatchState::Improved, 48, 96, "Filter 1 Cutoff", "105 Hz", "1.5 kHz", "Filter 1" };
    model.match.canSave = true;
    panel.setModel(model);

    panel.setSize(tokens::canvas::width, tokens::canvas::height - tokens::editor::topBarHeight);
    CHECK_FALSE(panel.openButton().isVisible());
    CHECK_FALSE(panel.recentRow(0).isVisible());
    CHECK(panel.waveformView().getX() == tokens::space::xl);
    CHECK(panel.waveformView().getRight() == panel.getWidth() - tokens::space::xl);
    CHECK(panel.waveformView().getY() > panel.changeSourceButton().getBottom());
    CHECK(panel.stemChip(0).getY() > panel.waveformView().getBottom());
    CHECK(panel.noteLine(0).getRight() < panel.matchScoreLine().getX());
    CHECK(panel.matchScoreLine().getY() < panel.noteLine(0).getY());
    CHECK(panel.saveCandidateButton().getRight() <= panel.getWidth() - tokens::space::xl);
    for (auto* child : panel.waveformView().getParentComponent()->getChildren())
        if (child->isVisible())
            CHECK(panel.getLocalBounds().contains(child->getBounds()));

    panel.setSize(narrowPageWidth, tokens::canvas::height - tokens::editor::topBarHeight);
    CHECK(panel.waveformView().getY() > panel.changeSourceButton().getBottom());
    CHECK(panel.stemChip(0).getY() > panel.waveformView().getBottom());
    CHECK(panel.matchScoreLine().getY() > panel.noteLine(0).getBottom());
}

TEST_CASE("PRISM sends the NOTE MODEL size only while the controller allows a change")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PrismPanel panel;
    panel.setSize(600, tokens::canvas::height);
    PrismPanelModel model;
    panel.setModel(model);
    CHECK_FALSE(panel.noteModelSelector().isVisible());
    model.sourceId = "a1";
    model.noteModelSize = "medium";
    model.canChooseNoteModel = true;
    std::vector<PrismAction> actions;
    panel.setActionCallback([&](const auto& action) { actions.push_back(action); });
    panel.setModel(model);
    CHECK(panel.noteModelSelector().isVisible());
    panel.noteModelSelector().keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
    REQUIRE(actions.size() == 1);
    CHECK(actions.back().kind == PrismActionKind::SelectNoteModel);
    CHECK(actions.back().value == "large");
    model.canChooseNoteModel = false;
    panel.setModel(model);
    panel.noteModelSelector().keyPressed(juce::KeyPress(juce::KeyPress::leftKey));
    CHECK(actions.size() == 1);
}

TEST_CASE("PRISM separates search mode, viewed result and ranked playback across the time limit")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PrismPanel panel;
    panel.setSize(600, tokens::canvas::height);
    PrismPanelModel model;
    model.sourceId = "a1";
    model.stems = { { "keys", "Keys" } };
    model.selectedStem = "keys";
    model.canChooseMatchMode = true;
    model.matchMode = "scratch";
    model.canStartMatch = true;
    std::vector<PrismAction> actions;
    panel.setActionCallback([&](const auto& action) { actions.push_back(action); });
    panel.setModel(model);
    panel.matchModeSelector().keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
    REQUIRE(actions.size() == 1);
    CHECK(actions.back().kind == PrismActionKind::SelectMatchMode);
    CHECK(actions.back().value == "both");
    REQUIRE(panel.startMatchButton().isVisible());
    panel.startMatchButton().onClick();
    CHECK(actions.back().kind == PrismActionKind::StartMatch);
    model.state = PrismImportState::Importing;
    model.activeMatchRun = 123;
    model.activeMatchSeconds = 300;
    model.matchMode = "both";
    model.canSwitchResult = true;
    model.canPlayReference = true;
    panel.setModel(model);
    auto& page = *panel.waveformView().getParentComponent();
    auto* extend = dynamic_cast<ActionButton*>(page.findChildWithID("+60 s"));
    REQUIRE(extend != nullptr);
    CHECK(extend->isVisible());
    CHECK_FALSE(panel.startMatchButton().isVisible());
    extend->onClick();
    CHECK(actions.back().kind == PrismActionKind::ExtendMatch);
    panel.resultModeSelector().keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
    CHECK(actions.back().kind == PrismActionKind::SelectResultMode);
    CHECK(actions.back().value == "scratch");
    model.resultMode = "scratch";
    model.previews = { { 41, 5.1, 88, 88 }, { 38, 4.9, 86, 86 }, { 39, 5.0, 83, 86 } };
    model.matchPaused = true;
    panel.setModel(model);
    REQUIRE(panel.playReferenceButton().isEnabled());
    panel.playReferenceButton().onClick();
    CHECK(actions.back().kind == PrismActionKind::PlayReference);
    auto* third = dynamic_cast<ActionButton*>(page.findChildWithID("Play 3"));
    REQUIRE(third != nullptr);
    REQUIRE(third->isVisible());
    CHECK(third->getTitle().contains("score 83"));
    third->onClick();
    CHECK(actions.back().kind == PrismActionKind::PreviewImprovement);
    CHECK(actions.back().value == "scratch");
    CHECK(actions.back().run == 123);
    CHECK(actions.back().render == 39);
    CHECK(extend->getButtonText() == "Continue +60 s");
    extend->onClick();
    CHECK(actions.back().kind == PrismActionKind::ContinueMatch);
    CHECK(actions.back().run == 123);
    model.activeMatchRun = 0;
    model.matchPaused = false;
    model.state = PrismImportState::Idle;
    panel.setModel(model);
    CHECK_FALSE(extend->isVisible());
    CHECK(third->isVisible());
    CHECK(panel.playReferenceButton().isVisible());
}

TEST_CASE("PRISM identifies the Factory start and auditions search trials by run and result")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PrismPanel panel;
    panel.setSize(tokens::size::workflowMinWidth, tokens::canvas::height);
    PrismPanelModel model;
    model.sourceId = "source";
    model.activeMatchRun = 56;
    model.match.factoryPreset = "Amber Pluck";
    std::vector<PrismAction> actions;
    panel.setActionCallback([&](const auto& action) { actions.push_back(action); });
    panel.setModel(model);
    auto& page = *panel.waveformView().getParentComponent();
    auto* start = page.findChildWithID("prism.factoryPreset");
    auto* map = page.findChildWithID("prism.searchMap");
    auto* trial = page.findChildWithID("prism.trial");
    auto* toggle = dynamic_cast<ActionButton*>(page.findChildWithID("prism.heatmap"));
    REQUIRE(start != nullptr);
    REQUIRE(map != nullptr);
    REQUIRE(trial != nullptr);
    REQUIRE(toggle != nullptr);
    CHECK(start->isVisible());
    CHECK(start->getTitle().contains("Amber Pluck"));
    CHECK_FALSE(toggle->isVisible());
    auto& search = model.match.search;
    search.generation = 2;
    search.controls = { "Source 2 Level", "Filter 1 Cutoff", "Source 2 Pan" };
    search.best = { 0.8, 0.4, 0.11, 2, 0, { 0.5, 0.1, 0.7 }, 16 };
    search.samples = { search.best, { 0.5, 0.5, 0.23, 2, 1, { 0.4, 0.8, 0.2 }, 17 } };
    search.previous = { { 0.2, 0.3, 0.35, 1, 2, { 0.1, 0.9, 0.6 }, 0 } };
    search.heatmap = { search.previous.front().values, search.best.values };
    panel.setModel(model);
    CHECK(start->getBottom() <= map->getY());
    CHECK(map->getWantsKeyboardFocus());
    CHECK(trial->getRight() <= toggle->getX());
    CHECK(page.getLocalBounds().contains(toggle->getBounds()));
    click(*map);
    REQUIRE(actions.size() == 1);
    CHECK(actions.back().kind == PrismActionKind::PreviewImprovement);
    CHECK(actions.back().value == "factory");
    CHECK(actions.back().run == 56);
    CHECK(actions.back().render == 17);
    CHECK(toggle->getButtonText() == "Hide heatmap");
    CHECK(map->keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    CHECK(map->getDescription().contains("Filter 1 Cutoff  0.800"));
    panel.setModel(model);
    CHECK(map->getDescription().contains("Filter 1 Cutoff  0.800"));
    CHECK(map->keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    CHECK(map->keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    CHECK(map->getDescription().contains("No audio"));
    CHECK(actions.size() == 1);
    model.resultMode = "scratch";
    model.match.scratch = true;
    panel.setModel(model);
    CHECK_FALSE(start->isVisible());
    CHECK(toggle->getButtonText() == "Show heatmap");
    CHECK(map->keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    REQUIRE(actions.size() == 2);
    CHECK(actions.back().value == "scratch");
    CHECK(actions.back().render == 16);
    model.match.search = {};
    panel.setModel(model);
    CHECK_FALSE(toggle->isVisible());
    CHECK_FALSE(map->getWantsKeyboardFocus());
}

TEST_CASE("The PRISM header names the stage, the selected clip and stem, and the next action")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PrismPanel panel;
    panel.setSize(tokens::canvas::width, tokens::canvas::height - tokens::editor::topBarHeight);
    PrismPanelModel model;
    panel.setModel(model);
    CHECK(panel.stageLine().getText() == "STEP 1 OF 4: CHOOSE AUDIO");
    CHECK(panel.selectionLine().getText() == "No audio selected");
    CHECK(panel.nextStepLine().getText().startsWith("Next: Drop a WAV file"));

    model.sourceId = "a1";
    model.sourceName = "Lead.wav";
    model.sampleRate = 44100.0;
    model.frameCount = 48 * 44100;
    panel.setModel(model);
    CHECK(panel.stageLine().getText() == "STEP 2 OF 4: MARK A CLIP");
    CHECK(panel.selectionLine().getText() == "No clip marked in Lead.wav");

    model.clipStart = 12 * 44100;
    model.clipEnd = model.clipStart + 44100;
    model.pendingClips = 1;
    panel.setModel(model);
    CHECK(panel.stageLine().getText() == "STEP 3 OF 4: SEPARATE STEMS");
    CHECK(panel.nextStepLine().getText().contains("Select Separate stems."));

    // A running job names its activity and asks the user to wait.
    model.pendingClips = 0;
    model.state = PrismImportState::Importing;
    model.activity = "Separating 0:12.0 to 0:13.0";
    panel.setModel(model);
    CHECK(panel.stageLine().getText() == "STEP 3 OF 4: SEPARATE STEMS, SEPARATING 0:12.0 TO 0:13.0");
    CHECK(panel.nextStepLine().getText().startsWith("Next: Wait for this step"));

    model.state = PrismImportState::Idle;
    model.activity.clear();
    model.stems = { { "other", "Other" } };
    model.selectedStem = "other";
    model.notesState = PrismNotesState::Ready;
    model.notes = { { 69, 440.0, 12.1, 12.9 } };
    model.match = { PrismMatchState::Improved, 48, 96, "Filter 1 Cutoff", "105 Hz", "1.5 kHz", "Filter 1" };
    model.match.canSave = true;
    model.match.canOpen = true;
    panel.setModel(model);
    CHECK(panel.stageLine().getText() == "STEP 4 OF 4: MATCH");
    CHECK(panel.selectionLine().getText() == "Clip 0:12.0 to 0:13.0, Other stem, in Lead.wav");
    CHECK(panel.nextStepLine().getText()
          == "Next: Select Load Candidate to play it in the editor, or Save As to keep it in My presets.");
    REQUIRE(panel.matchHelpLine().isVisible());
    CHECK(panel.matchHelpLine().getText().startsWith("The reference is the Other stem of the clip."));
    CHECK(panel.matchHelpLine().getY() >= panel.matchScoreLine().getBottom());
    // The header sits above the work area beside the title, so it does not cover the waveform.
    CHECK(panel.nextStepLine().getBottom() <= panel.waveformView().getY());
    CHECK(panel.stageLine().getX() > tokens::space::xl + tokens::canvas::prism::sourceColumnWidth);

    model.match.state = PrismMatchState::NoImprovement;
    panel.setModel(model);
    CHECK(panel.nextStepLine().getText() == "Next: Mark another clip or select another stem, then select Start matching.");
    CHECK(panel.matchHelpLine().getText().endsWith("how close the editor preset sounds to it."));

    // On a narrow page, a long source name is the part that the line cuts. The clip and the stem stay in view.
    model.sourceName = "Midnight Arpeggio extended club remix final master version 3.wav";
    panel.setSize(600, tokens::canvas::height - tokens::editor::topBarHeight);
    panel.setModel(model);
    const auto selection = panel.selectionLine().getText();
    const juce::String clipAndStem { "Clip 0:12.0 to 0:13.0, Other stem" };
    CHECK(selection.startsWith(clipAndStem + ", in "));
    CHECK(textWidth(selection, tokens::type::itemTitle) > static_cast<float>(panel.selectionLine().getWidth()));
    CHECK(textWidth(clipAndStem + ", in ", tokens::type::itemTitle)
          < static_cast<float>(panel.selectionLine().getWidth()));
}

TEST_CASE("The SAVE slot stays in a clean preset, so an edit moves no top bar control")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Fixture fixture;
    auto& shell = fixture.shell;
    shell.setFixedCanvas(true);
    shell.setSize(tokens::canvas::width, tokens::canvas::height);

    shell.setDocument({ "Glass Pad", false, true });
    REQUIRE_FALSE(shell.saveButton().isVisible());
    const auto canvasArea = [&shell](juce::Component& control)
    {
        return shell.canvas().getLocalArea(&control, control.getLocalBounds());
    };
    const auto name = canvasArea(shell.presetName());
    const auto saveAs = canvasArea(shell.saveAsButton());
    const auto slot = canvasArea(shell.saveButton());
    CHECK(slot.getRight() <= saveAs.getX());
    CHECK(name.getRight() <= slot.getX());

    shell.setUnsaved(true);
    REQUIRE(shell.saveButton().isVisible());
    CHECK(canvasArea(shell.saveButton()) == slot);
    CHECK(canvasArea(shell.presetName()) == name);
    CHECK(canvasArea(shell.saveAsButton()) == saveAs);
}

TEST_CASE("A tab click shows its selection at once, before the next frame")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Fixture fixture;
    auto& shell = fixture.shell;
    shell.setFixedCanvas(true);
    shell.setSize(tokens::canvas::width, tokens::canvas::height);

    // The callback runs in the click. The tab state changes before JUCE paints the next frame, with no posted message.
    click(shell.tabButton(EditorTab::Effects));
    CHECK(fixture.selected == std::vector { EditorTab::Effects });
    CHECK(shell.tabButton(EditorTab::Effects).model().selected);
    CHECK_FALSE(shell.tabButton(EditorTab::Synth).model().selected);
}

TEST_CASE("MIDI Settings sends one typed action for each edit and Escape sends Done")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    MidiSettingsPanel panel;
    panel.setSize(1461, 972);
    std::vector<AudioMidiAction> actions;
    panel.setActionCallback([&actions](const AudioMidiAction& action) { actions.push_back(action); });

    CHECK(panel.getTitle() == "MIDI Settings");
    CHECK(panel.isKeyboardFocusContainer());
    CHECK(panel.zoneSelector().model().enabled);
    CHECK(panel.zoneSelector().keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    CHECK(panel.channelSelector().keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    CHECK(panel.mpeToggle().keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    click(panel.resetButton());
    click(panel.doneButton());
    CHECK(panel.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));

    using Kind = AudioMidiAction::Kind;
    REQUIRE(actions.size() == 6);
    CHECK((actions[0].kind == Kind::MpeZone && actions[0].index == 1));
    CHECK((actions[1].kind == Kind::MpeChannels && actions[1].index == 13));
    CHECK((actions[2].kind == Kind::MpeEnabled && !actions[2].enabled));
    CHECK(actions[3].kind == Kind::ResetDefaults);
    CHECK(actions[4].kind == Kind::Done);
    CHECK(actions[5].kind == Kind::Done);

    // With MPE off, the zone and the member channels are disabled and send nothing.
    panel.setModel({ { false, false, 15 } });
    actions.clear();
    CHECK_FALSE(panel.zoneSelector().model().enabled);
    CHECK_FALSE(panel.channelSelector().model().enabled);
    panel.zoneSelector().keyPressed(juce::KeyPress(juce::KeyPress::downKey));
    panel.channelSelector().keyPressed(juce::KeyPress(juce::KeyPress::upKey));
    CHECK(actions.empty());

    // Tuning mode starts in Standard, does not depend on MPE, and sits under the MPE row inside the card.
    auto& mode = panel.tuningModeSelector();
    CHECK(mode.model().value == 0.0);
    CHECK(mode.model().enabled);
    CHECK(mode.model().label == "Tuning mode");
    CHECK(mode.choices().size() == 3);
    CHECK_FALSE(panel.maqamProfileSelector().isVisible());
    CHECK_FALSE(panel.maqamTonicSelector().isVisible());
    CHECK(mode.keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    REQUIRE(actions.size() == 1);
    CHECK((actions[0].kind == Kind::TuningMode && actions[0].index == 1));
    CHECK(mode.getY() >= panel.zoneSelector().getBottom());
    CHECK(panel.resetButton().getY() > mode.getBottom());
    CHECK(panel.cardBounds().contains(mode.getBounds()));
    CHECK(panel.controls().size() == 6);

    // Quarter-tone keys keeps the card. Maqam shows the profile and the tonic under the mode and grows the card.
    const auto standardCard = panel.cardBounds();
    MidiSettingsModel quarter;
    quarter.tuning.mode = TuningModeChoice::QuarterToneKeys;
    panel.setModel(quarter);
    CHECK(mode.model().value == 1.0);
    CHECK(panel.cardBounds() == standardCard);
    CHECK_FALSE(panel.maqamProfileSelector().isVisible());

    MidiSettingsModel maqam;
    maqam.tuning = { TuningModeChoice::Maqam, 1, 2 };
    panel.setModel(maqam);
    auto& profile = panel.maqamProfileSelector();
    auto& tonic = panel.maqamTonicSelector();
    CHECK(profile.isVisible());
    CHECK(tonic.isVisible());
    CHECK(profile.model().label == "Maqam profile");
    CHECK(profile.selectedIndex() == 1);
    REQUIRE(profile.choices().size() == 6);
    CHECK(profile.choices()[2].label == "Hijaz (Rast)");
    CHECK(profile.choices()[3].label == "Suznak");
    CHECK(profile.choices()[4].label == "Bayati (Rast)");
    CHECK(profile.choices()[5].label == "Nairuz");
    CHECK(tonic.model().label == "Tonic");
    CHECK(tonic.selectedIndex() == 2);
    CHECK(tonic.choices().size() == 12);
    CHECK(panel.cardBounds().getHeight() > standardCard.getHeight());
    CHECK(profile.getY() >= mode.getBottom());
    CHECK(tonic.getY() == profile.getY());
    CHECK(panel.resetButton().getY() > tonic.getBottom());
    CHECK(panel.cardBounds().contains(tonic.getBounds()));
    const std::vector<juce::Component*> order { &panel.mpeToggle(), &panel.zoneSelector(), &panel.channelSelector(),
                                                &mode, &profile, &tonic, &panel.resetButton(), &panel.doneButton() };
    CHECK(panel.controls() == order);
    actions.clear();
    CHECK(profile.keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    CHECK(tonic.keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    REQUIRE(actions.size() == 2);
    CHECK((actions[0].kind == Kind::MaqamProfile && actions[0].index == 0));
    CHECK((actions[1].kind == Kind::MaqamTonic && actions[1].index == 3));

    maqam.tuning = { TuningModeChoice::Maqam, 5, 2 };
    panel.setModel(maqam);
    CHECK(profile.selectedIndex() == 5);
    CHECK(profile.keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    REQUIRE(actions.size() == 3);
    CHECK((actions[2].kind == Kind::MaqamProfile && actions[2].index == 4));

    // Standard hides the Maqam selectors again and keeps the card of the first model.
    panel.setModel({});
    CHECK_FALSE(profile.isVisible());
    CHECK(panel.cardBounds() == standardCard);
}

TEST_CASE("Tuning mode returns the focus from a hidden Maqam selector")
{
    if (!solstice::test::desktopTestsEnabled())
        return;
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    MidiSettingsPanel panel;
    panel.setSize(1461, 972);
    MidiSettingsModel maqam;
    maqam.tuning.mode = TuningModeChoice::Maqam;
    panel.setModel(maqam);
    solstice::test::PointerHost host(panel, true);
    solstice::test::focus(panel.maqamTonicSelector());
    REQUIRE(panel.maqamTonicSelector().hasKeyboardFocus(true));

    panel.setModel({});
    CHECK_FALSE(panel.maqamTonicSelector().isVisible());
    CHECK(panel.tuningModeSelector().hasKeyboardFocus(true));
}

TEST_CASE("Audio and MIDI Settings disables Tuning mode while Studio Player plays")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    AudioMidiSettings panel;
    panel.setSize(1461, 972);
    std::vector<AudioMidiAction> actions;
    panel.setActionCallback([&actions](const AudioMidiAction& action) { actions.push_back(action); });

    AudioMidiModel model;
    model.inputs.push_back({ "seaboard", "Seaboard RISE 2", true, false });
    panel.setModel(model);
    auto& mode = panel.tuningModeSelector();
    CHECK(mode.model().value == 0.0);
    CHECK(mode.model().enabled);
    CHECK(mode.getY() >= panel.channelSelector().getBottom());
    CHECK(panel.inputCheckbox(0).getY() >= mode.getBottom());
    CHECK(panel.cardBounds().contains(panel.inputCheckbox(0).getBounds()));
    CHECK(mode.keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    REQUIRE(actions.size() == 1);
    CHECK((actions[0].kind == AudioMidiAction::Kind::TuningMode && actions[0].index == 1));

    // Maqam shows its selectors above the inputs, and the inputs move down inside the card.
    model.tuning.mode = TuningModeChoice::Maqam;
    panel.setModel(model);
    CHECK(panel.maqamProfileSelector().isVisible());
    CHECK(panel.inputCheckbox(0).getY() >= panel.maqamTonicSelector().getBottom());
    CHECK(panel.cardBounds().contains(panel.inputCheckbox(0).getBounds()));

    // The stored value still shows, but the selectors send nothing and the help names the reason.
    model.tuning = { TuningModeChoice::Maqam, 0, 0, false, "Tuning modes require the Solstice engine" };
    panel.setModel(model);
    actions.clear();
    CHECK(mode.model().value == 2.0);
    CHECK_FALSE(mode.model().enabled);
    CHECK_FALSE(panel.maqamTonicSelector().model().enabled);
    mode.keyPressed(juce::KeyPress(juce::KeyPress::upKey));
    panel.maqamTonicSelector().keyPressed(juce::KeyPress(juce::KeyPress::downKey));
    CHECK(actions.empty());
    REQUIRE(mode.model().help.has_value());
    REQUIRE(mode.model().help->notices.size() == 1);
    CHECK(mode.model().help->notices[0].reason == juce::String("Tuning modes require the Solstice engine"));
}

TEST_CASE("The Tuning button shows the mode and gives the full setting to the screen reader")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TuningModel tuning;
    auto model = tuningButtonModel(tuning);
    CHECK(model.text == "Standard");
    CHECK(model.setting == "Standard");

    tuning.mode = TuningModeChoice::QuarterToneKeys;
    CHECK(tuningButtonModel(tuning).text == "Quarter tones");
    CHECK(tuningButtonModel(tuning).setting == "Quarter-tone keys");

    tuning.mode = TuningModeChoice::Maqam;
    model = tuningButtonModel(tuning);
    CHECK(model.text == "Maqam");
    CHECK(model.setting == "Maqam, Rast (Upper Rast), C");
    CHECK(model.unavailableText.isEmpty());
    // Each profile of the existing selector names itself on the button, for example the later Suznak in B.
    CHECK(tuningButtonModel({ TuningModeChoice::Maqam, 3, 11 }).setting == "Maqam, Suznak, B");

    TuningButton button;
    button.setSize(100, button.preferredHeight());
    button.setModel(model);
    CHECK(button.button().getButtonText() == "Maqam");
    CHECK(button.button().getTitle() == "Tuning");
    CHECK(button.button().getDescription().contains("Maqam, Rast (Upper Rast), C"));
    CHECK(button.button().getDescription().contains("Opens tuning controls while the instrument stays playable."));

    // While Studio Player plays, the button stays enabled, shows Unavailable, and reads the reason first.
    tuning.available = false;
    tuning.unavailableText = "Tuning modes require the Solstice engine";
    model = tuningButtonModel(tuning);
    CHECK(model.text == "Unavailable");
    button.setModel(model);
    CHECK(button.button().isEnabled());
    const auto description = button.button().getDescription();
    CHECK(description.contains("Tuning modes require the Solstice engine"));
    CHECK_FALSE(description.contains("Rast"));
    CHECK(description.contains("Opens the tuning panel with the reason."));
    const auto* target = dynamic_cast<const HelpTarget*>(&button.button());
    REQUIRE(target != nullptr);
    const auto help = target->helpModel();
    REQUIRE(help.has_value());
    CHECK(tooltipText(*help).contains("Select the Solstice engine in the app menu."));

    button.setTuning({ TuningModeChoice::Maqam, 0, 0 });
    CHECK(button.button().getDescription().contains("Maqam, Rast (Upper Rast), C"));
    button.setModel(model);

    REQUIRE(button.button().onClick != nullptr);
    button.button().onClick();
    CHECK(button.panelOpen());
    CHECK(static_cast<juce::Component&>(button.button()).keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    CHECK_FALSE(button.panelOpen());
    CHECK(static_cast<juce::Component&>(button.button()).keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    CHECK(button.panelOpen());
    button.button().onClick();
    CHECK_FALSE(button.panelOpen());
}

TEST_CASE("Live tuning focuses the hosted engine reason and Escape returns to the button")
{
    if (!solstice::test::desktopTestsEnabled())
        return;
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Fixture fixture;
    auto& shell = fixture.shell;
    shell.setSize(1461, 972);
    solstice::test::PointerHost host(shell, true);
    TuningButton opener;
    shell.canvas().addAndMakeVisible(opener);
    opener.setBounds(216, 72, 100, opener.preferredHeight());
    opener.setTuning({ TuningModeChoice::Maqam, 0, 0, false, "Tuning modes require the Solstice engine" });
    solstice::test::focus(opener.button());
    REQUIRE(host.pressKey(juce::KeyPress(juce::KeyPress::spaceKey)));
    REQUIRE(opener.panel().hasKeyboardFocus(false));
    CHECK(opener.panel().getDescription() == "Tuning modes require the Solstice engine. Select the Solstice engine in the app menu.");
    CHECK_FALSE(opener.selector(AudioMidiAction::Kind::TuningMode).model().enabled);
    CHECK(shell.modal() == nullptr);
    REQUIRE(host.pressKey(juce::KeyPress(juce::KeyPress::escapeKey)));
    CHECK_FALSE(opener.panelOpen());
    CHECK(opener.button().hasKeyboardFocus(false));
}
