#include <doctest/doctest.h>

#include "components/ComboBox.h"
#include "components/SegmentedSelector.h"
#include "panels/ControlFactory.h"
#include "panels/FilterCard.h"
#include "panels/MacroPad.h"
#include "panels/PianoKeytracking.h"
#include "panels/SourceCard.h"
#include "panels/SourcePanel.h"

#include <algorithm>
#include <map>
#include <optional>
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

// A value control of the source composites: a generated primitive, a selector, or a glyph button.
bool isControl(const juce::Component& component)
{
    return controlModel(component) != nullptr || dynamic_cast<const ComboBox*>(&component) != nullptr
        || dynamic_cast<const SegmentedSelector*>(&component) != nullptr
        || dynamic_cast<const GlyphButton*>(&component) != nullptr;
}

void collectControls(juce::Component& component, std::vector<juce::Component*>& result)
{
    for (auto* child : component.getChildren())
    {
        if (isControl(*child))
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

juce::MouseEvent mouseEvent(juce::Component& component, juce::Point<float> position,
                            std::optional<juce::Point<float>> down = {}, bool dragged = false)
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
             dragged };
}

// Returns true if the control and each parent up to the root are visible.
bool shows(const juce::Component& control, const juce::Component& root)
{
    for (auto* item = &control; item != nullptr && item != &root; item = item->getParentComponent())
        if (!item->isVisible())
            return false;
    return true;
}

// Returns the catalog IDs of the controls, with the count of each ID. Other controls, such as the content arrows, have
// no catalog ID.
std::map<juce::String, int> catalogIds(std::initializer_list<juce::Component*> composites)
{
    std::map<juce::String, int> ids;
    for (auto* composite : composites)
        for (auto* control : controlsOf(*composite))
            if (findControl(control->getComponentID().toStdString()) != nullptr)
                ++ids[control->getComponentID()];
    return ids;
}

// Checks that the composites have one control for each visible spec of the section and no control for a hidden spec.
// The repeated suffixes are fields that both the source row and the expanded source show. The elsewhere suffixes are
// fields that another page owns, so these composites show no control for them.
void checkCoverage(std::initializer_list<juce::Component*> composites, const std::string& section,
                   const juce::StringArray& repeated = {}, const juce::StringArray& elsewhere = {})
{
    CAPTURE(section);
    auto ids = catalogIds(composites);
    for (const auto* spec : controlsInSection(section))
    {
        const auto id = text(spec->schemaId);
        CAPTURE(id);
        const auto count = ids[id];
        ids.erase(id);
        const auto suffix = id.fromFirstOccurrenceOf(juce::String(section) + " ", false, false);
        // The expanded Sampler source shows its stored fields read-only, though the catalog hides them.
        if (spec->placement == ControlPlacement::Hidden && id.startsWith(juce::String(section) + " Sampler "))
            CHECK(count == 1);
        else if (spec->placement == ControlPlacement::Hidden || elsewhere.contains(suffix))
            CHECK(count == 0);
        else if (repeated.contains(suffix))
            CHECK((count == 1 || count == 2));
        else
            CHECK(count == 1);
    }
    // A control of another section does not belong in these composites.
    for (const auto& [id, count] : ids)
    {
        CAPTURE(id);
        CHECK(count == 0);
    }
}

void checkCoverage(juce::Component& composite, const std::string& section, bool)
{
    checkCoverage({ &composite }, section);
}

} // namespace

TEST_CASE("Each filter card and the macro pad make one control for each visible spec")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;

    for (int filter = 1; filter <= 2; ++filter)
    {
        FilterCard card(FilterCard::Style::Shared, filter);
        card.setSize(tokens::canvas::filter1.width, tokens::canvas::filter1.height);
        checkCoverage(card, "Filter " + std::to_string(filter), false);
    }

    // The macro pad has five live knobs. The saved Macro N fields move to its advanced area.
    MacroPad pad;
    pad.setSize(600, pad.heightForWidth(600));
    auto documentControls = 0;
    for (const auto* spec : controlsInSection("Macros"))
    {
        const auto id = text(spec->schemaId);
        CAPTURE(id);
        auto* control = pad.control(id);
        REQUIRE(control != nullptr);
        ++documentControls;
        CHECK(shows(*control, pad) == !id.startsWith("Macro "));
    }
    CHECK(static_cast<int>(controlsOf(pad).size()) == documentControls + liveMacroCount);
    CHECK(pad.control("Macro 1")->getTitle() == "Saved Macro 1");
    CHECK(pad.control("Macro 4")->getTitle() == "Saved Macro X");
}

