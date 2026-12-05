#include <doctest/doctest.h>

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
    // The GLOBAL button follows the page, then Tab wraps to the selected tab.
    CHECK(traverser->getNextComponent(&fixture.page.second) == &shell.globalButton());
    CHECK(traverser->getNextComponent(&shell.globalButton()) == &shell.tabButton(EditorTab::Effects));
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
    CHECK(modal.getParentComponent() == &shell);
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
