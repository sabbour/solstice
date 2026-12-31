#include <doctest/doctest.h>

#include "GeneratedLayoutContract.h"
#include "components/ComboBox.h"
#include "components/HelpModel.h"
#include "components/IconButton.h"
#include "components/Knob.h"
#include "components/SelectorMenu.h"
#include "components/Toggle.h"
#include "panels/ControlFactory.h"
#include "panels/EffectsPage.h"
#include "panels/GlobalPanel.h"
#include "schema/ControlCatalog.h"
#include "shell/AppShell.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

namespace
{
using namespace solstice;
using namespace solstice::layout_contract;

struct Entry
{
    std::string region;
    std::string side;
    std::string occurrence;
    std::string label;
    std::string type;
};

std::string text(const juce::String& value)
{
    return value.toStdString();
}

std::string typeOf(const juce::Component& component)
{
    const auto property = component.getProperties()["solstice.control"].toString();
    if (property.isNotEmpty())
        return text(property);
    if (dynamic_cast<const ui::Knob*>(&component) != nullptr)
        return "Knob";
    if (dynamic_cast<const ui::IconButton*>(&component) != nullptr)
        return "Icon button";
    if (dynamic_cast<const ui::ComboBox*>(&component) != nullptr)
        return "Selector";
    if (dynamic_cast<const ui::Toggle*>(&component) != nullptr)
        return "Toggle";
    return {};
}

std::string labelOf(const juce::Component& component)
{
    if (auto* knob = dynamic_cast<const ui::Knob*>(&component))
        return text(knob->model().label);
    if (auto* icon = dynamic_cast<const ui::IconButton*>(&component))
        return text(icon->model().label);
    if (auto* box = dynamic_cast<const ui::ComboBox*>(&component))
        return text(box->model().label);
    if (auto* toggle = dynamic_cast<const ui::Toggle*>(&component))
        return text(toggle->model().label);
    if (auto* button = dynamic_cast<const juce::Button*>(&component))
        return text(button->getButtonText());
    return text(component.getTitle());
}

// Reads the visible controls in tree order. Each region component names the region of the controls under it.
void collect(const juce::Component& component, Entry region, std::vector<Entry>& result)
{
    if (!component.isVisible())
        return;

    const auto& properties = component.getProperties();
    if (properties.contains("solstice.region"))
    {
        region.region = text(properties["solstice.region"].toString());
        region.side = text(properties["solstice.side"].toString());
        region.occurrence = text(properties["solstice.occurrence"].toString());
    }

    if (const auto type = typeOf(component); !type.empty())
    {
        result.push_back({ region.region, region.side, region.occurrence, labelOf(component), type });
        return;
    }

    for (const auto* child : component.getChildren())
        collect(*child, region, result);
}

// Compares the live controls of the card with the generated Global contract rows of a state, in contract order.
void checkContract(ui::GlobalPanel& panel, std::string_view state)
{
    std::vector<Entry> actual;
    collect(panel, {}, actual);

    std::vector<Entry> expected;
    for (const auto& control : controls)
        if (control.page == "Global" && (control.state == "All" || control.state == state))
            expected.push_back({ std::string(control.region), std::string(control.side), std::string(control.occurrence),
                                 std::string(control.label), std::string(control.type) });

    REQUIRE(!expected.empty());
    REQUIRE(actual.size() == expected.size());
    for (std::size_t index = 0; index < expected.size(); ++index)
    {
        CAPTURE(index);
        CHECK(actual[index].region == expected[index].region);
        CHECK(actual[index].side == expected[index].side);
        CHECK(actual[index].occurrence == expected[index].occurrence);
        CHECK(actual[index].label == expected[index].label);
        CHECK(actual[index].type == expected[index].type);
    }
}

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

juce::Rectangle<int> expectedBounds(const Rectangle& rectangle)
{
    return { rectangle.x, rectangle.y, rectangle.width, rectangle.height };
}

// Checks the live bounds of a component, read through the canvas transform, against canvas px.
void checkBounds(ui::AppShell& shell, const juce::Component& component, juce::Rectangle<int> canvas)
{
    auto* holder = shell.canvas().getParentComponent();
    REQUIRE(holder != nullptr);
    REQUIRE(shell.canvas().isParentOf(&component));
    const auto scale = static_cast<float>(shell.canvasScale());
    const auto area = holder->getLocalArea(&component, component.getLocalBounds().toFloat());
    CAPTURE(text(component.getComponentID() + " " + component.getTitle()));
    CAPTURE(text(canvas.toString()));
    CAPTURE(text(area.toString()));
    constexpr float tolerance { 2.0f };
    CHECK(std::abs(area.getX() - static_cast<float>(canvas.getX()) * scale) <= tolerance);
    CHECK(std::abs(area.getY() - static_cast<float>(canvas.getY()) * scale) <= tolerance);
    CHECK(std::abs(area.getRight() - static_cast<float>(canvas.getRight()) * scale) <= tolerance);
    CHECK(std::abs(area.getBottom() - static_cast<float>(canvas.getBottom()) * scale) <= tolerance);
}

// A knob has its text line under the measured dial, so the check uses the knob height.
void checkKnob(ui::AppShell& shell, const juce::Component& knob, juce::Rectangle<int> dial)
{
    checkBounds(shell, knob, dial.withHeight(knob.getHeight()));
    CHECK(knob.getHeight() >= dial.getHeight());
}

juce::Component* findId(juce::Component& node, const juce::String& id)
{
    if (node.getComponentID() == id)
        return &node;
    for (auto* child : node.getChildren())
        if (auto* found = findId(*child, id))
            return found;
    return nullptr;
}

template <typename Type = juce::Component>
Type& byId(juce::Component& root, const juce::String& id)
{
    auto* found = dynamic_cast<Type*>(findId(root, id));
    REQUIRE_MESSAGE(found != nullptr, "no component of the type with ID " << text(id));
    return *found;
}

juce::Component& region(juce::Component& root, const juce::String& name, const juce::String& side)
{
    std::vector<juce::Component*> stack { &root };
    while (!stack.empty())
    {
        auto* node = stack.back();
        stack.pop_back();
        const auto& properties = node->getProperties();
        if (properties["solstice.region"].toString() == name && properties["solstice.side"].toString() == side)
            return *node;
        for (auto* child : node->getChildren())
            stack.push_back(child);
    }
    FAIL("no region " << text(name) << " " << text(side));
    return root;
}

juce::MouseEvent mouseEvent(juce::Component& component, juce::Point<float> position,
                            std::optional<juce::Point<float>> down = std::nullopt)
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
             down.value_or(position),
             now,
             1,
             false };
}

