#include <doctest/doctest.h>

#include "components/ComboBox.h"
#include "components/Knob.h"
#include "panels/AppMenu.h"
#include "panels/LowerWorkspace.h"
#include "panels/SynthPage.h"
#include "shell/AppShell.h"

#include <cmath>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOGDI
#define NOGDI
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#else
namespace juce::detail
{
bool dispatchNextMessageOnSystemQueue (bool returnIfNoPendingMessages);
} // namespace juce::detail
#endif

namespace
{
using namespace solstice::ui;

constexpr double canvasWidth { tokens::canvas::width };
constexpr double canvasHeight { tokens::canvas::height };

// JUCE sends focus callbacks, menu results, and async calls as posted messages. The test runs no message loop, so it
// dispatches them here.
void dispatchPostedMessages()
{
#ifdef _WIN32
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != 0)
    {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
#elif defined(__APPLE__)
    while (CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.0, true) == kCFRunLoopRunHandledSource) {}
    CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.001, false);
#else
    while (juce::detail::dispatchNextMessageOnSystemQueue(true)) {}
#endif
}

juce::Point<int> clientSize(double scale)
{
    return { juce::roundToInt(canvasWidth * scale), juce::roundToInt(canvasHeight * scale) };
}

// The area of a component in shell coordinates, after the canvas transform.
juce::Rectangle<float> shellArea(AppShell& shell, juce::Component& component)
{
    return shell.getLocalArea(&component, component.getLocalBounds().toFloat());
}

juce::Point<float> shellCentre(AppShell& shell, juce::Component& component)
{
    return shellArea(shell, component).getCentre();
}

// Sends a left-button press, drags, and a release to the component under a shell point, at the matching local point.
// After the peer finds the component, a real mouse event takes the same path. The test does not use the peer: the
// peer drops each event at a point that another desktop window covers, so the result would depend on that window.
class Pointer
{
public:
    Pointer(AppShell& shell, juce::Point<float> position)
        : shell_(shell), target_(shell.getComponentAt(position)), downPosition_(position)
    {
        REQUIRE(target_ != nullptr);
        target_->mouseDown(event(position));
    }

    void drag(juce::Point<float> position) { target_->mouseDrag(event(position)); }
    void release(juce::Point<float> position) { target_->mouseUp(event(position)); }

private:
    juce::MouseEvent event(juce::Point<float> position) const
    {
        return { juce::Desktop::getInstance().getMainMouseSource(),
                 target_->getLocalPoint(&shell_, position),
                 juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
                 juce::MouseInputSource::defaultPressure,
                 juce::MouseInputSource::defaultOrientation,
                 juce::MouseInputSource::defaultRotation,
                 juce::MouseInputSource::defaultTiltX,
                 juce::MouseInputSource::defaultTiltY,
                 target_,
                 target_,
                 time_,
                 target_->getLocalPoint(&shell_, downPosition_),
                 time_,
                 1,
                 position != downPosition_ };
    }

    AppShell& shell_;
    juce::Component* target_;
    juce::Point<float> downPosition_;
    juce::Time time_ { juce::Time::getCurrentTime() };
};

void click(AppShell& shell, juce::Point<float> position)
{
    Pointer(shell, position).release(position);
}

// A page with a knob near the bottom-right corner and a selector near the bottom-left corner of the canvas, so menus
// and tooltips open near the canvas edges.
struct ControlPage final : public juce::Component
{
    ControlPage()
    {
        ControlModel model;
        model.id = "Filter 1 Cutoff";
        model.label = "Cutoff";
        knob.setModel(model);
        addAndMakeVisible(knob);

        model.id = "Filter 1 Type";
        model.label = "Type";
        model.maximum = 2.0;
        model.step = 1.0;
        selector.setOptions({ "A", "B", "C" });
        selector.setModel(model);
        addAndMakeVisible(selector);
    }

    void resized() override
    {
        knob.setBounds(getWidth() - 90, getHeight() - knob.preferredHeight() - 10, 80, knob.preferredHeight());
        selector.setBounds(20, getHeight() - selector.preferredHeight() - 10, 160, selector.preferredHeight());
    }

    Knob knob;
    ComboBox selector;
};

