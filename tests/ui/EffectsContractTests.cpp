#include <doctest/doctest.h>

#include "GeneratedLayoutContract.h"
#include "components/ComboBox.h"
#include "components/HelpModel.h"
#include "components/IconButton.h"
#include "components/Knob.h"
#include "components/Toggle.h"
#include "editor/EffectsFixture.h"
#include "panels/EffectsPage.h"
#include "panels/LowerWorkspace.h"
#include "Preset.h"
#include "schema/ControlCatalog.h"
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
constexpr std::array<int, 6> badgeX { 253, 407, 561, 713, 867, 1021 };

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
            // Every slot has its power toggle in the card header. The measured box under the card is the number badge.
            checkBounds(shell, *empty.slotPower(slot).getParentComponent(), { card.getX(), card.getY() + 1, 20, 20 });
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

TEST_CASE("A slot card lights its number badge when selected, and the input rail always shows its gain")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    ui::EffectsPage page;
    page.setVisible(true);
    page.setSize(1461, 452);
    page.setModel({ gallery::editor::effectsLoadedValues(), true });
    REQUIRE(page.selectedSlot() == 0);

    // The sample point is inside the measured badge box under each card, left of the slot number.
    const auto badgeBrightness = [&page](int slot)
    {
        auto& card = page.card(slot);
        const auto image = card.createComponentSnapshot(card.getLocalBounds(), true, 1.0f);
        const auto column = static_cast<std::size_t>(slot % 6);
        return image.getPixelAt(badgeX[column] - cardX[column] + 3, 116).getBrightness();
    };
    CHECK(badgeBrightness(0) > badgeBrightness(1) + 0.3f);
    page.card(1).onClick();
    REQUIRE(page.selectedSlot() == 1);
    CHECK(badgeBrightness(1) > badgeBrightness(0) + 0.3f);

    // As in Equator2, the FX 1, FX 2, and DRY gains show their value under the dial without a pointer.
    auto values = gallery::editor::effectsLoadedValues();
    values["Output to FX 1 Mixer Gain"] = 0.0;
    page.setModel({ values, true });
    for (int index = 0; index < 3; ++index)
    {
        CAPTURE(index);
        CHECK(page.gainKnob(index).model().valueLine);
        CHECK(page.gainKnob(index).showsValue());
    }
    CHECK(page.gainKnob(0).model().valueText == "-INF dB");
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

    auto& configuration = dynamic_cast<ui::ComboBox&>(byId(page, "effects.configuration"));
    configuration.keyPressed(juce::KeyPress(juce::KeyPress::downKey));
    REQUIRE(events.controls.size() == 4);
    CHECK(events.controls.back().id == "Effect Routing Type");
    CHECK(events.controls.back().value == 1.0);
    CHECK(events.controls.back().gesture == ui::ControlGesture::Commit);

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