ui::GlobalPanelModel monoModel()
{
    return { { { "Voice Mode", 1.0 } }, true };
}

// The visible controls of the panel in tree order: the same walk as the layout contract.
void visibleControls(juce::Component& component, std::vector<juce::Component*>& result)
{
    if (!component.isVisible())
        return;
    if (!typeOf(component).empty())
    {
        result.push_back(&component);
        return;
    }
    for (auto* child : component.getChildren())
        visibleControls(*child, result);
}

void allComponents(juce::Component& component, std::vector<juce::Component*>& result)
{
    result.push_back(&component);
    for (auto* child : component.getChildren())
        allComponents(*child, result);
}

// The help that AppShell shows for a component: the help of the nearest help target at or above it.
std::optional<ui::HelpModel> helpAt(juce::Component& component)
{
    for (auto* item = &component; item != nullptr; item = item->getParentComponent())
        if (const auto* target = dynamic_cast<const ui::HelpTarget*>(item))
            return target->helpModel();
    return std::nullopt;
}

// The catalog ID of a GLOBAL control. A schema control uses its schema ID.
juce::String helpId(const juce::Component& component)
{
    const auto id = component.getComponentID();
    if (id.startsWith("global.clock"))
        return "global.clock";
    if (id.startsWith("global.tempo"))
        return "global.tempo";
    if (id.startsWith("global.octave"))
        return "Octave Shift";
    return id;
}

