#include <doctest/doctest.h>

#include "components/ActionButton.h"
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

    // Left from the first tab wraps to the last tab.
    shell.setSelectedTab(EditorTab::Synth);
    CHECK(shell.tabButton(EditorTab::Synth).keyPressed(juce::KeyPress(juce::KeyPress::leftKey)));
    CHECK(fixture.selected.back() == EditorTab::Install);
    CHECK(shell.selectedTab() == EditorTab::Install);
}

TEST_CASE("Tab moves from the selected tab into the page and skips the other tabs")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Fixture fixture;
    auto& shell = fixture.shell;
    shell.setSelectedTab(EditorTab::Effects);

    const auto traverser = shell.createKeyboardFocusTraverser();
    const auto all = traverser->getAllComponents(&shell);
    CHECK(std::count(all.begin(), all.end(), &shell.tabButton(EditorTab::Effects)) == 1);
    CHECK(std::count(all.begin(), all.end(), &shell.tabButton(EditorTab::Synth)) == 0);

    CHECK(traverser->getNextComponent(&shell.tabButton(EditorTab::Effects)) == &fixture.page.first);
    CHECK(traverser->getNextComponent(&fixture.page.first) == &fixture.page.second);
    CHECK(traverser->getPreviousComponent(&fixture.page.first) == &shell.tabButton(EditorTab::Effects));
    // A tab that is not selected moves from the place of the selected tab.
    CHECK(traverser->getNextComponent(&shell.tabButton(EditorTab::Synth)) == &fixture.page.first);
    // The GLOBAL button follows the page, then SAVE AS, NEW, and the menu. Tab then wraps to the selected tab.
    CHECK(traverser->getNextComponent(&fixture.page.second) == &shell.globalButton());
    CHECK(traverser->getNextComponent(&shell.globalButton()) == &shell.saveAsButton());
    CHECK(traverser->getNextComponent(&shell.saveAsButton()) == &shell.newButton());
    CHECK(traverser->getNextComponent(&shell.newButton()) == &shell.menuButton());
    CHECK(traverser->getNextComponent(&shell.menuButton()) == &shell.tabButton(EditorTab::Effects));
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

    const auto all = shell.createKeyboardFocusTraverser()->getAllComponents(&shell);
    CHECK(all == std::vector<juce::Component*> { &fixture.page.first, &fixture.page.second });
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
    CHECK(shell.hostBadge().getTooltip() == "Equator2 is loaded.");

    shell.setHostStatus({ HostState::Error, "VST3 Error", "The VST3 bundle is not patched." });
    CHECK(shell.hostBadge().text() == "VST3 Error");
    CHECK(shell.hostBadge().tone() == StatusTone::Error);
    CHECK(shell.hostBadge().getTooltip() == "The VST3 bundle is not patched.");

    shell.setHostStatus({ HostState::Loading, "VST3 Loading", {} });
    CHECK(shell.hostBadge().tone() == StatusTone::Caption);
    CHECK(shell.hostBadge().getTooltip().isEmpty());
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

    // Select VST3 follows the file buttons in the Tab order. Only the selected tab stays in the Tab order.
    const auto traverser = shell.createKeyboardFocusTraverser();
    CHECK(traverser->getNextComponent(&shell.newButton()) == &button);
    CHECK(traverser->getNextComponent(&button) == &shell.menuButton());
    const auto all = traverser->getAllComponents(&shell);
    CHECK(std::count(all.begin(), all.end(), &shell.tabButton(EditorTab::Routing)) == 0);

    shell.setHostStatus({ HostState::Loading, "VST3 Loading", {} });
    CHECK_FALSE(button.isVisible());
    CHECK(requests == 2);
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
                                                  &shell.menuButton() };
            if (state == HostState::Error)
                items.push_back(&shell.selectPluginButton());

            const auto topBar = shell.getLocalBounds().removeFromTop(shell.topBarHeight(width));
            CHECK(shell.pageBounds().getY() == topBar.getBottom());
            for (std::size_t i = 0; i < items.size(); ++i)
            {
                CAPTURE(i);
                CHECK(items[i]->isVisible());
                CHECK(items[i]->getWidth() > 0);
                CHECK(topBar.contains(items[i]->getBounds()));
                for (auto j = i + 1; j < items.size(); ++j)
                    CHECK_FALSE(items[i]->getBounds().intersects(items[j]->getBounds()));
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
    CHECK(shell.saveButton().getY() >= tokens::size::topBarHeight);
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
    const auto tabs = shell.tabButton(EditorTab::Synth).getParentComponent()->getBounds();
    const auto saveAs = shell.saveAsButton().getBounds();
    shell.setUnsaved(true);
    CHECK(shell.saveButton().isVisible());
    CHECK(shell.tabButton(EditorTab::Synth).getParentComponent()->getBounds() == tabs);
    CHECK(shell.saveAsButton().getBounds() == saveAs);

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
    CHECK(shell.presetName().getTitle() == "Glass Pad");

    shell.setUnsaved(true);
    CHECK(shell.presetNameText() == "Glass Pad *");
    CHECK(shell.presetName().getTitle() == "Glass Pad *");

    shell.setUnsaved(false);
    CHECK(shell.presetNameText() == "Glass Pad");
}

TEST_CASE("The file buttons and the Open menu command send one typed action for each press")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Fixture fixture;
    auto& shell = fixture.shell;
    shell.setDocument({ "Glass Pad", true, true });

    std::vector<DocumentCommand> commands;
    shell.setDocumentCallback([&commands](DocumentCommand command) { commands.push_back(command); });

    CHECK(shell.newButton().getButtonText() == "NEW");
    CHECK(shell.saveButton().getButtonText() == "SAVE");
    CHECK(shell.saveAsButton().getButtonText() == "SAVE AS");
    click(shell.newButton());
    click(shell.saveButton());
    click(shell.saveAsButton());

    auto items = 0;
    const auto menu = shell.menu();
    for (juce::PopupMenu::MenuItemIterator iterator(menu); iterator.next();)
    {
        auto& item = iterator.getItem();
        CHECK(item.text == "Open");
        REQUIRE(item.action != nullptr);
        item.action();
        ++items;
    }

    CHECK(items == 1);
    CHECK(commands == std::vector { DocumentCommand::New, DocumentCommand::Save, DocumentCommand::SaveAs, DocumentCommand::Open });
}