struct CanvasFixture
{
    explicit CanvasFixture(double scale)
    {
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setPage(&page, "SYNTH");
        const auto size = clientSize(scale);
        shell.setSize(size.x, size.y);
        // Hit tests and button presses need a visible shell.
        shell.setVisible(true);
    }

    ~CanvasFixture()
    {
        juce::PopupMenu::dismissAllActiveMenus();
        dispatchPostedMessages();
        if (shell.isOnDesktop())
            shell.removeFromDesktop();
    }

    AppShell shell;
    ControlPage page;
};

template <typename Inner>
Inner* findChild(juce::Component& component)
{
    for (auto* child : component.getChildren())
    {
        if (auto* match = dynamic_cast<Inner*>(child))
            return match;
        if (auto* match = findChild<Inner>(*child))
            return match;
    }
    return nullptr;
}

// JUCE names each menu window "menu".
juce::Component* findMenu(juce::Component& canvas)
{
    for (auto* child : canvas.getChildren())
        if (child->getName() == "menu" && child->isVisible())
            return child;
    return nullptr;
}

juce::Component* findMenuItem(juce::Component& menu, const juce::String& text)
{
    for (auto* child : menu.getChildren())
    {
        // The menu is not on the desktop, so the test makes the handler to read the item title.
        if (const auto handler = child->createAccessibilityHandler(); handler != nullptr && handler->getTitle() == text)
            return child;
        if (auto* match = findMenuItem(*child, text))
            return match;
    }
    return nullptr;
}

// Returns true if a menu or a tooltip is a desktop window. The editor rejects that state.
bool hasDesktopPopup()
{
    auto& desktop = juce::Desktop::getInstance();
    for (int index = 0; index < desktop.getNumComponents(); ++index)
    {
        auto* component = desktop.getComponent(index);
        if (component->getName() == "menu" || dynamic_cast<Tooltip*>(component) != nullptr)
            return true;
    }
    return false;
}

// Checks that an open menu is a canvas child at the canvas scale next to its opener and inside the canvas. Then it
// maps the centre of one item back through the transform and presses that item.
void checkCanvasMenu(AppShell& shell, juce::Component& opener, const juce::String& itemText)
{
    auto* menu = findMenu(shell.canvas());
    REQUIRE(menu != nullptr);
    CHECK(menu->getParentComponent() == &shell.canvas());
    CHECK_FALSE(menu->isOnDesktop());
    CHECK_FALSE(hasDesktopPopup());

    const auto scale = static_cast<float>(shell.canvasScale());
    const auto area = shellArea(shell, *menu);
    CHECK(area.getWidth() == doctest::Approx(menu->getWidth() * scale).epsilon(0.01));
    CHECK(area.getHeight() == doctest::Approx(menu->getHeight() * scale).epsilon(0.01));
    CHECK(shellArea(shell, shell.canvas()).expanded(1.0f).contains(area));

    // The menu touches the opener column and sits at its top or bottom edge.
    const auto openerArea = shellArea(shell, opener);
    CHECK(area.getHorizontalRange().intersects(openerArea.getHorizontalRange()));
    const auto gap = juce::jmin(std::abs(area.getY() - openerArea.getBottom()), std::abs(area.getBottom() - openerArea.getY()),
                                std::abs(area.getY() - openerArea.getY()));
    CHECK(gap <= 8.0f * scale);

    auto* item = findMenuItem(*menu, itemText);
    REQUIRE(item != nullptr);
    const auto centre = shellCentre(shell, *item);
    auto* hit = shell.getComponentAt(centre.roundToInt());
    REQUIRE(hit != nullptr);
    CHECK((hit == item || item->isParentOf(hit)));
    CHECK(item->getLocalPoint(&shell, centre).getDistanceFrom(item->getLocalBounds().getCentre().toFloat()) < 1.0f);

    // The handler destructor reads its item. The posted messages delete the menu and its items, so delete the handler
    // before they run.
    {
        const auto handler = item->createAccessibilityHandler();
        REQUIRE(handler != nullptr);
        CHECK(handler->getActions().invoke(juce::AccessibilityActionType::press));
    }
    dispatchPostedMessages();
    CHECK(findMenu(shell.canvas()) == nullptr);
}
} // namespace