// A control resolves to the catalog entry of its ID, not to the GLOBAL dialog topic.
void checkCatalogHelp(const ui::HelpModel& help, const juce::String& id)
{
    CAPTURE(text(id));
    CHECK(help.id == id);
    const auto* topic = ui::findHelp(id.toStdString());
    REQUIRE(topic != nullptr);
    CHECK(help.title == juce::String::fromUTF8(topic->title.data(), static_cast<int>(topic->title.size())));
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

// Sends a key through the Component interface, because juce::Button keeps keyPressed protected.
bool press(juce::Component& component, int key)
{
    return component.keyPressed(juce::KeyPress(key));
}

bool pressable(juce::Component& component)
{
    const auto handler = component.createAccessibilityHandler();
    return handler != nullptr && handler->getActions().contains(juce::AccessibilityActionType::press);
}

// Locks each catalog field, as a factory original does. The owner notice gives the reason.
ui::GlobalPanelModel lockedModel(ui::GlobalPanelModel model)
{
    for (const auto& spec : ui::controlCatalog())
    {
        auto field = ui::fieldValue(model.values, spec);
        field.presetLocked = true;
        field.notices.push_back({ ui::HelpNoticeKind::PlayOnly, "The preset is play-only.", "Save a copy to edit it." });
        model.values[juce::String(std::string(spec.schemaId))] = std::move(field);
    }
    return model;
}

// Opens the panel the same way as the app: the GLOBAL button shows it, and a close request closes it.
struct Fixture
{
    explicit Fixture(double scale)
    {
        shell.setGlobalCallback([this] { shell.showModal(&global, &shell.globalButton()); });
        global.setCloseCallback([this] { shell.closeModal(); });
        global.setControlCallback([this](const ui::ControlEvent& event) { events.push_back(event); });
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setPage(&effects, "EFFECTS");
        shell.setSize(juce::roundToInt(1461 * scale), juce::roundToInt(972 * scale));
        shell.globalButton().onClick();
        REQUIRE(shell.modal() == &global);
    }

    ~Fixture()
    {
        shell.closeModal();
        shell.setPage(nullptr, {});
    }

    ui::AppShell shell;
    ui::EffectsPage effects;
    ui::GlobalPanel global;
    std::vector<ui::ControlEvent> events;
};
} // namespace