TEST_CASE("A structural EFFECTS model edits the type, the settings, and the slot order")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    ui::EffectsPage page;
    Events events;
    listen(page, events);
    std::vector<ui::EffectStructureAction> actions;
    page.setStructureCallback([&actions](const ui::EffectStructureAction& action) { actions.push_back(action); });
    auto values = gallery::editor::effectsLoadedValues();
    // The app projects the stored effect settings. A setting that the preset does not store stays read-only.
    values["Effect 1 Bitcrusher Drive"] = ui::FieldValue { 0.42 };
    values["Effect 2 " + juce::String(solstice::preset::effectSettings(solstice::preset::EffectType::Chorus).front().name)]
        = ui::FieldValue { 0.5 };
    page.setModel({ values, true, true });

    // The Bitcrusher knobs send their Effect N fields.
    CHECK_FALSE(page.bitcrusherKnob(0).model().readOnly);
    page.bitcrusherKnob(0).keyPressed(juce::KeyPress(juce::KeyPress::upKey));
    REQUIRE_FALSE(events.controls.empty());
    CHECK(events.controls.back().id == "Effect 1 Bitcrusher Drive");

    // The type selector asks for the next effect type of slot 1.
    auto& type = page.inspectorType();
    CHECK_FALSE(type.model().readOnly);
    REQUIRE(type.keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    REQUIRE(actions.size() == 1);
    const auto* change = std::get_if<ui::EffectTypeChange>(&actions.front());
    REQUIRE(change != nullptr);
    CHECK(change->slot == 0);
    CHECK(change->type == 2);

    // Ctrl+Right moves slot 1 to slot 2, and the selection follows the effect.
    REQUIRE(static_cast<juce::Component&>(page.card(0)).keyPressed(juce::KeyPress(juce::KeyPress::rightKey, juce::ModifierKeys::ctrlModifier, 0)));
    REQUIRE(actions.size() == 2);
    const auto* move = std::get_if<ui::EffectSlotMove>(&actions.back());
    REQUIRE(move != nullptr);
    CHECK(move->from == 0);
    CHECK(move->to == 1);
    CHECK(page.selectedSlot() == 1);

    // Chorus in slot 2 shows generated setting knobs with the Effect 2 field IDs.
    REQUIRE(page.settingKnob(0).isVisible());
    CHECK(page.settingKnob(0).model().id.startsWith("Effect 2 Chorus "));
    CHECK_FALSE(page.settingKnob(0).model().readOnly);

    // A model that is not structural keeps the type and the settings read-only and sends no move.
    actions.clear();
    page.setModel({ values, true, false });
    CHECK(page.inspectorType().model().readOnly);
    CHECK(page.settingKnob(0).model().readOnly);
    static_cast<juce::Component&>(page.card(1)).keyPressed(juce::KeyPress(juce::KeyPress::rightKey, juce::ModifierKeys::ctrlModifier, 0));
    CHECK(actions.empty());
}