TEST_CASE("A filter card draws the response from its Cutoff value")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    FilterCard card(FilterCard::Style::Shared, 1);
    std::vector<ControlEvent> actions;
    card.setActionCallback([&actions](const ControlEvent& event) { actions.push_back(event); });
    card.setSize(tokens::canvas::filter1.width, tokens::canvas::filter1.height);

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
    CHECK(actions[0].id == "Filter 1 Cutoff");
}

TEST_CASE("Each source row and its expanded panel make one control for each visible spec of the source")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;

    for (int source = 1; source <= 6; ++source)
    {
        SourceCard row(source);
        SourcePanel panel(source);
        row.setSize(tokens::canvas::sourceRowWidth, tokens::canvas::sourceRowHeight);
        panel.setSize(tokens::canvas::synthCenter.width, tokens::canvas::synthCenter.height);
        CHECK(row.section() == "Source " + juce::String(source));
        // The row and the expanded Noise or read-only group both show the type and the noise fields, as EDITOR_UI.md
        // gives them. The previous and next arrows of the source filter both set its tone position.
        checkCoverage({ &row, &panel }, "Source " + std::to_string(source),
                      { "Type", "Noise Type", "Noise Width", "Noise Density", "Filter Tone Post Mode Enabled" },
                      // The ROUTING page owns the source sends.
                      { "to Filter 1 Mixer Gain", "to Filter 2 Mixer Gain", "to FX 1 Mixer Gain", "to FX 2 Mixer Gain",
                        "to Dry Mixer Gain" });
    }
}

TEST_CASE("A source row sends control events, content steps, and source clicks")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    SourceCard row(1);
    std::vector<SourceCardAction> actions;
    row.setActionCallback([&actions](const SourceCardAction& action) { actions.push_back(action); });
    SourceCardModel model;
    model.values = { { "Source 1 Type", 0.0 }, { "Source 1 Enabled", 1.0 } };
    model.contents = { "Basic Saw", "Digital", "Formant" };
    model.content = 1;
    row.setModel(model);
    row.setSize(tokens::canvas::sourceRowWidth, tokens::canvas::sourceRowHeight);

    auto* level = row.control("Source 1 Level");
    REQUIRE(level != nullptr);
    CHECK(level->keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    REQUIRE(actions.size() == 1);
    CHECK(std::get<ControlEvent>(actions[0]).id == "Source 1 Level");

    // The arrows step through the content list. The row sends the new index and keeps its own model.
    row.contentArrow(true).clicked();
    REQUIRE(actions.size() == 2);
    CHECK(std::get<ContentEvent>(actions[1]).source == 0);
    CHECK(std::get<ContentEvent>(actions[1]).content == 2);
    CHECK(row.content().model().value == doctest::Approx(1.0));

    // The badge and the row background select the source.
    REQUIRE(row.badge().onClick);
    row.badge().onClick();
    REQUIRE(actions.size() == 3);
    CHECK(std::get<SelectSource>(actions[2]).click == SourceClick::Badge);
    row.mouseDown(mouseEvent(row, { 2.0f, 2.0f }));
    REQUIRE(actions.size() == 4);
    CHECK(std::get<SelectSource>(actions[3]).click == SourceClick::Row);
    CHECK_FALSE(std::get<SelectSource>(actions[3]).poweredOff);

    // A powered-off row tells the owner to turn the source on.
    model.values["Source 1 Enabled"] = 0.0;
    row.setModel(model);
    row.mouseDown(mouseEvent(row, { 2.0f, 2.0f }));
    REQUIRE(actions.size() == 5);
    CHECK(std::get<SelectSource>(actions[4]).poweredOff);

    // A disabled row sends nothing.
    model.enabled = false;
    row.setModel(model);
    row.contentArrow(false).clicked();
    row.mouseDown(mouseEvent(row, { 2.0f, 2.0f }));
    CHECK(actions.size() == 5);
}