TEST_CASE("GLOBAL shows the card rows at the measured bounds at both scales")
{
    juce::ScopedJuceInitialiser_GUI initialiser;

    for (const auto scale : { 1.0, 0.75 })
    {
        CAPTURE(scale);
        Fixture fixture(scale);
        auto& shell = fixture.shell;
        auto& global = fixture.global;

        const std::string_view poly { "GLOBAL Poly" };
        checkBounds(shell, global.card(), expectedBounds(measured(poly, "Visible card and title strip", "1")));
        checkBounds(shell, region(global, "Title", "Right"), expectedBounds(measured(poly, "Visible card and title strip", "2")));
        checkBounds(shell, global.closeButton(), expectedBounds(measured(poly, "Close icon", "1")));
        checkBounds(shell, *region(global, "Tempo", "Right").getChildComponent(0),
                    expectedBounds(measured(poly, "Tempo field and arrows", "1")));
        checkBounds(shell, byId(global, "global.tempo.previous"), expectedBounds(measured(poly, "Tempo field and arrows", "2")));
        checkBounds(shell, byId(global, "global.tempo.next"), expectedBounds(measured(poly, "Tempo field and arrows", "3")));
        checkBounds(shell, byId(global, "global.tap"), expectedBounds(measured(poly, "Tempo field and arrows", "4")));
        checkBounds(shell, *region(global, "Octave switch", "Left").getChildComponent(0),
                    expectedBounds(measured(poly, "Octave stepper", "1")));
        checkBounds(shell, byId(global, "global.octave.previous"), expectedBounds(measured(poly, "Octave stepper", "2")));
        checkBounds(shell, byId(global, "global.octave.next"), expectedBounds(measured(poly, "Octave stepper", "3")));
        checkKnob(shell, byId(global, "Fine Tune"), expectedBounds(measured(poly, "Octave stepper", "4")));
        checkKnob(shell, byId(global, "Transpose"), expectedBounds(measured(poly, "Octave stepper", "5")));
        checkKnob(shell, byId(global, "Preset Level"), expectedBounds(measured(poly, "Octave stepper", "6")));
        checkBounds(shell, region(global, "Modes", "Full"), expectedBounds(measured(poly, "Mode row and portamento row", "1")));
        const std::array<const char*, 4> selectors { "Voice Mode", "Effect Modulation Mode",
                                                     "Slide Absolute To Relative Mode Enabled", "Voice Count" };
        for (std::size_t index = 0; index < selectors.size(); ++index)
        {
            CAPTURE(selectors[index]);
            checkBounds(shell, *byId(global, selectors[index]).getParentComponent(),
                        expectedBounds(measured(poly, "Voice mode, effects mode", std::to_string(index + 1))));
        }
        // The clock and tempo row and the octave row hold their groups, so each group is in its measured row.
        const auto card = global.card().getBounds();
        for (const auto& [name, side, row] : { std::tuple { "Clock", "Left", "Clock and tempo row" },
                                               std::tuple { "Tempo", "Right", "Clock and tempo row" },
                                               std::tuple { "Octave switch", "Left", "Octave and preset adjustments row" },
                                               std::tuple { "Preset adjustments", "Right",
                                                            "Octave and preset adjustments row" } })
        {
            CAPTURE(name);
            const auto bounds = region(global, name, side).getBounds() + card.getPosition();
            CHECK(expectedBounds(measured(poly, row, "1")).contains(bounds));
        }

        global.setModel(monoModel());
        const std::string_view mono { "GLOBAL mono" };
        checkBounds(shell, *region(global, "Portamento", "Left").getParentComponent(),
                    expectedBounds(measured(mono, "Portamento row and groups", "1")));
        checkBounds(shell, region(global, "Portamento", "Left"), expectedBounds(measured(mono, "Portamento row and groups", "2")));
        checkBounds(shell, region(global, "Portamento", "Right"), expectedBounds(measured(mono, "Portamento row and groups", "3")));
        checkKnob(shell, byId(global, "Portamento Duration"), expectedBounds(measured(mono, "Portamento time knob", "1")));
        checkBounds(shell, *byId(global, "Portamento Sync").getParentComponent(),
                    expectedBounds(measured(mono, "Portamento time knob", "2")));
        CHECK_FALSE(byId(global, "Voice Count").getParentComponent()->isVisible());
    }
}

TEST_CASE("GLOBAL controls match the layout contract in Poly and mono at both scales")
{
    juce::ScopedJuceInitialiser_GUI initialiser;

    for (const auto scale : { 1.0, 0.75 })
    {
        CAPTURE(scale);
        Fixture fixture(scale);
        checkContract(fixture.global, "Poly");
        fixture.global.setModel(monoModel());
        checkContract(fixture.global, "Mono");
    }
}

