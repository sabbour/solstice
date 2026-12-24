#include <doctest/doctest.h>

#include "panels/ControlFactory.h"
#include "panels/EnvelopeEditor.h"
#include "panels/LfoEditor.h"
#include "panels/MathEditor.h"
#include "panels/ModulationEditor.h"

#include <map>
#include <set>
#include <string>
#include <vector>

namespace
{
using namespace solstice::ui;

const std::vector<std::string_view> envelopeSections { "Amp Envelope", "Envelope 2", "Envelope 3", "Envelope 4", "Envelope 5" };
const std::vector<std::string_view> lfoSections { "LFO 1", "LFO 2", "LFO 3", "LFO 4", "LFO 5", "Multi-mod 1", "Multi-mod 2" };
const std::vector<std::string_view> mathSections { "Math 1", "Math 2", "Math 3", "Math 4" };

// Collects each descendant whose component ID is a catalog schema ID.
void collectControls(juce::Component& parent, std::vector<juce::Component*>& found)
{
    for (auto* child : parent.getChildren())
    {
        if (findControl(child->getComponentID().toStdString()) != nullptr)
            found.push_back(child);
        collectControls(*child, found);
    }
}

std::vector<juce::Component*> controlsOf(juce::Component& editor)
{
    std::vector<juce::Component*> found;
    collectControls(editor, found);
    return found;
}

juce::Component* controlWithId(juce::Component& parent, const juce::String& id)
{
    for (auto* child : parent.getChildren())
    {
        if (child->getComponentID() == id)
            return child;
        if (auto* match = controlWithId(*child, id))
            return match;
    }
    return nullptr;
}

std::set<std::string> visibleSpecs(const std::vector<std::string_view>& sections)
{
    std::set<std::string> ids;
    for (const auto section : sections)
        for (const auto* spec : controlsInSection(section))
            if (spec->placement != ControlPlacement::Hidden)
                ids.insert(std::string(spec->schemaId));
    return ids;
}

void checkCoverage(juce::Component& editor, const std::vector<std::string_view>& sections)
{
    const auto expected = visibleSpecs(sections);
    REQUIRE_FALSE(expected.empty());
    std::map<std::string, int> counts;

    for (auto* control : controlsOf(editor))
    {
        const auto id = control->getComponentID().toStdString();
        CAPTURE(id);
        ++counts[id];
        const auto* spec = findControl(id);
        REQUIRE(spec != nullptr);
        CHECK(spec->placement != ControlPlacement::Hidden);
        REQUIRE(controlModel(*control) != nullptr);
        CHECK(controlModel(*control)->id == control->getComponentID());
    }

    std::set<std::string> found;
    for (const auto& [id, count] : counts)
    {
        CAPTURE(id);
        CHECK(count == 1);
        found.insert(id);
    }
    CHECK(found == expected);
}

std::vector<ControlEvent> controlEvents(const std::vector<EditorAction>& actions)
{
    std::vector<ControlEvent> events;
    for (const auto& action : actions)
        if (const auto* event = std::get_if<ControlEvent>(&action))
            events.push_back(*event);
    return events;
}

// A static test has no desktop window, so isShowing is always false. This walks the parents up to the root.
bool visibleIn(const juce::Component& component, const juce::Component& root)
{
    for (auto* current = &component; current != nullptr && current != &root; current = current->getParentComponent())
        if (!current->isVisible())
            return false;
    return true;
}
} // namespace

TEST_CASE("Each modulation composite makes one control for each visible spec in its sections")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;

    EnvelopeEditor envelope;
    checkCoverage(envelope, envelopeSections);
    LfoEditor lfo;
    checkCoverage(lfo, lfoSections);
    MathEditor math;
    checkCoverage(math, mathSections);
}

