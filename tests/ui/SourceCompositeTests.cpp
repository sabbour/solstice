#include <doctest/doctest.h>

#include "panels/ControlFactory.h"
#include "panels/FilterCard.h"
#include "panels/MacroPad.h"
#include "panels/PianoKeytracking.h"
#include "panels/SourceCard.h"
#include "panels/WavetableSlots.h"

#include <algorithm>
#include <set>
#include <string>
#include <vector>

namespace
{
using namespace solstice::ui;

juce::String text(std::string_view value)
{
    return juce::String::fromUTF8(value.data(), static_cast<int>(value.size()));
}

void collectControls(juce::Component& component, std::vector<juce::Component*>& result)
{
    for (auto* child : component.getChildren())
    {
        if (controlModel(*child) != nullptr)
            result.push_back(child);
        else
            collectControls(*child, result);
    }
}

std::vector<juce::Component*> controlsOf(juce::Component& component)
{
    std::vector<juce::Component*> result;
    collectControls(component, result);
    return result;
}

// Returns true if the control and each parent up to the root are visible.
bool shows(const juce::Component& control, const juce::Component& root)
{
    for (auto* item = &control; item != nullptr && item != &root; item = item->getParentComponent())
        if (!item->isVisible())
            return false;
    return true;
}

// Checks that the composite has one control for each visible spec of the section, with the schema ID as its ID.
// Primary controls show. Advanced controls show only in an open advanced area.
void checkCoverage(juce::Component& composite, const std::string& section, bool advancedOpen)
{
    CAPTURE(section);
    const auto controls = controlsOf(composite);
    std::set<juce::String> ids;
    auto visibleSpecs = 0;

    for (auto* control : controls)
        CHECK(ids.insert(control->getComponentID()).second);

    for (const auto* spec : controlsInSection(section))
    {
        const auto id = text(spec->schemaId);
        CAPTURE(id);

        if (spec->placement == ControlPlacement::Hidden)
        {
            CHECK(ids.count(id) == 0);
            continue;
        }

        ++visibleSpecs;
        REQUIRE(ids.count(id) == 1);
        const auto found = std::find_if(controls.begin(), controls.end(),
                                        [&id](juce::Component* control) { return control->getComponentID() == id; });
        CHECK(shows(**found, composite) == (spec->placement == ControlPlacement::Primary || advancedOpen));
    }

    CHECK(static_cast<int>(controls.size()) == visibleSpecs);
}

bool hasHiddenSpec(const std::string& section)
{
    for (const auto* spec : controlsInSection(section))
        if (spec->placement == ControlPlacement::Hidden)
            return true;
    return false;
}
} // namespace

TEST_CASE("Each source card makes one control for each visible spec of its section")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;

    for (int source = 1; source <= 6; ++source)
    {
        SourceCard card(source);
        const auto section = "Source " + std::to_string(source);
        CHECK(card.section() == juce::String(section));
        card.setSize(1024, card.heightForWidth(1024));
        checkCoverage(card, section, false);

        SourceCardModel open;
        open.advancedOpen = true;
        card.setModel(open);
        checkCoverage(card, section, true);
    }

    // Source 3 has Granular specs. The card must leave them out.
    CHECK(hasHiddenSpec("Source 3"));
}

TEST_CASE("Each filter card and the macro pad make one control for each visible spec")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;

    for (int filter = 1; filter <= 2; ++filter)
    {
        FilterCard card(filter);
        card.setSize(480, card.heightForWidth(480));
        checkCoverage(card, "Filter " + std::to_string(filter), false);
    }

    MacroPad pad;
    pad.setSize(600, pad.heightForWidth(600));
    checkCoverage(pad, "Macros", false);
}