TEST_CASE("A Noise source row has no content arrows and no pitch controls")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    SourceCard row(6);
    SourceCardModel model;
    model.values = { { "Source 6 Type", 2.0 } };
    row.setModel(model);
    row.setSize(tokens::canvas::sourceRowWidth, tokens::canvas::sourceRowHeight);

    CHECK(row.kind() == SourceKind::Noise);
    CHECK(row.mirrored());
    CHECK_FALSE(row.contentArrow(false).isVisible());
    CHECK_FALSE(row.contentArrow(true).isVisible());
    CHECK_FALSE(row.content().getParentComponent()->isVisible());
    for (const auto* id : { "Source 6 Coarse", "Source 6 Fine", "Source 6 Pitch Keytracking Enabled" })
    {
        CAPTURE(id);
        REQUIRE(row.control(id) != nullptr);
        CHECK_FALSE(row.control(id)->isVisible());
    }
    for (const auto* id : { "Source 6 Noise Type", "Source 6 Noise Width", "Source 6 Noise Density" })
    {
        CAPTURE(id);
        REQUIRE(row.control(id) != nullptr);
        CHECK(row.control(id)->isVisible());
    }

    // The mirrored row reads Level, Pan, the waveform, Width, and Density from left to right.
    CHECK(row.control("Source 6 Level")->getX() < row.control("Source 6 Pan")->getX());
    CHECK(row.control("Source 6 Pan")->getX() < row.waveform().getX());
    CHECK(row.waveform().getRight() <= row.control("Source 6 Noise Width")->getX());
}

TEST_CASE("The macro pad shows descriptions and forwards document control events")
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

    // The VST3 proof covers the Randomise fields, so a key step to the next choice sends one document control event.
    auto* randomise = pad.control("Randomise 1");
    REQUIRE(randomise != nullptr);
    REQUIRE(controlModel(*randomise) != nullptr);
    CHECK_FALSE(controlModel(*randomise)->readOnly);
    randomise->keyPressed(juce::KeyPress(juce::KeyPress::downKey));
    REQUIRE(actions.size() == 1);
    CHECK(std::get<ControlEvent>(actions[0]).id == "Randomise 1");
    actions.clear();

    pad.advanced().disclosure().onClick();
    REQUIRE(actions.size() == 1);
    CHECK(std::get<AdvancedEvent>(actions[0]).id == "Macros");

    model.enabled = false;
    pad.setModel(model);
    CHECK_FALSE(pad.pad().model().enabled);
    CHECK_FALSE(pad.liveKnob(0).model().enabled);
}