TEST_CASE("The fixed canvas scales uniformly at both scales and centers a forced client ratio")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    CanvasFixture fixture(1.0);
    auto& shell = fixture.shell;

    CHECK(shell.canvasScale() == doctest::Approx(1.0));
    CHECK(shell.canvas().getBounds() == juce::Rectangle<int>(0, 0, 1461, 972));
    CHECK(shell.topBarHeight(1461) == tokens::editor::topBarHeight);
    CHECK(shell.pageBounds() == juce::Rectangle<int>(0, 30, 1461, 942));

    shell.setSize(1096, 729);
    CHECK(shell.canvasScale() == doctest::Approx(0.75));
    CHECK(shell.canvas().getBounds() == juce::Rectangle<int>(0, 0, 1461, 972));
    CHECK(shellArea(shell, shell.canvas()).getWidth() == doctest::Approx(1095.75));
    CHECK_FALSE(shell.canvasViewport().canScrollVertically());
    CHECK_FALSE(shell.canvasViewport().canScrollHorizontally());

    // A wider client keeps the height scale and centers the canvas. The window token fills the spare width.
    shell.setSize(1600, 729);
    CHECK(shell.canvasScale() == doctest::Approx(0.75));
    const auto area = shellArea(shell, shell.canvas());
    CHECK(area.getX() == doctest::Approx((1600 - 1096) / 2).epsilon(0.01));
    CHECK(area.getY() == doctest::Approx(0.0));
    CHECK_FALSE(shell.canvasViewport().canScrollHorizontally());

    // A taller client keeps the width scale.
    shell.setSize(1096, 900);
    CHECK(shell.canvasScale() == doctest::Approx(1096.0 / 1461.0));
    CHECK(shellArea(shell, shell.canvas()).getCentreY() == doctest::Approx(450.0f).epsilon(0.01));
}

TEST_CASE("The letterbox takes no editor events and a pointer maps through the transform")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    CanvasFixture fixture(0.75);
    auto& shell = fixture.shell;
    shell.setDocument({ "Edited preset", true, true });
    std::vector<DocumentCommand> commands;
    shell.setDocumentCallback([&commands](DocumentCommand command) { commands.push_back(command); });
    shell.setSize(1600, 729);

    // The spare space at each side is the shell itself. No editor component gets the click.
    for (const auto x : { 10.0f, 1590.0f })
    {
        CHECK(shell.getComponentAt(juce::Point<int>(static_cast<int>(x), 300)) == &shell);
        click(shell, { x, 15.0f });
    }
    CHECK(commands.empty());

    // A click on SAVE AS at the scaled position reaches SAVE AS. Its local point is the canvas point.
    auto& saveAs = shell.saveAsButton();
    const auto centre = shellCentre(shell, saveAs);
    auto* hit = shell.getComponentAt(centre.roundToInt());
    CHECK((hit == &saveAs || saveAs.isParentOf(hit)));
    CHECK(saveAs.getLocalPoint(&shell, centre).getDistanceFrom(saveAs.getLocalBounds().getCentre().toFloat()) < 1.0f);
    click(shell, centre);
    CHECK(commands == std::vector { DocumentCommand::SaveAs });
}

TEST_CASE("A 110 canvas px knob drag covers the full range at both scales")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;

    for (const auto scale : { 1.0, 0.75 })
    {
        CAPTURE(scale);
        CanvasFixture fixture(scale);
        auto& shell = fixture.shell;
        std::vector<ControlEvent> events;
        fixture.page.knob.setEventCallback([&events](const ControlEvent& event) { events.push_back(event); });

        // The drag starts at the knob centre and moves up 110 canvas px, which is 110 x scale client px.
        const auto start = shellCentre(shell, fixture.page.knob);
        const auto travel = static_cast<float>(tokens::size::knobDragTravel * scale);
        Pointer pointer(shell, start);
        pointer.drag(start.translated(0.0f, -travel / 2.0f));
        REQUIRE_FALSE(events.empty());
        CHECK(events.back().gesture == ControlGesture::Preview);
        CHECK(events.back().value == doctest::Approx(0.5).epsilon(0.02));
        pointer.drag(start.translated(0.0f, -travel));
        pointer.release(start.translated(0.0f, -travel));

        REQUIRE_FALSE(events.empty());
        CHECK(events.back().gesture == ControlGesture::Commit);
        CHECK(events.back().value == doctest::Approx(1.0));
    }
}