TEST_CASE("The effect type panel opens over the lanes and loads the chosen type into the selected slot")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    ui::LowerWorkspace workspace;
    const std::array<const char*, 17> labels { "Compressor",   "Noise Gate",  "Bitcrusher",  "Simple Dist", "Model Dist",
                                               "EQ",           "Filter",      "Chorus",      "Flanger",     "Phaser",
                                               "Simple Delay", "Model Delay", "Grain Delay", "Room Reverb", "Big Reverb",
                                               "Utility Gain", "Empty" };
    // Solstice uses a uniform 118 px step. The reference image puts the last column 2 px farther right.
    constexpr std::array<int, 3> tileX { 743, 861, 979 };
    constexpr std::array<int, 6> tileY { 178, 257, 336, 415, 494, 573 };

    for (const auto scale : { 1.0, 0.75, 1.25 })
    {
        CAPTURE(scale);
        ui::EffectsPage page;
        std::vector<ui::EffectStructureAction> actions;
        page.setStructureCallback([&actions](const ui::EffectStructureAction& action) { actions.push_back(action); });
        page.setModel({ gallery::editor::effectsLoadedValues(), true, true });
        ui::AppShell shell;
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setSize(juce::roundToInt(1461 * scale), juce::roundToInt(972 * scale));
        shell.setPage(&page, "EFFECTS", &workspace);

        // The inspector selector opens the panel at its measured place, with the current type selected.
        auto& type = page.inspectorType();
        type.showMenu();
        auto* menu = type.openMenu();
        REQUIRE(menu != nullptr);
        CHECK(menu->style() == ui::SelectorMenuStyle::EffectGrid);
        CHECK(menu->heading() == "SELECT EFFECT TYPE");
        checkBounds(shell, *menu, { 733, 149, 372, 507 });
        REQUIRE(menu->choiceCount() == 17);
        for (int index = 0; index < menu->choiceCount(); ++index)
        {
            CAPTURE(index);
            CHECK(menu->choice(index).getTitle() == labels[static_cast<std::size_t>(index)]);
            if (index < 16)
                checkBounds(shell, menu->choice(index),
                            { tileX[static_cast<std::size_t>(index % 3)], tileY[static_cast<std::size_t>(index / 3)], 114, 74 });
        }
        checkBounds(shell, menu->choice(16), { 861, 573, 232, 74 });
        CHECK(menu->selectedIndex() == 2);

        // Escape closes the panel with no change.
        REQUIRE(static_cast<juce::Component&>(menu->choice(16)).keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
        CHECK(type.openMenu() == nullptr);
        CHECK(actions.empty());

        // Return on a tile loads that type into the selected slot and closes the panel.
        type.showMenu();
        menu = type.openMenu();
        REQUIRE(menu != nullptr);
        REQUIRE(static_cast<juce::Component&>(menu->choice(7)).keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
        CHECK(type.openMenu() == nullptr);
        REQUIRE(actions.size() == 1);
        const auto* chorus = std::get_if<ui::EffectTypeChange>(&actions.back());
        REQUIRE(chorus != nullptr);
        CHECK(chorus->slot == 0);
        CHECK(chorus->type == static_cast<int>(preset::EffectType::Chorus));

        // A click on the type name of a card header selects the slot and opens the panel. A click on EMPTY clears it.
        const auto now = juce::Time::getCurrentTime();
        const auto press = [&page, now](int slot, juce::Point<float> point)
        {
            auto& card = static_cast<juce::Component&>(page.card(slot));
            const juce::MouseEvent event { juce::Desktop::getInstance().getMainMouseSource(),
                                           point, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
                                           0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &card, &card, now, point, now, 1, false };
            card.mouseDown(event);
            page.card(slot).onClick();
            card.mouseUp(event);
        };
        press(6, { 60.0f, 60.0f });
        CHECK(page.selectedSlot() == 6);
        CHECK(type.openMenu() == nullptr);
        press(6, { 80.0f, 10.0f });
        menu = type.openMenu();
        REQUIRE(menu != nullptr);
        checkBounds(shell, *menu, { 342, 282, 372, 507 });
        CHECK(menu->choice(menu->selectedIndex()).getTitle() == "Room Reverb");
        menu->choice(16).onClick();
        CHECK(type.openMenu() == nullptr);
        REQUIRE(actions.size() == 2);
        const auto* empty = std::get_if<ui::EffectTypeChange>(&actions.back());
        REQUIRE(empty != nullptr);
        CHECK(empty->slot == 6);
        CHECK(empty->type == 0);

        // Alt+Down on a card opens the panel for that slot.
        REQUIRE(static_cast<juce::Component&>(page.card(1)).keyPressed(
            juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys::altModifier, 0)));
        CHECK(page.selectedSlot() == 1);
        REQUIRE(type.openMenu() != nullptr);
        checkBounds(shell, *type.openMenu(), { 495, 126, 372, 507 });
        CHECK(type.openMenu()->choice(type.openMenu()->selectedIndex()).getTitle() == "Chorus");
        static_cast<juce::Component&>(type.openMenu()->choice(0)).keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));

        // The last empty slot has room on the left. A short, scrolled editor also moves the panel up.
        press(11, { 80.0f, 10.0f });
        REQUIRE(type.openMenu() != nullptr);
        checkBounds(shell, *type.openMenu(), { 581, 282, 372, 507 });
        static_cast<juce::Component&>(type.openMenu()->choice(0)).keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        shell.setMinimumCanvasScale(0.75);
        shell.setSize(620, 420);
        auto& view = shell.canvasViewport();
        view.setViewPosition(350, 70);
        const auto visible = view.getViewArea();
        REQUIRE(visible.getX() > 0);
        REQUIRE(visible.getY() > 0);
        press(11, { 80.0f, 10.0f });
        menu = type.openMenu();
        REQUIRE(menu != nullptr);
        CHECK(view.getViewArea() == visible);
        CHECK(visible.contains(view.getViewedComponent()->getLocalArea(menu, menu->getLocalBounds())));
        CHECK(menu->getRight() == shell.canvas().getLocalArea(&page.card(11), page.card(11).getLocalBounds()).getX() - 4);
        CHECK(menu->getY() < 282);
        CHECK(menu->getHeight() == 507);
        static_cast<juce::Component&>(menu->choice(0)).keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));

        // A model that is not structural opens no panel.
        page.setModel({ gallery::editor::effectsLoadedValues(), true, false });
        static_cast<juce::Component&>(page.card(0)).keyPressed(
            juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys::altModifier, 0));
        CHECK(type.openMenu() == nullptr);
        CHECK(actions.size() == 2);
        shell.setPage(nullptr, {});
    }
}