TEST_CASE("A macro gesture sends live macro actions and no document action")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    MacroPad pad;
    std::vector<MacroPadAction> actions;
    pad.setActionCallback([&actions](const MacroPadAction& action) { actions.push_back(action); });

    MacroPadModel model;
    model.pad.id = "Macros XY";
    model.live.values = { 0.2, 0.0, 0.0, 0.3, 0.6 };
    pad.setModel(model);
    pad.setSize(600, pad.heightForWidth(600));

    const auto live = [&actions]
    {
        std::vector<MacroAction> result;
        for (const auto& action : actions)
        {
            CHECK_FALSE(std::holds_alternative<ControlEvent>(action));
            if (const auto* macro = std::get_if<MacroAction>(&action))
                result.push_back(*macro);
        }
        return result;
    };

    auto& first = pad.liveKnob(0);
    CHECK(first.getComponentID() == "Synth Macro 1");
    CHECK(first.model().label == "Macro 1");
    CHECK(first.model().valueText == "20%");

    // A knob drag sends a live Preview and a live Commit for Macro 1.
    auto* slider = dynamic_cast<juce::Slider*>(first.getChildComponent(0));
    REQUIRE(slider != nullptr);
    const auto centre = slider->getLocalBounds().getCentre().toFloat();
    slider->mouseDown(mouseEvent(*slider, centre));
    slider->mouseDrag(mouseEvent(*slider, centre.translated(0.0f, -11.0f), centre, true));
    slider->mouseUp(mouseEvent(*slider, centre.translated(0.0f, -11.0f), centre, true));
    auto sent = live();
    REQUIRE(sent.size() == 2);
    CHECK(sent[0].macro == 0);
    CHECK(sent[0].gesture == ControlGesture::Preview);
    CHECK(sent[0].gestureId != 0);
    CHECK(sent[0].value == doctest::Approx(0.3));
    CHECK(sent[1].gesture == ControlGesture::Commit);
    CHECK(sent[1].gestureId == sent[0].gestureId);
    CHECK(sent[1].value == doctest::Approx(0.3));

    // A pad step sends Macro X and Macro Y. The X and Y knobs follow the pad.
    actions.clear();
    CHECK(pad.pad().keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    sent = live();
    REQUIRE(sent.size() == 2);
    CHECK(sent[0].macro == 3);
    CHECK(sent[0].gestureId == 0);
    CHECK(sent[0].value == doctest::Approx(0.35));
    CHECK(sent[1].macro == 4);
    CHECK(sent[1].value == doctest::Approx(0.6));
    CHECK(pad.liveKnob(3).model().value == doctest::Approx(0.35));

    // A Macro Y key step moves the pad.
    actions.clear();
    CHECK(pad.liveKnob(4).keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    sent = live();
    REQUIRE(sent.size() == 1);
    CHECK(sent[0].macro == 4);
    CHECK(pad.pad().model().y == doctest::Approx(0.61));

    // Without the host, the live controls are disabled and send nothing.
    actions.clear();
    model.live.available = false;
    pad.setModel(model);
    CHECK_FALSE(pad.liveKnob(0).model().enabled);
    CHECK_FALSE(pad.pad().model().enabled);
    pad.liveKnob(0).keyPressed(juce::KeyPress(juce::KeyPress::upKey));
    pad.pad().keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
    CHECK(actions.empty());
    // The document controls stay available.
    REQUIRE(pad.control("Randomise 1") != nullptr);
    CHECK(pad.control("Randomise 1")->isEnabled());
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
    tile.keyboard().setSpaceKeyState([] { return false; });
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

TEST_CASE("Piano keytracking dims only the piano and shows its status when VST3 is not ready")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PianoKeytracking tile;
    std::vector<PianoKeytrackingAction> actions;
    tile.setActionCallback([&actions](const PianoKeytrackingAction& action) { actions.push_back(action); });

    PianoKeytrackingModel model;
    model.curves.push_back({ "Curve 1", "Curve 1", { { 0.0, 0.0 }, { 1.0, 1.0 } } });
    model.keyboard.id = "Keytracking Piano";
    model.pianoEnabled = false;
    model.pianoStatus = "Waiting for VST3...";
    tile.setModel(model);
    tile.setSize(1024, tile.heightForWidth(1024));

    REQUIRE(tile.graph(0) != nullptr);
    CHECK(tile.graph(0)->model().enabled);
    CHECK_FALSE(tile.keyboard().model().enabled);
    CHECK(tile.keyboard().model().statusCaption == "Waiting for VST3...");
    CHECK(tile.keyboard().getTooltip() == "Waiting for VST3...");
    CHECK(tile.keyboard().announcement().contains("Waiting for VST3..."));
    tile.keyboard().keyPressed(juce::KeyPress(juce::KeyPress::spaceKey));
    CHECK(tile.keyboard().gestureCount() == 0);
    CHECK(actions.empty());

    model.pianoEnabled = true;
    model.pianoStatus.clear();
    tile.setModel(model);
    CHECK(tile.keyboard().model().enabled);
    CHECK(tile.keyboard().model().statusCaption.isEmpty());
}

TEST_CASE("SourceCard offers only Wavetable and Noise when editable and keeps Sampler and Granular read-only")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    SourceCard card(1);

    auto typeBox = [&card]() -> ComboBox*
    {
        auto* clip = dynamic_cast<LabelClip*>(card.control("Source 1 Type"));
        return clip != nullptr ? dynamic_cast<ComboBox*>(&clip->control()) : nullptr;
    };

    SourceCardModel wavetable;
    wavetable.values = { { "Source 1 Type", 0.0 }, { "Source 1 Enabled", 1.0 } };
    wavetable.typeEditable = true;
    card.setModel(wavetable);
    REQUIRE(typeBox() != nullptr);
    CHECK_FALSE(typeBox()->model().readOnly);
    REQUIRE(typeBox()->choices().size() == 2);
    CHECK(typeBox()->choices()[0].label == "Wavetable");
    CHECK(typeBox()->choices()[1].label == "Noise");

    for (const double storedType : { 1.0, 3.0 })
    {
        SourceCardModel stored;
        stored.values = { { "Source 1 Type", storedType }, { "Source 1 Enabled", 1.0 } };
        stored.typeEditable = true;
        card.setModel(stored);
        REQUIRE(typeBox() != nullptr);
        CHECK(typeBox()->model().readOnly);
        CHECK(typeBox()->choices().size() == 4);
    }
}