TEST_CASE("A 1366 x 768 display at 100% scale shows the whole canvas at the fit scale")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    AppShell shell;
    SynthPage synth;
    LowerWorkspace workspace;
    shell.setFixedCanvas(true);
    shell.setNavigationVisible(true);
    shell.setPage(&synth, "SYNTH", &workspace);

    // MainWindowSetup gives a 1025 x 682 client and a minimum scale of 682 / 972 on this display.
    shell.setMinimumCanvasScale(682.0 / 972.0);
    shell.setSize(1025, 682);
    CHECK(shell.canvasScale() == doctest::Approx(0.7016).epsilon(0.001));
    CHECK_FALSE(shell.canvasViewport().canScrollVertically());
    CHECK_FALSE(shell.canvasViewport().canScrollHorizontally());
    CHECK(shellArea(shell, shell.canvas()).getBottom() <= 682.5f);

    shell.setPage(nullptr, {});
}

TEST_CASE("A 1366 x 768 display at 125% scale scrolls the canvas and Tab scrolls the focused control into view")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    AppShell shell;
    SynthPage synth;
    LowerWorkspace workspace;
    shell.setFixedCanvas(true);
    shell.setNavigationVisible(true);
    shell.setPage(&synth, "SYNTH", &workspace);

    // MainWindowSetup fills the 1078 x 529 free area at the 68% floor on this display.
    shell.setMinimumCanvasScale(0.5);
    shell.setSize(1078, 529);
    CHECK(shell.canvasScale() == doctest::Approx(0.68));

    auto& viewport = shell.canvasViewport();
    CHECK(viewport.canScrollVertically());
    CHECK_FALSE(viewport.canScrollHorizontally());
    const auto range = viewport.getViewedComponent()->getHeight() - viewport.getMaximumVisibleHeight();
    CHECK(range == 132);
    CHECK(viewport.getViewedComponent()->getWidth() == 994);

    REQUIRE(viewport.getViewPositionY() == 0);

    // The keytracking piano is at the bottom of the canvas. Tab to it scrolls the canvas to show it.
    auto& piano = workspace.piano();
    auto* before = shell.createKeyboardFocusTraverser()->getPreviousComponent(&piano);
    REQUIRE(before != nullptr);
    CHECK(shell.createKeyboardFocusTraverser()->getNextComponent(before) == &piano);
    shell.setFocusedControl(&piano);

    // The canvas scrolls so that the piano at the bottom of the canvas is in the client.
    CHECK(viewport.getViewPositionY() > 0);
    const auto visible = shell.getLocalArea(&viewport, viewport.getLocalBounds()).toFloat();
    auto& panel = workspace.panel(WorkspacePanel::Keytracking);
    const auto shown = shellArea(shell, piano).getIntersection(shellArea(shell, panel));
    CHECK_FALSE(shown.isEmpty());
    CHECK(visible.expanded(0.5f).contains(shown));

    shell.setPage(nullptr, {});
}

TEST_CASE("The minimum canvas scale stays between 68% and 75%")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    AppShell shell;
    shell.setFixedCanvas(true);

    // A large display asks for more, but the minimum stays 75%. A 75% client then shows the whole canvas.
    shell.setMinimumCanvasScale(0.9);
    shell.setSize(1096, 729);
    CHECK(shell.canvasScale() == doctest::Approx(0.75));
    CHECK_FALSE(shell.canvasViewport().canScrollVertically());

    // A smaller client than the minimum keeps the minimum and scrolls.
    shell.setSize(1000, 600);
    CHECK(shell.canvasScale() == doctest::Approx(0.75));
    CHECK(shell.canvasViewport().canScrollVertically());
    CHECK(shell.canvasViewport().canScrollHorizontally());
}