TEST_CASE("GLOBAL Poly voice count lists all choices and hides in both mono modes")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto scale : { 1.0, 0.75 })
    {
        Fixture fixture(scale);
        auto& count = byId<ui::ComboBox>(fixture.global, "Voice Count");
        count.showMenu();
        auto* menu = count.openMenu();
        REQUIRE(menu != nullptr);
        REQUIRE(menu->choiceCount() == 15);
        for (int i = 0; i < 15; ++i)
        {
            CHECK(menu->choice(i).getTitle() == juce::String(i + 2) + " Voices");
            CHECK(menu->choice(i).getToggleState() == (i == 14));
        }
        CHECK(menu->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
        CHECK(count.keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
        REQUIRE(fixture.events.size() == 1);
        CHECK(fixture.events.front().id == "Voice Count");
        CHECK(fixture.events.front().gesture == ui::ControlGesture::Commit);
        CHECK(fixture.events.front().value == 15.0);
        for (const auto mode : { 1.0, 2.0 })
        {
            fixture.global.setModel({ { { "Voice Mode", mode }, { "Voice Count", 8.0 } }, true });
            CHECK_FALSE(count.getParentComponent()->isVisible());
            CHECK_FALSE(count.model().enabled);
        }
    }
}

TEST_CASE("GLOBAL voice mode, octave, and portamento send their schema events")
{
    juce::ScopedJuceInitialiser_GUI initialiser;

    for (const auto scale : { 1.0, 0.75 })
    {
        CAPTURE(scale);
        Fixture fixture(scale);
        auto& global = fixture.global;
        auto& events = fixture.events;

        // In Poly, the voice count shows the stored count and the portamento controls are dimmed.
        auto& voice = byId<ui::ComboBox>(global, "Voice Mode");
        auto& count = byId<ui::ComboBox>(global, "Voice Count");
        CHECK(voice.model().valueText == "Poly");
        CHECK(count.getParentComponent()->isVisible());
        CHECK(count.model().valueText == "16 Voices");
        CHECK_FALSE(byId<ui::Knob>(global, "Portamento Duration").model().enabled);
        CHECK_FALSE(byId<ui::Toggle>(global, "Portamento Sync").model().enabled);

        // The voice menu lists the three modes and marks Poly. Escape closes only the menu.
        voice.showMenu();
        auto* menu = voice.openMenu();
        REQUIRE(menu != nullptr);
        REQUIRE(menu->choiceCount() == 3);
        CHECK(menu->choice(0).getTitle() == "Poly");
        CHECK(menu->choice(0).getToggleState());
        CHECK(menu->choice(1).getTitle() == "Mono Retrigger");
        CHECK_FALSE(menu->choice(1).getToggleState());
        CHECK(menu->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
        CHECK(voice.openMenu() == nullptr);
        CHECK(fixture.shell.modal() == &global);

        // Down on Poly selects Mono Retrigger.
        CHECK(voice.keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
        REQUIRE(events.size() == 1);
        CHECK(events.back().id == "Voice Mode");
        CHECK(events.back().gesture == ui::ControlGesture::Commit);
        CHECK(events.back().value == doctest::Approx(1.0));

        // The octave arrows step Octave Shift by one, and stop at the ends of the range.
        auto& previous = byId<juce::Button>(global, "global.octave.previous");
        auto& next = byId<juce::Button>(global, "global.octave.next");
        CHECK(byId(global, "global.octave").getDescription().upToFirstOccurrenceOf("\n", false, false) == "0 Oct");
        next.onClick();
        REQUIRE(events.size() == 2);
        CHECK(events.back().id == "Octave Shift");
        CHECK(events.back().gesture == ui::ControlGesture::Commit);
        CHECK(events.back().value == doctest::Approx(1.0));
        previous.onClick();
        REQUIRE(events.size() == 3);
        CHECK(events.back().value == doctest::Approx(-1.0));

        global.setModel({ { { "Octave Shift", 3.0 } }, true });
        CHECK(byId(global, "global.octave").getDescription().upToFirstOccurrenceOf("\n", false, false) == "+3 Oct");
        CHECK_FALSE(pressable(next));
        next.onClick();
        CHECK(events.size() == 3);
        CHECK(pressable(previous));
        global.setModel({ {}, false });
        CHECK_FALSE(pressable(previous));
        CHECK_FALSE(pressable(next));

        // The default model has no standalone clock, so these controls are unavailable and send nothing.
        for (const auto* id : { "global.clock.external", "global.clock.internal", "global.tempo.previous",
                                "global.tempo.next", "global.tap" })
        {
            CAPTURE(id);
            auto& button = byId<juce::Button>(global, id);
            CHECK_FALSE(pressable(button));
            CHECK_FALSE(press(button, juce::KeyPress::returnKey));
            CHECK(button.getDescription().isNotEmpty());
        }
        CHECK(byId<juce::Button>(global, "global.clock.internal").getToggleState());
        CHECK(byId(global, "global.tempo").getDescription().upToFirstOccurrenceOf("\n", false, false) == "120 BPM");

        // In mono, the voice count goes away and the portamento controls send their fields.
        events.clear();
        global.setModel(monoModel());
        CHECK_FALSE(count.getParentComponent()->isVisible());
        auto& time = byId<ui::Knob>(global, "Portamento Duration");
        auto& sync = byId<ui::Toggle>(global, "Portamento Sync");
        CHECK(time.model().enabled);
        CHECK(sync.model().enabled);
        CHECK(sync.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
        REQUIRE(events.size() == 1);
        CHECK(events.back().id == "Portamento Sync");
        CHECK(events.back().value == doctest::Approx(1.0));

        // A disabled model sends no event.
        events.clear();
        global.setModel({ monoModel().values, false });
        CHECK_FALSE(time.model().enabled);
        sync.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey));
        CHECK(events.empty());
    }
}

TEST_CASE("GLOBAL closes on Escape, Close, and a click outside the card, and the focus returns to GLOBAL")
{
    juce::ScopedJuceInitialiser_GUI initialiser;

    for (const auto scale : { 1.0, 0.75 })
    {
        CAPTURE(scale);
        Fixture fixture(scale);
        auto& shell = fixture.shell;
        auto& global = fixture.global;

        // The focus opens on Close, and Tab stays in the card.
        CHECK(shell.focusedControl() == &global.closeButton());
        auto* defaultFocus = global.createKeyboardFocusTraverser()->getDefaultComponent(&global);
        CHECK(defaultFocus == &global.closeButton());
        for (auto* component : global.createKeyboardFocusTraverser()->getAllComponents(&global))
            CHECK(global.card().isParentOf(component));

        // Escape from a control in the card goes to the panel.
        CHECK(global.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
        CHECK(shell.modal() == nullptr);
        CHECK(shell.focusedControl() == &shell.globalButton());

        shell.globalButton().onClick();
        REQUIRE(shell.modal() == &global);
        global.closeButton().press();
        CHECK(shell.modal() == nullptr);
        CHECK(shell.focusedControl() == &shell.globalButton());

        // A click on the card keeps the modal open. A click on the scrim closes it.
        shell.globalButton().onClick();
        REQUIRE(shell.modal() == &global);
        global.mouseDown(mouseEvent(global, global.card().getBounds().getCentre().toFloat()));
        CHECK(shell.modal() == &global);
        global.mouseDown(mouseEvent(global, { 100.0f, 600.0f }));
        CHECK(shell.modal() == nullptr);
        CHECK(shell.focusedControl() == &shell.globalButton());
    }
}

TEST_CASE("C-global: each visible GLOBAL control resolves to its catalog entry with a summary and a detail")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture(1.0);
    auto& global = fixture.global;

    for (const auto mono : { false, true })
    {
        CAPTURE(mono);
        if (mono)
            global.setModel(monoModel());
        std::vector<juce::Component*> shown;
        visibleControls(global, shown);
        // Poly shows the voice count, and mono hides it.
        const auto state = mono ? std::string_view { "Mono" } : std::string_view { "Poly" };
        const auto expected = std::count_if(layout_contract::controls.begin(), layout_contract::controls.end(),
                                            [state](const auto& row)
                                            { return row.page == "Global" && (row.state == "All" || row.state == state); });
        CHECK(shown.size() == static_cast<std::size_t>(expected));
        for (auto* control : shown)
        {
            CAPTURE(text(control->getComponentID()));
            const auto help = helpAt(*control);
            REQUIRE(help.has_value());
            checkCatalogHelp(*help, helpId(*control));
        }
    }

    // The card and the scrim give the GLOBAL dialog topic.
    const auto topic = global.helpModel();
    REQUIRE(topic.has_value());
    checkCatalogHelp(*topic, "dialog.global");
    CHECK(helpAt(global.card())->id == "dialog.global");
}

TEST_CASE("C-global: an unavailable GLOBAL control gives the reason and the next action and keeps its help")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture(1.0);
    auto& global = fixture.global;
    auto& events = fixture.events;

    // The default model has no standalone clock. The controls take keyboard focus for help and refuse input.
    for (const auto* id : { "global.clock.external", "global.clock.internal", "global.tempo.previous", "global.tempo",
                            "global.tempo.next", "global.tap" })
    {
        CAPTURE(id);
        auto& control = byId(global, id);
        const auto help = helpAt(control);
        REQUIRE(help.has_value());
        const auto* notice = findNotice(*help, ui::HelpNoticeKind::Unsupported);
        REQUIRE(notice != nullptr);
        CHECK(notice->reason.contains("Standalone clock editing"));
        CHECK(control.getDescription().contains(notice->reason));
        CHECK_FALSE(pressable(control));
        if (auto* button = dynamic_cast<juce::Button*>(&control))
        {
            CHECK(button->isEnabled());
            CHECK(button->getWantsKeyboardFocus());
            CHECK_FALSE(press(*button, juce::KeyPress::spaceKey));
            const auto centre = button->getLocalBounds().getCentre().toFloat();
            auto& component = static_cast<juce::Component&>(*button);
            component.mouseDown(mouseEvent(*button, centre));
            CHECK_FALSE(button->isDown());
            component.mouseUp(mouseEvent(*button, centre));
        }
    }

    // In Poly, the portamento controls name Poly as the reason and give the next action.
    for (const auto* id : { "Portamento Duration", "Portamento Sync" })
    {
        CAPTURE(id);
        const auto help = helpAt(byId(global, id));
        REQUIRE(help.has_value());
        const auto* notice = findNotice(*help, ui::HelpNoticeKind::DisabledDependency);
        REQUIRE(notice != nullptr);
        CHECK(notice->reason.contains("Poly"));
        CHECK(notice->nextAction.contains("Mono Retrigger"));
    }

    // An octave arrow at the end of the range names the end and the other arrow. It stays focusable and sends nothing.
    global.setModel({ { { "Octave Shift", 3.0 } }, true });
    auto& next = byId<juce::Button>(global, "global.octave.next");
    const auto nextHelp = helpAt(next);
    REQUIRE(nextHelp.has_value());
    checkCatalogHelp(*nextHelp, "Octave Shift");
    CHECK(nextHelp->value == juce::String("+3 Oct"));
    const auto* end = findNotice(*nextHelp, ui::HelpNoticeKind::DisabledDependency);
    REQUIRE(end != nullptr);
    CHECK(end->reason.contains("highest"));
    CHECK(end->nextAction.contains("Previous octave"));
    CHECK(next.isEnabled());
    CHECK(next.getWantsKeyboardFocus());
    CHECK_FALSE(press(next, juce::KeyPress::returnKey));
    CHECK(findNotice(*helpAt(byId(global, "global.octave.previous")), ui::HelpNoticeKind::DisabledDependency) == nullptr);

    // A locked preset gives the owner notice on each field control and no Poly or range reason.
    global.setModel(lockedModel({ { { "Octave Shift", 3.0 } }, true }));
    std::vector<juce::Component*> shown;
    visibleControls(global, shown);
    for (auto* control : shown)
    {
        const auto id = helpId(*control);
        if (ui::findControl(id.toStdString()) == nullptr)
            continue;
        CAPTURE(text(control->getComponentID()));
        const auto help = helpAt(*control);
        REQUIRE(help.has_value());
        checkCatalogHelp(*help, id);
        const auto* owner = findNotice(*help, ui::HelpNoticeKind::PlayOnly);
        REQUIRE(owner != nullptr);
        CHECK(owner->nextAction.isNotEmpty());
        CHECK(findNotice(*help, ui::HelpNoticeKind::DisabledDependency) == nullptr);
    }
    for (const auto* id : { "global.octave.previous", "global.octave.next" })
    {
        CAPTURE(id);
        auto& arrow = byId<juce::Button>(global, id);
        CHECK(arrow.isEnabled());
        CHECK(arrow.getWantsKeyboardFocus());
        CHECK_FALSE(pressable(arrow));
        CHECK(arrow.getDescription().contains("The preset is play-only."));
    }
    CHECK(events.empty());
}

TEST_CASE("GLOBAL standalone clock emits typed actions and displays truncated BPM")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture(1.0);
    auto& global = fixture.global;
    std::vector<ui::GlobalClockEvent> events;
    global.setClockCallback([&](const ui::GlobalClockEvent& event) { events.push_back(event); });
    global.setModel({ {}, true, true, 106.75 });

    CHECK(byId(global, "global.tempo").getDescription().startsWith("106 BPM\n"));
    CHECK(pressable(byId(global, "global.tempo.previous")));
    CHECK(pressable(byId(global, "global.tempo.next")));
    CHECK(pressable(byId(global, "global.tap")));
    CHECK_FALSE(pressable(byId(global, "global.clock.external")));
    CHECK(byId<juce::Button>(global, "global.clock.internal").getToggleState());
    byId<juce::Button>(global, "global.tempo.previous").onClick();
    byId<juce::Button>(global, "global.tempo.next").onClick();
    byId<juce::Button>(global, "global.tap").onClick();
    REQUIRE(events.size() == 3);
    CHECK(events[0].action == ui::GlobalClockAction::PreviousTempo);
    CHECK(events[1].action == ui::GlobalClockAction::NextTempo);
    CHECK(events[2].action == ui::GlobalClockAction::Tap);
    CHECK(fixture.events.empty());

    auto& field = byId(global, "global.tempo");
    field.mouseDown(mouseEvent(field, { 10.0F, 20.0F }));
    field.mouseDrag(mouseEvent(field, { 10.0F, 16.0F }, juce::Point<float> { 10.0F, 20.0F }));
    REQUIRE(events.size() == 4);
    CHECK(events.back().action == ui::GlobalClockAction::SetTempo);
    CHECK(events.back().tempo > 106.75);

    global.setModel({ {}, true, true, 30.0 });
    CHECK_FALSE(pressable(byId(global, "global.tempo.previous")));
    byId<juce::Button>(global, "global.tempo.previous").onClick();
    CHECK(events.size() == 4);
    global.setModel({ {}, true, true, 240.0 });
    CHECK_FALSE(pressable(byId(global, "global.tempo.next")));
    byId<juce::Button>(global, "global.tempo.next").onClick();
    CHECK(events.size() == 4);
    global.setModel({ {}, true, false, 120.0 });
    byId<juce::Button>(global, "global.tap").onClick();
    CHECK(events.size() == 4);
}