TEST_CASE("An instance editor shows one instance and puts the advanced controls under the primary controls")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    EnvelopeEditor editor;
    auto& tile = editor.editor();
    tile.setAdvancedOpen(true);

    for (const auto width : { 1024, 552 })
    {
        CAPTURE(width);
        editor.setSize(width, editor.heightForWidth(width));

        for (const auto instance : { 0, 2 })
        {
            editor.selectInstance(instance);
            const auto section = envelopeSections[static_cast<std::size_t>(instance)];
            auto primaryBottom = 0;
            auto advancedTop = tile.getHeight();
            auto advancedCount = 0;

            for (auto* control : controlsOf(editor))
            {
                const auto* spec = findControl(control->getComponentID().toStdString());
                REQUIRE(spec != nullptr);
                const auto shown = visibleIn(*control, tile);
                CHECK(shown == (spec->section == section));

                if (!shown)
                    continue;

                const auto bounds = tile.getLocalArea(control, control->getLocalBounds());
                CHECK(bounds.getWidth() > 0);
                CHECK(bounds.getBottom() <= tile.getHeight());
                if (spec->placement == ControlPlacement::Advanced)
                {
                    advancedTop = juce::jmin(advancedTop, bounds.getY());
                    ++advancedCount;
                }
                else
                {
                    primaryBottom = juce::jmax(primaryBottom, bounds.getBottom());
                }
            }

            CHECK(advancedCount > 0);
            CHECK(advancedTop >= primaryBottom);
            CHECK(advancedTop >= editor.graph().getBottom());
        }
    }
}

TEST_CASE("An instance editor keeps every instance inside the height from heightForWidth")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    LfoEditor editor;
    auto& tile = editor.editor();

    for (const auto width : { 1024, 552 })
    {
        CAPTURE(width);
        editor.selectInstance(0);
        editor.setSize(width, editor.heightForWidth(width));

        for (int instance = 0; instance < static_cast<int>(lfoSections.size()); ++instance)
        {
            CAPTURE(instance);
            editor.selectInstance(instance);
            CHECK(editor.getHeight() == editor.heightForWidth(width));

            for (auto* control : controlsOf(editor))
                if (visibleIn(*control, tile))
                    CHECK(tile.getLocalArea(control, control->getLocalBounds()).getBottom() <= tile.getHeight());
        }
    }
}

TEST_CASE("The instance selector and the advanced disclosure send their actions")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    EnvelopeEditor editor;
    editor.setSize(1024, editor.heightForWidth(1024));
    std::vector<EditorAction> actions;
    editor.setActionCallback([&actions](const EditorAction& action) { actions.push_back(action); });
    auto& tile = editor.editor();

    CHECK(tile.selector().keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    CHECK(editor.selectedInstance() == 1);
    REQUIRE(actions.size() == 1);
    const auto* select = std::get_if<SelectEvent>(&actions[0]);
    REQUIRE(select != nullptr);
    CHECK(select->id == "Envelope 2");
    CHECK(editor.graph().graph().getComponentID() == "Envelope 2");

    actions.clear();
    const auto closedHeight = editor.heightForWidth(1024);
    REQUIRE(tile.advanced(1).disclosure().onClick != nullptr);
    tile.advanced(1).disclosure().onClick();
    REQUIRE(actions.size() == 1);
    const auto* show = std::get_if<AdvancedEvent>(&actions[0]);
    REQUIRE(show != nullptr);
    CHECK(show->id == "Envelopes");
    CHECK(show->open);
    // One disclosure opens every instance, so a later selection keeps the same height.
    for (int instance = 0; instance < static_cast<int>(envelopeSections.size()); ++instance)
        CHECK(tile.advanced(instance).isOpen());
    CHECK(editor.heightForWidth(1024) > closedHeight);
}