TEST_CASE("Menus and tooltips at 75% are canvas children next to their openers")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    CanvasFixture fixture(0.75);
    auto& shell = fixture.shell;
    REQUIRE(shell.canvasScale() == doctest::Approx(0.75));

    SUBCASE("the app menu")
    {
        // The app opens its menu panel on the canvas from the Menu command.
        AppMenu menu;
        std::vector<AppMenuCommand> commands;
        menu.setCommandCallback([&commands, &shell](AppMenuCommand command)
        {
            commands.push_back(command);
            shell.closeModal();
        });
        shell.setCommandCallback([&menu, &shell](TopBarCommand command)
        {
            if (command == TopBarCommand::Menu)
                shell.showModal(&menu, &shell.menuButton());
        });
        shell.menuButton().press();
        REQUIRE(shell.modal() == &menu);
        CHECK(menu.getParentComponent() == &shell.canvas());
        CHECK_FALSE(menu.isOnDesktop());
        CHECK_FALSE(hasDesktopPopup());

        // The card draws at 75% under the menu button, inside the canvas.
        const auto card = shell.getLocalArea(&menu, menu.cardBounds().toFloat());
        CHECK(card.getWidth() == doctest::Approx(tokens::canvas::appMenu.width * 0.75f).epsilon(0.01));
        CHECK(shellArea(shell, shell.canvas()).contains(card));
        const auto opener = shellArea(shell, shell.menuButton());
        CHECK(card.getY() >= opener.getBottom() - 1.0f);
        CHECK(card.getY() - opener.getBottom() <= 8.0f);

        // A click maps back through the transform to the Open row.
        auto& open = menu.row(AppMenuCommand::Open);
        const auto centre = shellCentre(shell, open);
        auto* hit = shell.getComponentAt(centre.roundToInt());
        CHECK(hit == &open);
        CHECK(open.getLocalPoint(&shell, centre).getDistanceFrom(open.getLocalBounds().getCentre().toFloat()) < 1.0f);
        open.triggerClick();
        dispatchPostedMessages();
        CHECK(commands == std::vector { AppMenuCommand::Open });
        CHECK(shell.modal() == nullptr);
    }

    SUBCASE("a ComboBox menu")
    {
        std::vector<ControlEvent> events;
        fixture.page.selector.setEventCallback([&events](const ControlEvent& event) { events.push_back(event); });
        auto* box = findChild<juce::ComboBox>(fixture.page.selector);
        REQUIRE(box != nullptr);
        box->showPopup();
        checkCanvasMenu(shell, *box, "B");
        REQUIRE(events.size() == 1);
        CHECK(events.front().gesture == ControlGesture::Commit);
        CHECK(events.front().value == doctest::Approx(1.0));
    }

    SUBCASE("a knob context menu")
    {
        auto& knob = fixture.page.knob;
        // The shell has no peer, but JUCE still clips popup targets to the primary work area, which can be 1024 px wide.
        const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
        REQUIRE(display != nullptr);
        const auto area = display->userArea.withWidth(juce::jmin(display->userArea.getWidth(), 1024));
        const auto right = fixture.page.getLocalArea(nullptr, area).getRight();
        knob.setTopLeftPosition(juce::jmin(knob.getX(), right - knob.getWidth() - tokens::space::md), knob.getY());
        REQUIRE(area.contains(knob.getScreenBounds()));
        auto chosen = 0;
        juce::PopupMenu menu;
        menu.addItem("First", [&chosen] { chosen = 1; });
        menu.addItem("Second", [&chosen] { chosen = 2; });
        menu.showMenuAsync(popupMenuOptions(knob));
        checkCanvasMenu(shell, knob, "Second");
        CHECK(chosen == 2);
    }

    SUBCASE("a tooltip")
    {
        // The shell owns the one tooltip. The knob has no help model, so the bubble shows its getTooltip text.
        auto& knob = fixture.page.knob;
        auto& tooltip = shell.tooltip();
        REQUIRE(knob.getTooltip().isNotEmpty());
        shell.setPointerTarget(&knob);
        CHECK(shell.isTooltipPending());
        CHECK_FALSE(tooltip.isVisible());
        REQUIRE(shell.showPendingTooltip());

        CHECK(tooltip.getParentComponent() == &shell.canvas());
        CHECK(tooltip.isVisible());
        CHECK(tooltip.text() == knob.getTooltip());
        CHECK_FALSE(tooltip.isOnDesktop());
        CHECK_FALSE(hasDesktopPopup());
        const auto area = shellArea(shell, tooltip);
        CHECK(area.getWidth() == doctest::Approx(tooltip.getWidth() * 0.75f).epsilon(0.01));
        CHECK(shellArea(shell, shell.canvas()).contains(area));
        // The bubble sits one xs gap from the knob and does not cover it.
        const auto target = shellArea(shell, knob);
        CHECK_FALSE(area.intersects(target));
        CHECK(area.expanded((tokens::space::xs + 2) * 0.75f).intersects(target));
    }
}