TEST_CASE("A source card forwards control events with the schema ID and sends its own actions")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    SourceCard card(2);
    std::vector<SourceCardAction> actions;
    card.setActionCallback([&actions](const SourceCardAction& action) { actions.push_back(action); });
    card.setSize(1024, card.heightForWidth(1024));

    auto* level = card.control("Source 2 Level");
    REQUIRE(level != nullptr);
    CHECK(level->keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    REQUIRE(actions.size() == 1);
    const auto* event = std::get_if<ControlEvent>(&actions[0]);
    REQUIRE(event != nullptr);
    CHECK(event->id == "Source 2 Level");
    CHECK(event->gesture == ControlGesture::Commit);

    // The owner commits the value. The card then shows the modified value in the control.
    SourceCardModel next;
    next.values[event->id] = event->value;
    card.setModel(next);
    REQUIRE(controlModel(*level) != nullptr);
    CHECK(controlModel(*level)->value == event->value);
    CHECK(card.isModified());
    CHECK_FALSE(card.isSelected());

    card.advanced().disclosure().onClick();
    REQUIRE(actions.size() == 2);
    const auto* open = std::get_if<AdvancedEvent>(&actions[1]);
    REQUIRE(open != nullptr);
    CHECK(open->id == "Source 2");
    CHECK(open->open);

    // A disabled card sends no event.
    next.enabled = false;
    card.setModel(next);
    level->keyPressed(juce::KeyPress(juce::KeyPress::upKey));
    CHECK(actions.size() == 2);
}

TEST_CASE("A filter card draws the response from its Cutoff value")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    FilterCard card(1);
    std::vector<FilterCardAction> actions;
    card.setActionCallback([&actions](const FilterCardAction& action) { actions.push_back(action); });
    card.setSize(480, card.heightForWidth(480));

    // The response falls after the cutoff, so a higher cutoff keeps a higher level at the same point.
    const auto levelAt = [&card](double x)
    {
        for (const auto& point : card.response().model().trace)
            if (point.x >= x)
                return point.y;
        return 0.0;
    };
    FilterCardModel low;
    low.values["Filter 1 Cutoff"] = 0.3;
    card.setModel(low);
    const auto lowLevel = levelAt(0.6);
    FilterCardModel high;
    high.values["Filter 1 Cutoff"] = 0.9;
    card.setModel(high);
    CHECK(levelAt(0.6) > lowLevel);
    CHECK_FALSE(card.response().getWantsKeyboardFocus());

    auto* cutoff = card.control("Filter 1 Cutoff");
    REQUIRE(cutoff != nullptr);
    CHECK(cutoff->keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    REQUIRE(actions.size() == 1);
    REQUIRE(std::get_if<ControlEvent>(&actions[0]) != nullptr);
    CHECK(std::get<ControlEvent>(actions[0]).id == "Filter 1 Cutoff");
}