TEST_CASE("Envelope controls and graph nodes send events with the schema ID")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    EnvelopeEditor editor;
    editor.setSize(1024, editor.heightForWidth(1024));
    std::vector<EditorAction> actions;
    editor.setActionCallback([&actions](const EditorAction& action) { actions.push_back(action); });

    auto* sustain = controlWithId(editor, "Amp Envelope Sustain");
    REQUIRE(sustain != nullptr);
    CHECK(sustain->keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    auto events = controlEvents(actions);
    REQUIRE(events.size() == 1);
    CHECK(events[0].id == "Amp Envelope Sustain");
    CHECK(events[0].gesture == ControlGesture::Commit);

    // The Amp Envelope fields are editable, so the Decay node sends Decay and Sustain.
    actions.clear();
    auto& graph = editor.graph().graph();
    CHECK(graph.getComponentID() == "Amp Envelope");
    graph.selectNode(static_cast<int>(EnvelopeNode::Decay));
    CHECK(graph.moveSelected(0.0, -0.1));
    events = controlEvents(actions);
    REQUIRE(events.size() == 2);
    CHECK(events[0].id == "Amp Envelope Decay");
    CHECK(events[1].id == "Amp Envelope Sustain");
    CHECK(events[1].gesture == ControlGesture::Commit);

    // The VST3 proof covers Envelope 2, so its Decay node also sends Decay and Sustain.
    actions.clear();
    editor.selectInstance(1);
    CHECK(graph.getComponentID() == "Envelope 2");
    // The Start node never moves, so it is read-only. ADS-R hides the pluck nodes.
    for (std::size_t node = static_cast<std::size_t>(EnvelopeNode::Attack); node < graph.model().nodes.size(); ++node)
        if (!graph.model().nodes[node].hidden)
            CHECK_FALSE(graph.model().nodes[node].readOnly);
    graph.selectNode(static_cast<int>(EnvelopeNode::Decay));
    CHECK(graph.moveSelected(0.0, -0.1));
    events = controlEvents(actions);
    REQUIRE(events.size() == 2);
    CHECK(events[0].id == "Envelope 2 Decay");
    CHECK(events[1].id == "Envelope 2 Sustain");

    // A bend handle sends only the slope field of its stage.
    actions.clear();
    graph.selectBend(static_cast<int>(EnvelopeNode::Attack));
    CHECK(graph.keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    events = controlEvents(actions);
    REQUIRE(events.size() == 1);
    CHECK(events[0].id == "Envelope 2 Decay Slope");
    CHECK(events[0].gesture == ControlGesture::Commit);
    CHECK(events[0].value > 0.0);
}

TEST_CASE("An envelope node moves only on the axis of an editable field and hides when a field is missing")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    EnvelopeEditor editor;
    editor.setSize(1024, editor.heightForWidth(1024));
    std::vector<EditorAction> actions;
    editor.setActionCallback([&actions](const EditorAction& action) { actions.push_back(action); });
    auto& graph = editor.graph().graph();

    // A field whose dependency does not hold is not editable. The Decay node then moves only on Y for Sustain.
    PanelModel model;
    FieldValue inactive { 0.5 };
    inactive.dependenciesHold = false;
    model.values["Amp Envelope Decay"] = inactive;
    editor.setModel(model);
    const auto& decay = graph.model().nodes[static_cast<std::size_t>(EnvelopeNode::Decay)];
    CHECK_FALSE(decay.readOnly);
    CHECK_FALSE(decay.movesX);
    CHECK(decay.movesY);
    graph.selectNode(static_cast<int>(EnvelopeNode::Decay));
    CHECK(graph.moveSelected(0.0, -0.1));
    auto events = controlEvents(actions);
    REQUIRE(events.size() == 1);
    CHECK(events[0].id == "Amp Envelope Sustain");

    // A missing field leaves no shape: the graph draws no trace and no node, and a node takes no move.
    actions.clear();
    FieldValue missing;
    missing.present = false;
    model.values["Amp Envelope Decay"] = missing;
    editor.setModel(model);
    CHECK(graph.model().trace.empty());
    for (const auto& node : graph.model().nodes)
        CHECK(node.hidden);
    CHECK(graph.selectedNode() == -1);
    graph.beginDrag(static_cast<int>(EnvelopeNode::Attack));
    CHECK(graph.draggedNode() == -1);
    CHECK(controlEvents(actions).empty());
}

TEST_CASE("The LFO graph draws no shape for a missing Wave Shape field")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    LfoEditor editor;
    CHECK_FALSE(editor.graph().model().trace.empty());

    PanelModel model;
    FieldValue missing;
    missing.present = false;
    model.values["LFO 1 Wave Shape"] = missing;
    editor.setModel(model);
    CHECK(editor.graph().model().trace.empty());
    CHECK(editor.graph().model().nodes.empty());
}