namespace
{
// The visible controls of a page in tree order, as the layout contract reads them.
void controlsOf(juce::Component& component, std::vector<juce::Component*>& result)
{
    if (!component.isVisible())
        return;
    if (!typeOf(component).empty())
    {
        result.push_back(&component);
        return;
    }
    for (auto* child : component.getChildren())
        controlsOf(*child, result);
}

// The nearest help above a control, in the same order as the shell finds it.
std::optional<ui::HelpModel> nearestHelp(juce::Component& component, const juce::Component& page)
{
    for (auto* item = &component; item != nullptr && item != &page; item = item->getParentComponent())
        if (const auto* target = dynamic_cast<const ui::HelpTarget*>(item))
            if (auto model = target->helpModel())
                return model;
    return std::nullopt;
}

// The help ID of a control: the schema field of a control with a page ID, or the component ID.
juce::String expectedHelpId(const juce::Component& control, int selected)
{
    const auto id = control.getComponentID();
    const auto fields = control.getProperties()["solstice.fields"].toString();
    if (fields.isNotEmpty())
        return fields;
    if (id == "effects.input.fx1")
        return "Output to FX 1 Mixer Gain";
    if (id == "effects.input.fx2")
        return "Output to FX 2 Mixer Gain";
    if (id == "effects.input.dry")
        return "Output to Dry Mixer Gain";
    if (id == "effects.inspector.power")
        return "Effect " + juce::String(selected + 1) + " Enabled";
    if (id == "effects.inspector.type")
        return "Effect " + juce::String(selected + 1) + " Type";
    return id;
}

// The page gives the help of the Load... selectors, the save icons, and the Bitcrusher knobs. They have no catalog entry.
bool pageOwned(const juce::String& id)
{
    return id.endsWith(".load") || id.endsWith(".save") || id.contains("Bitcrusher");
}

// True for a control that refuses an edit: disabled, read-only, or an empty slot card.
bool unavailable(const juce::Component& control)
{
    if (auto* knob = dynamic_cast<const ui::Knob*>(&control))
        return !knob->model().enabled || knob->model().readOnly;
    if (auto* box = dynamic_cast<const ui::ComboBox*>(&control))
        return !box->model().enabled || box->model().readOnly;
    if (auto* toggle = dynamic_cast<const ui::Toggle*>(&control))
        return !toggle->model().enabled || toggle->model().readOnly;
    if (auto* icon = dynamic_cast<const ui::IconButton*>(&control))
        return !icon->model().enabled;
    return control.getTitle().endsWith("Empty");
}

const ui::HelpNotice* findNotice(const ui::HelpModel& help, ui::HelpNoticeKind kind)
{
    for (const auto& notice : help.notices)
        if (notice.kind == kind)
            return &notice;
    return nullptr;
}

// Checks that each visible control of the page resolves to its help, with the notice of an unavailable state.
void checkHelp(ui::EffectsPage& page)
{
    std::vector<juce::Component*> visible;
    controlsOf(page, visible);
    REQUIRE(!visible.empty());
    for (auto* control : visible)
    {
        const auto expected = expectedHelpId(*control, page.selectedSlot());
        CAPTURE(text(control->getComponentID()));
        CAPTURE(text(expected));
        const auto help = nearestHelp(*control, page);
        REQUIRE(help.has_value());
        CHECK(help->id == expected);
        CHECK(help->title.isNotEmpty());
        CHECK(help->summary.isNotEmpty());
        CHECK(help->detail.isNotEmpty());
        if (pageOwned(expected))
        {
            CHECK(ui::findHelp(expected.toStdString()) == nullptr);
            const auto* notice = findNotice(*help, ui::HelpNoticeKind::Unsupported);
            REQUIRE(notice != nullptr);
            CHECK(notice->reason.isNotEmpty());
            if (!expected.contains("Bitcrusher"))
                CHECK(notice->nextAction.isNotEmpty());
        }
        else
        {
            const auto* topic = ui::findHelp(expected.toStdString());
            REQUIRE(topic != nullptr);
            CHECK(help->title == juce::String::fromUTF8(topic->title.data(), static_cast<int>(topic->title.size())));
        }

        if (unavailable(*control))
        {
            REQUIRE_FALSE(help->notices.empty());
            for (const auto& notice : help->notices)
                CHECK(notice.reason.isNotEmpty());
        }
        if (control->getTitle().endsWith("Empty"))
        {
            CHECK(help->value == juce::String("Empty"));
            bool empty = false;
            for (const auto& notice : help->notices)
                empty = empty || (notice.reason.contains("no effect") && notice.nextAction.isNotEmpty());
            CHECK(empty);
        }
    }
}
} // namespace

