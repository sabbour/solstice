#include <doctest/doctest.h>

#include "GeneratedLayoutContract.h"
#include "components/ComboBox.h"
#include "components/IconButton.h"
#include "components/Knob.h"
#include "components/Toggle.h"
#include "editor/EffectsFixture.h"
#include "panels/EffectsPage.h"
#include "panels/LowerWorkspace.h"
#include "shell/AppShell.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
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

// Compares the live controls of each EFFECTS region with the generated contract rows of a state.
void checkContract(ui::EffectsPage& page, std::string_view state)
{
    std::vector<Entry> actual;
    collect(page, {}, actual);

    for (const auto* region : { "Chain header", "Lane inputs", "FX 1/Slot", "FX 2 and dry/Slot", "Inspector" })
    {
        CAPTURE(region);
        std::vector<Entry> expected;
        for (const auto& control : controls)
            if (control.page == "EFFECTS" && control.region == region && (control.state == "All" || control.state == state))
                expected.push_back({ std::string(control.region), std::string(control.side),
                                     std::string(control.occurrence), std::string(control.label),
                                     std::string(control.type) });

        std::vector<Entry> live;
        std::copy_if(actual.begin(), actual.end(), std::back_inserter(live),
                     [region](const Entry& entry) { return entry.region == region; });

        REQUIRE(!expected.empty());
        REQUIRE(live.size() == expected.size());
        for (std::size_t index = 0; index < expected.size(); ++index)
        {
            CAPTURE(index);
            CHECK(live[index].side == expected[index].side);
            CHECK(live[index].occurrence == expected[index].occurrence);
            CHECK(live[index].label == expected[index].label);
            CHECK(live[index].type == expected[index].type);
        }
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

juce::Component* findId(juce::Component& node, const juce::String& id)
{
    if (node.getComponentID() == id)
        return &node;
    for (auto* child : node.getChildren())
        if (auto* found = findId(*child, id))
            return found;
    return nullptr;
}

juce::Component& byId(juce::Component& root, const juce::String& id)
{
    auto* found = findId(root, id);
    REQUIRE_MESSAGE(found != nullptr, "no component with ID " << text(id));
    return *found;
}

constexpr std::array<int, 6> cardX { 191, 344, 497, 651, 804, 957 };
constexpr std::array<int, 6> cardWidth { 147, 147, 148, 147, 147, 148 };
constexpr std::array<int, 6> toggleX { 253, 407, 561, 713, 867, 1021 };

juce::Rectangle<int> cardBounds(int slot)
{
    const auto column = static_cast<std::size_t>(slot % 6);
    return { cardX[column], slot < 6 ? 126 : 282, cardWidth[column], 124 };
}

struct Events
{
    std::vector<ui::ControlEvent> controls;
    std::vector<ui::EditorPanelAction> actions;
};

void listen(ui::EffectsPage& page, Events& events)
{
    page.setControlCallback([&events](const ui::ControlEvent& event) { events.controls.push_back(event); });
}

const juce::KeyPress spaceKey { juce::KeyPress::spaceKey };
} // namespace

TEST_CASE("EFFECTS shows six slot cards in each lane at the measured bounds at both scales")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    ui::EffectsPage empty;
    ui::EffectsPage loaded;
    ui::LowerWorkspace workspace;
    loaded.setModel({ gallery::editor::effectsLoadedValues(), true });

    for (const auto scale : { 1.0, 0.75 })
    {
        CAPTURE(scale);
        ui::AppShell shell;
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setSize(juce::roundToInt(1461 * scale), juce::roundToInt(972 * scale));

        shell.setPage(&empty, "EFFECTS", &workspace);
        const std::string_view state { "All slots empty" };
        checkBounds(shell, empty, expectedBounds(measured(state, "Top panel", "1")));
        checkBounds(shell, *empty.chainHeader().getParentComponent(), expectedBounds(measured(state, "Chain and lanes", "1")));
        checkBounds(shell, *byId(empty, "effects.bypass").getParentComponent(), expectedBounds(measured(state, "Chain bypass", "1")));
        checkBounds(shell, *byId(empty, "effects.configuration").getParentComponent(),
                    expectedBounds(measured(state, "Chain bypass", "2")));
        checkBounds(shell, *byId(empty, "effects.chain.load").getParentComponent(),
                    expectedBounds(measured(state, "Chain bypass", "3")));
        checkBounds(shell, byId(empty, "effects.chain.save"), expectedBounds(measured(state, "Chain bypass", "4")));
        checkBounds(shell, empty.inputRail(), expectedBounds(measured(state, "Input rail", "1")));
        for (int index = 0; index < 3; ++index)
        {
            CAPTURE(index);
            checkBounds(shell, empty.gainGroup(index), expectedBounds(measured(state, "Input rail", std::to_string(index + 2))));
            // The knob text line is under the measured dial, so the check uses the knob height.
            auto dial = expectedBounds(measured(state, "Input gain sliders", std::to_string(index + 1)));
            checkBounds(shell, empty.gainKnob(index), dial.withHeight(empty.gainKnob(index).getHeight()));
            CHECK(empty.gainKnob(index).getHeight() >= dial.getHeight());
        }
        checkBounds(shell, empty.lane(0), expectedBounds(measured(state, "Slots 1", "1")));
        checkBounds(shell, empty.lane(1), expectedBounds(measured(state, "Slots 7", "1")));

        for (int lane = 0; lane < 2; ++lane)
        {
            auto cards = 0;
            for (auto* child : empty.lane(lane).getChildren())
                cards += child->getProperties().contains("solstice.region") ? 1 : 0;
            CHECK(cards == 6);
        }

        for (int slot = 0; slot < ui::editorEffectSlotCount; ++slot)
        {
            CAPTURE(slot);
            const auto card = cardBounds(slot);
            checkBounds(shell, empty.slot(slot), card);
            checkBounds(shell, empty.card(slot), card);
            checkBounds(shell, *empty.slotPower(slot).getParentComponent(),
                        { toggleX[static_cast<std::size_t>(slot % 6)], card.getY() + 108, 20, 16 });
        }

        checkBounds(shell, empty.inspector(), expectedBounds(measured(state, "Inspector and inspector header", "1")));
        checkBounds(shell, empty.inspectorHeader(), expectedBounds(measured(state, "Inspector and inspector header", "2")));
        checkBounds(shell, *empty.inspectorPower().getParentComponent(),
                    expectedBounds(measured(state, "Inspector power and type selector", "1")));
        checkBounds(shell, *empty.inspectorType().getParentComponent(),
                    expectedBounds(measured(state, "Inspector power and type selector", "2")));
        shell.setPage(nullptr, {});

        // A loaded slot has its power toggle in the card header.
        shell.setPage(&loaded, "EFFECTS", &workspace);
        for (const auto slot : { 0, 1, 6 })
        {
            CAPTURE(slot);
            const auto card = cardBounds(slot);
            checkBounds(shell, *loaded.slotPower(slot).getParentComponent(), { card.getX(), card.getY() + 1, 20, 20 });
        }
        const std::string_view header { "Inspector header: power" };
        checkBounds(shell, *byId(loaded, "effects.inspector.load").getParentComponent(),
                    expectedBounds(measured("Loaded slot", header, "3")));
        checkBounds(shell, byId(loaded, "effects.inspector.save"), expectedBounds(measured("Loaded slot", header, "4")));
        checkBounds(shell, *loaded.bitcrusherKnob(0).getParentComponent(),
                    expectedBounds(measured("Loaded slot", "Inspector body", "1")));
        shell.setPage(nullptr, {});
    }
}