TEST_CASE("The modified marker follows the values")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    MathEditor editor;
    CHECK_FALSE(editor.editor().hasModifiedValue());
    CHECK_FALSE(editor.editor().isModified());

    PanelModel model;
    model.values["Math 3 Mode"] = 4.0;
    editor.setModel(model);
    CHECK(editor.editor().hasModifiedValue());
    CHECK(editor.editor().isModified());
    REQUIRE(controlModel(*controlWithId(editor, "Math 3 Mode")) != nullptr);
    CHECK(controlModel(*controlWithId(editor, "Math 3 Mode"))->value == 4.0);
}

TEST_CASE("The LFO graph shows the wave shape of the selected instance")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    CHECK(lfoShapeFromFixtureIndex(0) == LfoShape::Sine);
    CHECK(lfoShapeFromFixtureIndex(4) == LfoShape::Square);
    CHECK(lfoShapeFromFixtureIndex(5) == LfoShape::None);
    CHECK(lfoShapeFromFixtureIndex(-1) == LfoShape::None);

    LfoEditor editor;
    const auto* shape = findControl("LFO 1 Wave Shape");
    REQUIRE(shape != nullptr);
    LfoModel expected;
    expected.shape = lfoShapeFromFixtureIndex(juce::roundToInt(shape->fixtureValue));
    CHECK(editor.graph().model().trace.size() == lfoCurve(expected).trace.size());
    CHECK(editor.graph().model().nodes.empty());

    PanelModel model;
    model.values["LFO 1 Wave Shape"] = 0.0;
    editor.setModel(model);
    expected.shape = LfoShape::Sine;
    REQUIRE(editor.graph().model().trace.size() == lfoCurve(expected).trace.size());
    CHECK(editor.graph().model().trace[32] == lfoCurve(expected).trace[32]);

    editor.selectInstance(5);
    CHECK(editor.graph().getComponentID() == "Multi-mod 1");
    CHECK(editor.graph().model().trace.empty());
}

TEST_CASE("The modulation editor names each 5D curve and forwards curve and row events")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    ModulationEditor editor;
    editor.setModel(modulationFixture());
    editor.setSize(1024, editor.heightForWidth(1024));
    std::vector<EditorAction> actions;
    editor.setActionCallback([&actions](const EditorAction& action) { actions.push_back(action); });

    const std::vector<std::pair<MpeDimension, juce::String>> names {
        { MpeDimension::Strike, "Strike" }, { MpeDimension::Glide, "Glide" }, { MpeDimension::Slide, "Slide" },
        { MpeDimension::Press, "Press" },   { MpeDimension::Lift, "Lift" },
    };

    for (const auto& [dimension, name] : names)
    {
        CAPTURE(name);
        auto* graph = editor.curveGraph(dimension);
        REQUIRE(graph != nullptr);
        CHECK(graph->getTitle() == name);
        CHECK(graph->getParentComponent()->getTitle() == name);
        CHECK(graph->model().dimension == dimension);
        CHECK(graph->isVisible());
        CHECK(graph->getWidth() > 0);
    }

    auto* press = editor.curveGraph(MpeDimension::Press);
    press->selectNode(1);
    CHECK(press->moveSelected(0.0, 0.01));
    REQUIRE(actions.size() == 1);
    const auto* node = std::get_if<NodeEvent>(&actions[0]);
    REQUIRE(node != nullptr);
    CHECK(node->id == "modulation.press");
    CHECK(node->node == 1);
    CHECK(node->gesture == ControlGesture::Commit);

    actions.clear();
    auto* weight = controlWithId(editor, "modulation.connection1.weight");
    REQUIRE(weight != nullptr);
    CHECK(weight->keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    const auto events = controlEvents(actions);
    REQUIRE(events.size() == 1);
    CHECK(events[0].id == "modulation.connection1.weight");
    CHECK(events[0].gesture == ControlGesture::Commit);

    auto modified = modulationFixture();
    modified.modified = true;
    editor.setModel(modified);
    auto* curves = dynamic_cast<SectionTile*>(editor.getChildComponent(0));
    REQUIRE(curves != nullptr);
    CHECK(curves->isModified());
}