TEST_CASE("C-effects: each visible EFFECTS control resolves to its help with a summary and a detail")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    ui::EffectsPage page;
    page.setVisible(true);
    page.setSize(1461, 452);

    SUBCASE("all slots empty")
    {
        checkHelp(page);
    }
    SUBCASE("a Bitcrusher in the selected slot")
    {
        page.setModel({ gallery::editor::effectsLoadedValues(), true });
        REQUIRE(page.bitcrusherKnob(0).isVisible());
        checkHelp(page);
        const auto help = page.bitcrusherKnob(0).helpModel();
        REQUIRE(help.has_value());
        CHECK(help->value == juce::String("stored value 0.25"));
        CHECK(help->id == "Effect 1 Bitcrusher Drive");
        const auto card = nearestHelp(page.card(1), page);
        REQUIRE(card.has_value());
        CHECK(card->value == juce::String("Chorus"));
    }
    SUBCASE("an empty slot in the inspector")
    {
        page.setModel({ gallery::editor::effectsLoadedValues(), true });
        page.card(2).onClick();
        REQUIRE(page.selectedSlot() == 2);
        checkHelp(page);
        const auto type = page.inspectorType().helpModel();
        REQUIRE(type.has_value());
        CHECK(type->id == "Effect 3 Type");
        CHECK(findNotice(*type, ui::HelpNoticeKind::Unsupported) != nullptr);
        bool empty = false;
        for (const auto& notice : type->notices)
            empty = empty || notice.reason.contains("no effect");
        CHECK(empty);
    }
}

TEST_CASE("C-effects: a locked preset gives its owner notice on the EFFECTS controls")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    ui::EffectsPage page;
    auto values = gallery::editor::effectsLoadedValues();
    values["Effects Bypass"] = ui::FieldValue { 0.0 };
    values["Effect 1 Bitcrusher Drive"] = ui::FieldValue { 0.42 };
    const ui::HelpNotice locked { ui::HelpNoticeKind::PlayOnly, "The preset is play-only.",
                                  "Save a copy to edit it." };
    for (auto& entry : values)
    {
        entry.second.presetLocked = true;
        entry.second.notices.push_back(locked);
    }
    page.setModel({ values, true });

    std::vector<juce::Component*> targets { &byId(page, "effects.bypass"), &page.card(0), &page.slotPower(0),
                                            &page.inspectorPower(), &page.bitcrusherKnob(0) };
    for (auto* target : targets)
    {
        CAPTURE(text(target->getComponentID()));
        const auto help = nearestHelp(*target, page);
        REQUIRE(help.has_value());
        const auto* notice = findNotice(*help, ui::HelpNoticeKind::PlayOnly);
        REQUIRE(notice != nullptr);
        CHECK(notice->reason == locked.reason);
        CHECK(notice->nextAction == locked.nextAction);
        CHECK(findNotice(*help, ui::HelpNoticeKind::DisabledDependency) == nullptr);
    }
}

TEST_CASE("C-effects: reading the help and the accessible descriptions of EFFECTS sends no action")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    ui::EffectsPage page;
    page.setVisible(true);
    page.setSize(1461, 452);
    Events events;
    listen(page, events);
    page.setPanelCallback([&events](const ui::EditorPanelAction& action) { events.actions.push_back(action); });
    page.setModel({ gallery::editor::effectsLoadedValues(), true });

    std::vector<juce::Component*> visible;
    controlsOf(page, visible);
    for (auto* control : visible)
    {
        CAPTURE(text(control->getComponentID()));
        CHECK(nearestHelp(*control, page).has_value());
        for (auto* item = control; item != &page; item = item->getParentComponent())
            if (auto handler = item->createAccessibilityHandler())
                (void) handler->getHelp(), (void) handler->getDescription(), (void) handler->getTitle();
    }

    // A slot card describes its help. The disabled save icon keeps a focusable frame with its help.
    CHECK(page.card(2).getDescription().contains("no effect"));
    CHECK(page.card(2).getDescription().contains("Selects slot 3"));

    auto& save = byId(page, "effects.chain.save");
    CHECK_FALSE(save.isEnabled());
    auto* frame = save.getParentComponent();
    REQUIRE(frame != nullptr);
    CHECK(frame->getWantsKeyboardFocus());
    const auto handler = frame->createAccessibilityHandler();
    REQUIRE(handler != nullptr);
    CHECK(handler->getRole() == juce::AccessibilityRole::group);
    CHECK(handler->getTitle() == "Save chain preset");
    CHECK(handler->getDescription().contains("file format"));
    CHECK_FALSE(handler->getActions().contains(juce::AccessibilityActionType::press));

    CHECK(events.controls.empty());
    CHECK(events.actions.empty());
}