TEST_CASE("EFFECTS regions match the layout contract with empty slots and with a Bitcrusher")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    ui::EffectsPage page;
    page.setVisible(true);
    page.setSize(1461, 452);
    checkContract(page, "All");

    page.setModel({ gallery::editor::effectsLoadedValues(), true });
    checkContract(page, "Bitcrusher");
}

TEST_CASE("Selecting a slot shows it in the inspector without a preset edit (CP16)")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    ui::EffectsPage page;
    Events events;
    listen(page, events);
    page.setModel({ gallery::editor::effectsLoadedValues(), true });
    REQUIRE(page.selectedSlot() == 0);
    CHECK(page.bitcrusherKnob(0).isVisible());

    SUBCASE("without a panel callback, the page applies the selection")
    {
        page.card(1).onClick();
        CHECK(page.selectedSlot() == 1);
        CHECK(page.card(1).getToggleState());
        CHECK_FALSE(page.card(0).getToggleState());
        CHECK(page.inspectorType().shownText() == "Chorus");
        CHECK(page.inspectorPower().model().value == 0.0);
        CHECK_FALSE(page.bitcrusherKnob(0).isVisible());
        CHECK(events.controls.empty());
    }

    SUBCASE("with a panel callback, the page sends SelectEffectSlot and waits for the shared state")
    {
        page.setPanelCallback([&events](const ui::EditorPanelAction& action) { events.actions.push_back(action); });
        page.card(6).onClick();
        REQUIRE(events.actions.size() == 1);
        const auto* select = std::get_if<ui::SelectEffectSlot>(&events.actions.front());
        REQUIRE(select != nullptr);
        CHECK(select->slot == 6);
        CHECK(page.selectedSlot() == 0);

        ui::EditorPanelState state;
        CHECK(ui::applyPanelAction(state, events.actions.front()).stateChanged);
        page.setPanelState(state);
        CHECK(page.selectedSlot() == 6);
        CHECK(page.inspectorType().shownText() == "Room Reverb");
        CHECK(page.inspectorPower().model().value == 1.0);
        CHECK(events.controls.empty());
    }
}