TEST_CASE("The macro pad shows descriptions and forwards control and X/Y events")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    MacroPad pad;
    std::vector<MacroPadAction> actions;
    pad.setActionCallback([&actions](const MacroPadAction& action) { actions.push_back(action); });

    MacroPadModel model;
    model.descriptions = { { "Macro 1", "Filter Motion" }, { "Unknown", "Ignored" } };
    model.pad.id = "Macros XY";
    pad.setModel(model);
    pad.setSize(600, pad.heightForWidth(600));
    CHECK(pad.shownDescriptions() == juce::StringArray { "Macro 1: Filter Motion" });

    auto* macro = pad.control("Macro 1");
    REQUIRE(macro != nullptr);
    CHECK(macro->keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    REQUIRE(actions.size() == 1);
    CHECK(std::get<ControlEvent>(actions[0]).id == "Macro 1");

    CHECK(pad.pad().keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    REQUIRE(actions.size() == 2);
    const auto* xy = std::get_if<XyEvent>(&actions[1]);
    REQUIRE(xy != nullptr);
    CHECK(xy->id == "Macros XY");
    CHECK(xy->gesture == ControlGesture::Commit);

    model.enabled = false;
    pad.setModel(model);
    CHECK_FALSE(pad.pad().model().enabled);
}

TEST_CASE("Wavetable slots send the selected slot from the mouse and the keyboard")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    WavetableSlots slots;
    std::vector<SlotEvent> events;
    slots.setActionCallback([&events](const SlotEvent& event) { events.push_back(event); });

    WavetableSlotsModel model;
    model.id = "Source 1 Wavetable Slots";
    model.slots = { { "Basic Saw", {} }, { "Digital", {} }, { "Noise", {} } };
    model.selectedSlot = 0;
    slots.setModel(model);
    slots.setSize(240, slots.heightForWidth(240));
    CHECK(slots.list().getComponentID() == "Source 1 Wavetable Slots");

    CHECK(slots.list().keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    REQUIRE(events.size() == 1);
    CHECK(events[0].id == "Source 1 Wavetable Slots");
    CHECK(events[0].slot == 1);

    CHECK(slots.list().keyPressed(juce::KeyPress(juce::KeyPress::endKey)));
    REQUIRE(events.size() == 2);
    CHECK(events[1].slot == 2);

    // Up at the first row has no row to select, so it sends no event.
    CHECK(slots.list().keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    CHECK(events.size() == 2);

    model.readOnly = true;
    slots.setModel(model);
    slots.list().keyPressed(juce::KeyPress(juce::KeyPress::downKey));
    CHECK(events.size() == 2);
}

TEST_CASE("Piano keytracking forwards curve node events and piano gestures")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PianoKeytracking tile;
    std::vector<PianoKeytrackingAction> actions;
    tile.setActionCallback([&actions](const PianoKeytrackingAction& action) { actions.push_back(action); });

    PianoKeytrackingModel model;
    for (int index = 1; index <= 4; ++index)
        model.curves.push_back({ "Curve " + juce::String(index), "Curve " + juce::String(index), { { 0.0, 0.0 }, { 1.0, 1.0 } } });
    model.keyboard.id = "Keytracking Piano";
    tile.setModel(model);
    tile.setSize(1024, tile.heightForWidth(1024));

    // Four curves use one row at the editor width.
    REQUIRE(tile.graph(3) != nullptr);
    CHECK(tile.graph(4) == nullptr);
    CHECK(tile.graph(0)->getY() == tile.graph(3)->getY());
    CHECK(tile.keyboard().getY() > tile.graph(0)->getBottom());

    auto* graph = tile.graph(2);
    graph->selectNode(1);
    CHECK(graph->keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    REQUIRE(actions.size() == 1);
    const auto* node = std::get_if<NodeEvent>(&actions[0]);
    REQUIRE(node != nullptr);
    CHECK(node->id == "Curve 3");
    CHECK(node->node == 1);

    CHECK(tile.keyboard().keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    REQUIRE(actions.size() == 2);
    const auto* note = std::get_if<PianoGestureAction>(&actions[1]);
    REQUIRE(note != nullptr);
    CHECK(note->id == "Keytracking Piano");
    CHECK(note->phase == PianoGesturePhase::Start);

    // A disable ends the gesture. The owner must get the End.
    auto disabled = model;
    disabled.enabled = false;
    tile.setModel(disabled);
    REQUIRE(actions.size() == 3);
    const auto* release = std::get_if<PianoGestureAction>(&actions[2]);
    REQUIRE(release != nullptr);
    CHECK(release->phase == PianoGesturePhase::End);
    tile.setModel(model);

    // A narrow tile puts the four curves in two rows.
    tile.setSize(600, tile.heightForWidth(600));
    CHECK(tile.graph(2)->getY() > tile.graph(0)->getY());
}

TEST_CASE("A read-only preset blocks curve edits and still plays the keytracking piano")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PianoKeytracking tile;
    std::vector<PianoKeytrackingAction> actions;
    tile.setActionCallback([&actions](const PianoKeytrackingAction& action) { actions.push_back(action); });

    PianoKeytrackingModel model;
    model.curves.push_back({ "Curve 1", "Curve 1", { { 0.0, 0.0 }, { 1.0, 1.0 } } });
    model.keyboard.id = "Keytracking Piano";
    model.readOnly = true;
    tile.setModel(model);
    tile.setSize(1024, tile.heightForWidth(1024));

    auto* graph = tile.graph(0);
    REQUIRE(graph != nullptr);
    CHECK(graph->model().readOnly);
    graph->selectNode(1);
    graph->keyPressed(juce::KeyPress(juce::KeyPress::downKey));
    CHECK(actions.empty());

    CHECK(tile.keyboard().model().enabled);
    tile.keyboard().keyPressed(juce::KeyPress(juce::KeyPress::spaceKey));
    tile.keyboard().keyStateChanged(false);
    REQUIRE(actions.size() == 2);
    const auto* start = std::get_if<PianoGestureAction>(&actions[0]);
    const auto* end = std::get_if<PianoGestureAction>(&actions[1]);
    REQUIRE(start != nullptr);
    REQUIRE(end != nullptr);
    CHECK(start->phase == PianoGesturePhase::Start);
    CHECK(end->phase == PianoGesturePhase::End);
}