TEST_CASE("C-global: reading the help and the accessible description of GLOBAL sends no action")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture(1.0);
    auto& global = fixture.global;
    auto closes = 0;
    global.setCloseCallback([&closes] { ++closes; });

    for (const auto& model : { ui::GlobalPanelModel {}, monoModel(), lockedModel({}) })
    {
        global.setModel(model);
        std::vector<juce::Component*> components;
        allComponents(global, components);
        auto helps = 0;
        for (auto* component : components)
        {
            if (const auto* target = dynamic_cast<const ui::HelpTarget*>(component))
                if (const auto help = target->helpModel())
                {
                    (void) ui::tooltipText(*help);
                    (void) ui::helpText(*help);
                    ++helps;
                }
            const auto handler = component->createAccessibilityHandler();
            if (handler == nullptr)
                continue;
            (void) handler->getTitle();
            (void) handler->getDescription();
            (void) handler->getHelp();
            if (auto* value = handler->getValueInterface())
                (void) value->getCurrentValueAsString();
        }
        CHECK(helps >= 20);
    }
    CHECK(fixture.events.empty());
    CHECK(closes == 0);
    CHECK(fixture.shell.modal() == &global);
}

TEST_CASE("C-global: 03-effects-global Poly help gives the values of the mock")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture(1.0);
    auto& global = fixture.global;

    // The mock shows Poly with 16 Voices, OCTAVE SWITCH at 0 Oct, TEMPO at 120 BPM, and the portamento dimmed.
    const auto value = [&global](const char* id) { return helpAt(byId(global, id))->value.value_or(juce::String()); };
    CHECK(value("Voice Mode") == "Poly");
    CHECK(value("Voice Count") == "16 Voices");
    CHECK(value("global.octave") == "0 Oct");
    CHECK(value("global.octave.next") == "0 Oct");
    CHECK(byId(global, "global.tempo").getDescription().startsWith("120 BPM\n"));
    const auto voiceMode = helpAt(byId(global, "Voice Mode"));
    const auto* choices = std::get_if<ui::HelpChoices>(&voiceMode->domain);
    REQUIRE(choices != nullptr);
    CHECK(choices->labels.joinIntoString(", ") == "Poly, Mono Retrigger, Mono Legato");
    CHECK_FALSE(byId<ui::Knob>(global, "Portamento Duration").model().enabled);
    CHECK(findNotice(*helpAt(byId(global, "Portamento Duration")), ui::HelpNoticeKind::DisabledDependency) != nullptr);
}