TEST_CASE("C-effects: the shell shows EFFECTS control help and the EFFECTS page topic")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    ui::EffectsPage page;
    ui::LowerWorkspace workspace;
    page.setModel({ gallery::editor::effectsLoadedValues(), true });
    ui::AppShell shell;
    shell.setFixedCanvas(true);
    shell.setNavigationVisible(true);
    shell.setSize(1461, 972);
    // The app registration gives the EFFECTS topic in the same way.
    shell.setPageHelp([](const juce::String& pageName, const juce::Component* modal) -> std::optional<ui::HelpModel>
    {
        if (modal != nullptr || pageName != "EFFECTS")
            return std::nullopt;
        return ui::helpModel(*ui::findHelp("page.effects"));
    });
    shell.setPage(&page, "EFFECTS", &workspace);
    // Hit-testing finds only visible components.
    shell.setVisible(true);

    // A pointer on the lane frame has no control, so the Info panel keeps the mode readout.
    shell.setPointerTarget(&page.lane(0));
    CHECK_FALSE(shell.helpTopic().has_value());

    // The pointer finds the component in the same way as a real mouse move. The disabled save icon passes the pointer
    // to its frame, which is enabled and has the help.
    const auto pointAt = [&shell](juce::Component& component)
    { return shell.getLocalArea(&component, component.getLocalBounds()).getCentre(); };
    for (const auto* id : { "effects.chain.save", "effects.inspector.save" })
    {
        CAPTURE(std::string(id));
        auto& save = byId(page, id);
        auto* hit = shell.getComponentAt(pointAt(save));
        REQUIRE(hit != nullptr);
        CHECK(hit == save.getParentComponent());
        CHECK(hit->isEnabled());
        shell.setPointerTarget(hit);
        REQUIRE(shell.helpTopic().has_value());
        CHECK(shell.helpTopic()->id == juce::String(id));
    }
    shell.setPointerTarget(shell.getComponentAt(pointAt(byId(page, "effects.chain.save"))));
    REQUIRE(shell.showPendingTooltip());
    CHECK(shell.tooltip().text().startsWith("Save chain preset"));

    // A slot card only selects its slot, so its help gives no edit instruction.
    auto* card = shell.getComponentAt(pointAt(page.card(6)));
    REQUIRE(card == &page.card(6));
    shell.setPointerTarget(card);
    REQUIRE(shell.helpTopic().has_value());
    CHECK(shell.helpTopic()->id == "Effect 7 Type");
    CHECK(shell.helpTopic()->value == juce::String("Room Reverb"));
    CHECK(shell.helpTopic()->summary == juce::String("Selects slot 7 and shows its effect in the inspector."));
    CHECK(shell.helpTopic()->detail.contains("Solstice does not edit the effect type"));
    CHECK_FALSE(shell.helpTopic()->summary.containsIgnoreCase("Empty"));
    CHECK_FALSE(shell.helpTopic()->detail.containsIgnoreCase("remove"));

    // F1 with no target pins the EFFECTS page topic.
    shell.setPointerTarget(nullptr);
    CHECK(shell.keyPressed(juce::KeyPress(juce::KeyPress::F1Key)));
    REQUIRE(shell.helpTopic().has_value());
    CHECK(shell.helpTopic()->id == "page.effects");
    shell.helpView().keyPressed(juce::KeyPress(juce::KeyPress::F1Key));
    shell.setPage(nullptr, {});
}