TEST_CASE("The slot toggle and the inspector power toggle edit the same Effect N Enabled field")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    ui::EffectsPage page;
    Events events;
    listen(page, events);
    auto values = gallery::editor::effectsLoadedValues();
    page.setModel({ values, true });
    page.card(1).onClick();
    REQUIRE(page.selectedSlot() == 1);

    auto& slotPower = page.slotPower(1);
    auto& inspectorPower = page.inspectorPower();
    CHECK(slotPower.model().id == "Effect 2 Enabled");
    CHECK_FALSE(slotPower.isOn());
    CHECK_FALSE(inspectorPower.isOn());

    slotPower.keyPressed(spaceKey);
    inspectorPower.keyPressed(spaceKey);
    REQUIRE(events.controls.size() == 2);
    for (const auto& event : events.controls)
    {
        CHECK(event.id == "Effect 2 Enabled");
        CHECK(event.gesture == ui::ControlGesture::Commit);
        CHECK(event.value == 1.0);
    }

    // The owner sends the committed value back. Both toggles show it.
    values["Effect 2 Enabled"] = 1.0;
    page.setModel({ values, true });
    CHECK(slotPower.isOn());
    CHECK(inspectorPower.isOn());

    // A disabled page sends no edit.
    events.controls.clear();
    page.setModel({ values, false });
    slotPower.keyPressed(spaceKey);
    inspectorPower.keyPressed(spaceKey);
    CHECK(events.controls.empty());
}

TEST_CASE("The chain header and the input rail send the schema IDs of their fields")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    ui::EffectsPage page;
    Events events;
    listen(page, events);

    auto& bypass = dynamic_cast<ui::Toggle&>(byId(page, "effects.bypass"));
    bypass.keyPressed(spaceKey);
    page.gainKnob(0).keyPressed(juce::KeyPress(juce::KeyPress::upKey));
    page.gainKnob(1).keyPressed(juce::KeyPress(juce::KeyPress::upKey));
    REQUIRE(events.controls.size() == 3);
    CHECK(events.controls[0].id == "Effects Bypass");
    CHECK(events.controls[1].id == "Output to FX 1 Mixer Gain");
    CHECK(events.controls[2].id == "Output to FX 2 Mixer Gain");

    // The chain routing and the effect type are read-only in preset format 2.0.11. Load and save have no format.
    CHECK(dynamic_cast<ui::ComboBox&>(byId(page, "effects.configuration")).model().readOnly);
    CHECK(page.inspectorType().model().readOnly);
    CHECK_FALSE(dynamic_cast<ui::ComboBox&>(byId(page, "effects.chain.load")).model().enabled);
    CHECK_FALSE(dynamic_cast<ui::IconButton&>(byId(page, "effects.chain.save")).model().enabled);
    CHECK_FALSE(dynamic_cast<ui::IconButton&>(byId(page, "effects.inspector.save")).model().enabled);
}

TEST_CASE("A Bitcrusher shows its six read-only knobs in the measured order")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    ui::EffectsPage page;
    auto values = gallery::editor::effectsLoadedValues();
    ui::FieldValue drive { 0.42 };
    drive.token = "0.42";
    values["Effect 1 Bitcrusher Drive"] = drive;
    page.setModel({ values, true });

    const std::array<const char*, 6> labels { "Drive", "Reduce", "Crush", "Tone", "Level", "Dry / Wet" };
    const std::array<juce::Point<int>, 6> corners { { { 1148, 217 }, { 1353, 217 }, { 1251, 282 }, { 1148, 307 },
                                                     { 1353, 307 }, { 1251, 371 } } };
    for (int index = 0; index < 6; ++index)
    {
        CAPTURE(index);
        auto& knob = page.bitcrusherKnob(index);
        CHECK(knob.isVisible());
        CHECK(knob.model().label == labels[static_cast<std::size_t>(index)]);
        CHECK(knob.model().id == "Effect 1 Bitcrusher " + juce::String(labels[static_cast<std::size_t>(index)]));
        CHECK(knob.model().readOnly);
        // The page origin is the top panel corner (0, 30).
        CHECK(page.getLocalArea(&knob, knob.getLocalBounds()).getPosition()
              == corners[static_cast<std::size_t>(index)] - juce::Point<int> { 0, 30 });
    }
    CHECK(page.bitcrusherKnob(0).model().valueText == "0.42");
}
