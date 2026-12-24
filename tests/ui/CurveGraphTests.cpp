#include <doctest/doctest.h>

#include "components/CurveGraph.h"
#include "components/EnvelopeGraph.h"
#include "components/LfoGraph.h"

#include <cmath>
#include <vector>

namespace
{
using namespace solstice::ui;

CurveModel threeNodes()
{
    CurveModel model;
    model.id = "Test Curve";
    model.label = "Curve";
    model.nodes = { { "Low", { 0.0, 0.2 } }, { "Middle", { 0.5, 0.5 } }, { "High", { 1.0, 0.8 } } };
    return model;
}

struct Recorder
{
    std::vector<NodeEvent> events;

    NodeEventCallback callback()
    {
        return [this](const NodeEvent& event) { events.push_back(event); };
    }
};

juce::MouseEvent mouseEvent(juce::Component& component, juce::Point<float> position, juce::Point<float> downPosition)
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
             downPosition,
             now,
             1,
             position != downPosition };
}

juce::KeyPress key(int code, juce::ModifierKeys modifiers = {})
{
    return { code, modifiers, 0 };
}

bool near(GraphPoint a, GraphPoint b)
{
    return std::abs(a.x - b.x) < 1.0e-9 && std::abs(a.y - b.y) < 1.0e-9;
}
} // namespace

TEST_CASE("A read-only node takes the selection and no move, and a hidden node draws nothing")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    CurveGraph graph;
    Recorder recorder;
    auto model = threeNodes();
    model.nodes[1].readOnly = true;
    model.nodes[2].hidden = true;
    graph.setModel(model);
    graph.setEventCallback(recorder.callback());
    graph.setSize(240, graph.preferredHeight());

    // A press on the read-only node selects it and starts no drag.
    const auto middle = graph.toLocal({ 0.5, 0.5 });
    graph.mouseDown(mouseEvent(graph, middle, middle));
    graph.mouseDrag(mouseEvent(graph, middle.translated(20.0f, -20.0f), middle));
    graph.mouseUp(mouseEvent(graph, middle.translated(20.0f, -20.0f), middle));
    CHECK(graph.selectedNode() == 1);
    CHECK(graph.draggedNode() == -1);
    CHECK(graph.keyPressed(key(juce::KeyPress::upKey)));
    CHECK(graph.selectedNodeText().endsWith("read-only"));

    // The hidden node takes no press and no selection. Tab stops at the last shown node.
    const auto high = graph.toLocal({ 1.0, 0.8 });
    graph.mouseDown(mouseEvent(graph, high, high));
    CHECK(graph.selectedNode() == 1);
    CHECK_FALSE(graph.keyPressed(key(juce::KeyPress::tabKey)));
    graph.selectNode(2);
    CHECK(graph.selectedNode() == -1);
    graph.beginDrag(2);
    CHECK(graph.draggedNode() == -1);
    CHECK(recorder.events.empty());

    // The editable node still moves.
    graph.selectNode(0);
    CHECK(graph.keyPressed(key(juce::KeyPress::upKey)));
    REQUIRE(recorder.events.size() == 1);
    CHECK(recorder.events[0].node == 0);
}

TEST_CASE("A node drag sends previews and one commit on release")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    CurveGraph graph;
    Recorder recorder;
    graph.setModel(threeNodes());
    graph.setEventCallback(recorder.callback());
    graph.setSize(240, graph.preferredHeight());

    // A press off the node by a few pixels still grabs it, and the node keeps that offset.
    const auto start = graph.toLocal({ 0.5, 0.5 }).translated(3.0f, 2.0f);
    const auto target = graph.toLocal({ 0.7, 0.25 }).translated(3.0f, 2.0f);
    graph.mouseDown(mouseEvent(graph, start, start));
    CHECK(graph.draggedNode() == 1);
    CHECK(graph.selectedNode() == 1);

    graph.mouseDrag(mouseEvent(graph, (start + target) * 0.5f, start));
    graph.mouseDrag(mouseEvent(graph, target, start));
    graph.mouseUp(mouseEvent(graph, target, start));

    REQUIRE(recorder.events.size() == 3);
    CHECK(recorder.events[0].gesture == ControlGesture::Preview);
    CHECK(recorder.events[1].gesture == ControlGesture::Preview);
    CHECK(recorder.events[2].gesture == ControlGesture::Commit);
    CHECK(recorder.events[2].id == "Test Curve");
    CHECK(recorder.events[2].node == 1);
    CHECK(recorder.events[2].position.x == doctest::Approx(0.7).epsilon(0.01));
    CHECK(recorder.events[2].position.y == doctest::Approx(0.25).epsilon(0.01));
    CHECK(graph.draggedNode() == -1);
    // The graph does not store the committed position. The owner sends a new model.
    CHECK(graph.model().nodes[1].position == GraphPoint { 0.5, 0.5 });
}

TEST_CASE("A press away from each node starts no drag")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    CurveGraph graph;
    Recorder recorder;
    graph.setModel(threeNodes());
    graph.setEventCallback(recorder.callback());
    graph.setSize(240, graph.preferredHeight());

    const auto away = graph.toLocal({ 0.25, 0.9 });
    graph.mouseDown(mouseEvent(graph, away, away));
    graph.mouseDrag(mouseEvent(graph, away.translated(10.0f, 10.0f), away));
    graph.mouseUp(mouseEvent(graph, away.translated(10.0f, 10.0f), away));

    CHECK(graph.draggedNode() == -1);
    CHECK(recorder.events.empty());
}

TEST_CASE("Escape during a node drag sends Cancel and the release sends no commit")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    CurveGraph graph;
    Recorder recorder;
    graph.setModel(threeNodes());
    graph.setEventCallback(recorder.callback());

    graph.beginDrag(1);
    graph.dragTo({ 0.6, 0.9 });
    CHECK(graph.keyPressed(key(juce::KeyPress::escapeKey)));
    graph.dragTo({ 0.7, 0.9 });
    graph.endDrag();

    REQUIRE(recorder.events.size() == 2);
    CHECK(recorder.events[0].gesture == ControlGesture::Preview);
    CHECK(recorder.events[1].gesture == ControlGesture::Cancel);
    CHECK(recorder.events[1].position == GraphPoint { 0.5, 0.5 });
    CHECK_FALSE(graph.keyPressed(key(juce::KeyPress::escapeKey)));
}

TEST_CASE("A drag keeps the node inside its bounds")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    CurveGraph graph;
    Recorder recorder;
    auto model = threeNodes();
    model.nodes[1].minimum = { 0.4, 0.0 };
    model.nodes[1].maximum = { 0.6, 1.0 };
    graph.setModel(model);
    graph.setEventCallback(recorder.callback());

    graph.beginDrag(1);
    graph.dragTo({ 2.0, -1.0 });
    graph.endDrag();

    REQUIRE(recorder.events.size() == 2);
    CHECK(recorder.events[1].position == GraphPoint { 0.6, 0.0 });
}

TEST_CASE("Tab selects the next node and arrow keys move the selected node")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    CurveGraph graph;
    Recorder recorder;
    graph.setModel(threeNodes());
    graph.setEventCallback(recorder.callback());

    graph.focusGained(juce::Component::focusChangedByTabKey);
    CHECK(graph.selectedNode() == 0);
    CHECK(graph.keyPressed(key(juce::KeyPress::tabKey)));
    CHECK(graph.selectedNode() == 1);
    CHECK(graph.selectedNodeText() == "Middle: 0.5, 0.5");

    CHECK(graph.keyPressed(key(juce::KeyPress::rightKey)));
    CHECK(graph.keyPressed(key(juce::KeyPress::upKey, juce::ModifierKeys::shiftModifier)));
    REQUIRE(recorder.events.size() == 2);
    CHECK(recorder.events[0].gesture == ControlGesture::Commit);
    CHECK(recorder.events[0].node == 1);
    CHECK(near(recorder.events[0].position, { 0.51, 0.5 }));
    CHECK(near(recorder.events[1].position, { 0.5, 0.501 }));

    // At the last node, Tab moves the focus out of the graph. Shift+Tab goes back.
    CHECK(graph.keyPressed(key(juce::KeyPress::tabKey)));
    CHECK(graph.selectedNode() == 2);
    CHECK_FALSE(graph.keyPressed(key(juce::KeyPress::tabKey)));
    CHECK(graph.keyPressed(key(juce::KeyPress::tabKey, juce::ModifierKeys::shiftModifier)));
    CHECK(graph.selectedNode() == 1);
}

TEST_CASE("A bend handle drag previews the bend, sends one commit, and Escape cancels it")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    CurveGraph graph;
    Recorder recorder;
    auto model = threeNodes();
    model.bends = true;
    model.trace = { { 0.0, 0.2 }, { 1.0, 0.8 } };
    graph.setModel(model);
    graph.setEventCallback(recorder.callback());
    graph.setSize(400, graph.preferredHeight());

    // The handle sits at the middle of the first segment. A half-way value of 0.25 is a bend of 0.5.
    REQUIRE(graph.hasBendHandle(0));
    CHECK_FALSE(graph.hasBendHandle(2));
    CHECK(bendSegment(0.0, 1.0, 0.5, 0.5) == doctest::Approx(0.25));
    const auto handle = graph.bendHandlePosition(0);
    CHECK(graph.toGraph(handle).x == doctest::Approx(0.25).epsilon(0.01));
    CHECK(graph.toGraph(handle).y == doctest::Approx(0.35).epsilon(0.01));
    const auto target = graph.toLocal({ 0.25, 0.2 + 0.25 * 0.3 });
    graph.mouseDown(mouseEvent(graph, handle, handle));
    CHECK(graph.bendSelected());
    CHECK(graph.selectedNode() == 0);
    graph.mouseDrag(mouseEvent(graph, target, handle));
    // The handle follows the shown bend during the drag.
    CHECK(graph.bendHandlePosition(0).y == doctest::Approx(target.y).epsilon(0.02));
    graph.mouseUp(mouseEvent(graph, target, handle));

    REQUIRE(recorder.events.size() == 2);
    CHECK(recorder.events[0].gesture == ControlGesture::Preview);
    CHECK(recorder.events[1].gesture == ControlGesture::Commit);
    CHECK(recorder.events[1].change == NodeChange::Bend);
    CHECK(recorder.events[1].node == 0);
    CHECK(recorder.events[1].bend == doctest::Approx(0.5).epsilon(0.05));
    // The graph does not store the committed bend. The owner sends a new model.
    CHECK(graph.model().nodes[0].bend == 0.0);

    recorder.events.clear();
    graph.beginBendDrag(1);
    graph.bendTo(-2.0);
    CHECK(graph.selectedNodeText() == "Middle bend: -1");
    CHECK(graph.keyPressed(key(juce::KeyPress::escapeKey)));
    graph.endDrag();
    REQUIRE(recorder.events.size() == 2);
    CHECK(recorder.events[0].bend == -1.0);
    CHECK(recorder.events[1].gesture == ControlGesture::Cancel);
    CHECK(recorder.events[1].bend == 0.0);
}

TEST_CASE("Tab visits each bend handle, and keys change, reset, and divide the bent segment")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    CurveGraph graph;
    Recorder recorder;
    auto model = threeNodes();
    model.bends = true;
    model.editsNodes = true;
    model.nodes[1].bend = 0.5;
    graph.setModel(model);
    graph.setEventCallback(recorder.callback());

    graph.focusGained(juce::Component::focusChangedByTabKey);
    CHECK(graph.keyPressed(key(juce::KeyPress::tabKey)));
    CHECK((graph.selectedNode() == 0 && graph.bendSelected()));
    CHECK(graph.keyPressed(key(juce::KeyPress::tabKey)));
    CHECK((graph.selectedNode() == 1 && !graph.bendSelected()));
    CHECK(graph.keyPressed(key(juce::KeyPress::tabKey)));
    CHECK(graph.selectedNodeText() == "Middle bend: 0.5");
    CHECK(graph.keyPressed(key(juce::KeyPress::tabKey)));
    CHECK(graph.selectedNode() == 2);
    CHECK_FALSE(graph.keyPressed(key(juce::KeyPress::tabKey)));
    CHECK(graph.keyPressed(key(juce::KeyPress::tabKey, juce::ModifierKeys::shiftModifier)));
    CHECK((graph.selectedNode() == 1 && graph.bendSelected()));

    // On a rising segment, Up moves the handle up, so the bend goes down.
    CHECK(graph.keyPressed(key(juce::KeyPress::upKey)));
    CHECK(graph.keyPressed(key(juce::KeyPress::downKey, juce::ModifierKeys::shiftModifier)));
    CHECK(graph.keyPressed(key(juce::KeyPress::homeKey)));
    // Delete does not remove the node of a selected handle.
    CHECK(graph.keyPressed(key(juce::KeyPress::deleteKey)));
    CHECK(graph.keyPressed(key(juce::KeyPress::insertKey)));

    REQUIRE(recorder.events.size() == 4);
    CHECK(recorder.events[0].bend == doctest::Approx(0.45));
    CHECK(recorder.events[1].bend == doctest::Approx(0.51));
    CHECK(recorder.events[2].bend == 0.0);
    for (std::size_t index = 0; index < 3; ++index)
        CHECK((recorder.events[index].change == NodeChange::Bend && recorder.events[index].node == 1
               && recorder.events[index].gesture == ControlGesture::Commit));
    // Insert puts the new node on the bent line.
    CHECK(recorder.events[3].change == NodeChange::Add);
    CHECK(near(recorder.events[3].position, { 0.75, 0.5 + 0.25 * 0.3 }));

    // A graph without bends shows no handle.
    model.bends = false;
    graph.setModel(model);
    CHECK_FALSE(graph.bendSelected());
    CHECK_FALSE(graph.hasBendHandle(1));
}

TEST_CASE("The live marker sits on the shown bend, follows a bend drag, and a handle double click restores the line")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    CurveGraph graph;
    Recorder recorder;
    CurveModel model;
    model.id = "expression.PRESS0";
    model.expression = true;
    model.bends = true;
    model.editsNodes = true;
    model.nodes = { { "Point 1", { 0.0, 0.0 }, {}, { 1.0, 1.0 }, false, true, false, false, 0.5 },
                    { "Point 2", { 1.0, 1.0 }, {}, { 1.0, 1.0 }, false, true } };
    graph.setModel(model);
    graph.setEventCallback(recorder.callback());
    graph.setSize(400, graph.preferredHeight());

    CHECK_FALSE(graph.markerPoint());
    graph.setMarker(0.5);
    REQUIRE(graph.markerPoint());
    CHECK(graph.markerPoint()->y == doctest::Approx(0.7317073));
    graph.setMarker(1.5);
    CHECK(graph.markerPoint()->x == 1.0);
    graph.setMarker(0.5);

    // During a bend drag the marker follows the shown bend. A cancel shows the stored bend again.
    graph.beginBendDrag(0);
    graph.bendTo(-0.5);
    CHECK(graph.markerPoint()->y == doctest::Approx(0.2682927));
    graph.cancelDrag();
    graph.endDrag();
    CHECK(graph.markerPoint()->y == doctest::Approx(0.7317073));

    // A double click on the handle sends a zero bend. The owner model then gives 0.5 at input 0.5.
    recorder.events.clear();
    const auto handle = graph.bendHandlePosition(0);
    graph.mouseDoubleClick(mouseEvent(graph, handle, handle));
    REQUIRE(recorder.events.size() == 1);
    CHECK(recorder.events[0].change == NodeChange::Bend);
    CHECK(recorder.events[0].gesture == ControlGesture::Commit);
    CHECK(recorder.events[0].bend == 0.0);
    model.nodes[0].bend = recorder.events[0].bend;
    graph.setModel(model);
    CHECK(graph.markerPoint()->y == doctest::Approx(0.5));

    // Dragging up to the same height gives the same bend on a falling Expression segment.
    std::swap(model.nodes[0].position.y, model.nodes[1].position.y);
    graph.setModel(model);
    recorder.events.clear();
    const auto start = graph.bendHandlePosition(0);
    graph.mouseDown(mouseEvent(graph, start, start));
    graph.mouseDrag(mouseEvent(graph, handle, start));
    CHECK(graph.markerPoint()->y == doctest::Approx(0.7317073).epsilon(0.01));
    graph.mouseUp(mouseEvent(graph, handle, start));
    REQUIRE_FALSE(recorder.events.empty());
    CHECK(recorder.events.back().bend == doctest::Approx(0.5).epsilon(0.01));

    // At a vertical step the first point gives the output. The next segment starts at the last point.
    model.nodes = { { "Point 1", { 0.0, 0.0 } }, { "Point 2", { 0.5, 0.2 } }, { "Point 3", { 0.5, 0.8 } },
                    { "Point 4", { 1.0, 1.0 } } };
    graph.setModel(model);
    CHECK(graph.markerPoint()->y == doctest::Approx(0.2));
    graph.setMarker(0.75);
    CHECK(graph.markerPoint()->y == doctest::Approx(0.9));
    graph.setMarker(std::nullopt);
    CHECK_FALSE(graph.markerPoint());
}

TEST_CASE("A disabled or read-only graph sends no node event")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;

    for (const auto readOnly : { false, true })
    {
        CurveGraph graph;
        Recorder recorder;
        auto model = threeNodes();
        model.enabled = readOnly;
        model.readOnly = readOnly;
        graph.setModel(model);
        graph.setEventCallback(recorder.callback());

        graph.selectNode(1);
        CHECK(graph.keyPressed(key(juce::KeyPress::leftKey)));
        graph.beginDrag(1);
        graph.dragTo({ 0.2, 0.2 });
        graph.endDrag();

        CHECK(graph.draggedNode() == -1);
        CHECK(recorder.events.empty());
    }
}

TEST_CASE("A live trace update keeps the accessible graph value unchanged")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    CurveGraph graph;
    graph.setModel(threeNodes());
    graph.selectNode(1);
    const auto before = graph.selectedNodeText();
    const auto* handler = graph.getAccessibilityHandler();

    graph.setTrace({ { 0.0, 0.2 }, { 0.5, 0.9 }, { 1.0, 0.2 } });

    CHECK(graph.selectedNodeText() == before);
    CHECK(graph.model().nodes[1].position == GraphPoint { 0.5, 0.5 });
    CHECK(graph.getAccessibilityHandler() == handler);
}

TEST_CASE("An envelope node moves its stage values and the next nodes follow")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    EnvelopeModel model;
    model.id = "Amp Envelope";
    model.attack = 0.4;
    model.decay = 0.4;
    model.sustain = 0.6;
    model.release = 0.5;

    const auto curve = envelopeCurve(model);
    REQUIRE(curve.nodes.size() == 7);
    const auto decay = curve.nodes[static_cast<std::size_t>(EnvelopeNode::Decay)].position;
    CHECK(near(decay, { 0.2, 0.6 }));

    const auto moved = envelopeWithNode(model, static_cast<int>(EnvelopeNode::Decay), { 0.175, 0.2 });
    CHECK(moved.decay == doctest::Approx(0.3));
    CHECK(moved.sustain == doctest::Approx(0.2));
    CHECK(moved.attack == model.attack);
    const auto next = envelopeCurve(moved);
    CHECK(next.nodes[static_cast<std::size_t>(EnvelopeNode::Sustain)].position.y == doctest::Approx(0.2));

    // The attack bend is the negative slope, so slope -1 starts slowly and slope 1 rises fast.
    model.attackSlope = -1.0;
    const auto slow = envelopeCurve(model).nodes[static_cast<std::size_t>(EnvelopeNode::Start)].bend;
    CHECK(envelopeSegment(0.0, 1.0, 0.5, slow) == doctest::Approx(0.01).epsilon(0.01));
    model.attackSlope = 1.0;
    const auto fast = envelopeCurve(model).nodes[static_cast<std::size_t>(EnvelopeNode::Start)].bend;
    CHECK(envelopeSegment(0.0, 1.0, 0.5, fast) == doctest::Approx(0.99).epsilon(0.01));

    EnvelopeGraph graph;
    Recorder recorder;
    graph.setModel(model);
    graph.setEventCallback(recorder.callback());
    graph.graph().selectNode(static_cast<int>(EnvelopeNode::Attack));
    CHECK(graph.graph().selectedNodeText() == "Attack: 0.1");
    // The attack node moves only on X.
    CHECK(graph.graph().keyPressed(key(juce::KeyPress::upKey)));
    CHECK(recorder.events.empty());
    CHECK(graph.graph().keyPressed(key(juce::KeyPress::leftKey)));
    REQUIRE(recorder.events.size() == 1);
    CHECK(recorder.events[0].id == "Amp Envelope");
    CHECK(envelopeWithNode(model, recorder.events[0].node, recorder.events[0].position).attack
          == doctest::Approx(0.09 / 0.25));
}

TEST_CASE("Each envelope mode shows its own stages, labels, and release bend")
{
    EnvelopeModel model;
    model.attack = 0.4;
    model.decay = 0.4;
    model.sustain = 0.6;
    model.release = 0.5;
    model.pluckLevel = 0.5;
    model.pluckWidth = 0.5;
    model.releaseSlope = 0.3;

    const auto hidden = [](const CurveModel& curve, EnvelopeNode node)
    { return curve.nodes[static_cast<std::size_t>(node)].hidden; };
    const auto labels = [](const CurveModel& curve)
    {
        std::vector<juce::String> result;
        for (const auto& label : curve.xLabels)
            result.push_back(label.text);
        return result;
    };
    const auto at = [](const CurveModel& curve, EnvelopeNode node)
    { return curve.nodes[static_cast<std::size_t>(node)].position; };

    CHECK(envelopeMode(0.0) == EnvelopeMode::AdsR);
    CHECK(envelopeMode(1.0) == EnvelopeMode::Adr);
    CHECK(envelopeMode(2.0) == EnvelopeMode::AdAdr);
    CHECK(envelopeMode(3.0) == EnvelopeMode::AdsPr);
    CHECK(envelopeMode(7.0) == EnvelopeMode::AdsR);

    const auto adsr = envelopeCurve(model);
    CHECK_FALSE(hidden(adsr, EnvelopeNode::Sustain));
    CHECK(hidden(adsr, EnvelopeNode::Pluck));
    CHECK(hidden(adsr, EnvelopeNode::PluckEnd));
    CHECK(labels(adsr) == std::vector<juce::String> { "A", "D", "S", "R" });

    // ADR and ADADR have no held Sustain stage, so Release starts at the decay end and takes the release bend.
    for (const auto mode : { EnvelopeMode::Adr, EnvelopeMode::AdAdr })
    {
        model.mode = mode;
        const auto curve = envelopeCurve(model);
        CHECK(hidden(curve, EnvelopeNode::Sustain));
        CHECK(hidden(curve, EnvelopeNode::Pluck));
        CHECK(labels(curve) == std::vector<juce::String> { "A", "D", "R" });
        CHECK(near(at(curve, EnvelopeNode::Decay), { 0.4 / 3.0 + 0.4 / 3.0, 0.6 }));
        CHECK(at(curve, EnvelopeNode::Release).x == doctest::Approx(0.8 / 3.0 + 0.5 / 3.0));
        CHECK(curve.nodes[static_cast<std::size_t>(EnvelopeNode::Decay)].bend == doctest::Approx(0.3));
        CHECK(envelopeSlopeField(static_cast<int>(EnvelopeNode::Decay), mode) == "Release Slope");
        CHECK(envelopeWithBend(model, static_cast<int>(EnvelopeNode::Decay), -0.2).releaseSlope
              == doctest::Approx(-0.2));
        CHECK(envelopeWithNode(model, static_cast<int>(EnvelopeNode::Release), { 0.8 / 3.0 + 0.1, 0.0 }).release
              == doctest::Approx(0.3));
    }

    // ADS-PR rises from the sustain level toward full level by the pluck level, and falls back over the pluck width.
    model.mode = EnvelopeMode::AdsPr;
    const auto pluck = envelopeCurve(model);
    CHECK_FALSE(hidden(pluck, EnvelopeNode::Sustain));
    CHECK_FALSE(hidden(pluck, EnvelopeNode::Pluck));
    CHECK_FALSE(hidden(pluck, EnvelopeNode::PluckEnd));
    const auto sustainEnd = at(pluck, EnvelopeNode::Sustain);
    CHECK(near(sustainEnd, { 0.08 + 0.08 + 0.2, 0.6 }));
    CHECK(near(at(pluck, EnvelopeNode::Pluck), { sustainEnd.x + 0.05, 0.8 }));
    CHECK(near(at(pluck, EnvelopeNode::PluckEnd), { sustainEnd.x + 0.1, 0.6 }));
    CHECK(at(pluck, EnvelopeNode::Release).x == doctest::Approx(sustainEnd.x + 0.1 + 0.1));
    CHECK(pluck.nodes[static_cast<std::size_t>(EnvelopeNode::PluckEnd)].bend == doctest::Approx(0.3));
    CHECK(pluck.nodes[static_cast<std::size_t>(EnvelopeNode::Sustain)].fixedBend);
    CHECK(envelopeSlopeField(static_cast<int>(EnvelopeNode::PluckEnd), EnvelopeMode::AdsPr) == "Release Slope");
    CHECK(envelopeSlopeField(static_cast<int>(EnvelopeNode::Sustain), EnvelopeMode::AdsPr).empty());

    const auto moved = envelopeWithNode(model, static_cast<int>(EnvelopeNode::Pluck), { sustainEnd.x + 0.02, 0.9 });
    CHECK(moved.pluckWidth == doctest::Approx(0.2));
    CHECK(moved.pluckLevel == doctest::Approx(0.75));
    CHECK(moved.sustain == model.sustain);
}

TEST_CASE("An envelope bend handle changes only its slope, and reset and cancel restore it")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    EnvelopeModel model;
    model.id = "Amp Envelope";
    model.attack = 0.4;
    model.decay = 0.4;
    model.sustain = 0.6;
    model.release = 0.5;
    model.decaySlope = 0.3;
    EnvelopeGraph graph;
    Recorder recorder;
    graph.setModel(model);
    graph.setEventCallback(recorder.callback());
    graph.setSize(400, graph.preferredHeight());
    auto& curve = graph.graph();

    const auto start = static_cast<int>(EnvelopeNode::Start);
    const auto peak = static_cast<int>(EnvelopeNode::Attack);
    const auto sustainEnd = static_cast<int>(EnvelopeNode::Sustain);
    CHECK(curve.hasBendHandle(start));
    CHECK(curve.hasBendHandle(peak));
    CHECK(curve.hasBendHandle(sustainEnd));
    // The sustain plateau and the release end have no slope.
    CHECK_FALSE(curve.hasBendHandle(static_cast<int>(EnvelopeNode::Decay)));
    CHECK_FALSE(curve.hasBendHandle(static_cast<int>(EnvelopeNode::Release)));
    CHECK(envelopeSlopeField(start) == "Attack Slope");
    CHECK(envelopeSlopeField(peak) == "Decay Slope");
    CHECK(envelopeSlopeField(sustainEnd) == "Release Slope");
    CHECK(envelopeSlopeField(static_cast<int>(EnvelopeNode::Decay)).empty());

    // A drag of the attack handle above the straight line gives a fast rise: a positive Attack Slope.
    const auto handle = curve.bendHandlePosition(start);
    const auto target = curve.toLocal({ 0.05, 0.9 });
    curve.mouseDown(mouseEvent(curve, handle, handle));
    curve.mouseDrag(mouseEvent(curve, { handle.x, target.y }, handle));
    curve.mouseUp(mouseEvent(curve, { handle.x, target.y }, handle));
    REQUIRE(recorder.events.size() == 2);
    CHECK(recorder.events[1].change == NodeChange::Bend);
    CHECK(recorder.events[1].gesture == ControlGesture::Commit);
    const auto bent = envelopeWithBend(model, recorder.events[1].node, recorder.events[1].bend);
    CHECK(bent.attackSlope > 0.3);
    // The bend changes no other value of the envelope.
    CHECK(bent.attack == model.attack);
    CHECK(bent.decay == model.decay);
    CHECK(bent.sustain == model.sustain);
    CHECK(bent.release == model.release);
    CHECK(bent.decaySlope == model.decaySlope);
    CHECK(bent.releaseSlope == model.releaseSlope);
    graph.setModel(bent);
    CHECK(curve.bendHandlePosition(start).y < handle.y);

    // Escape during a drag sends Cancel with the stored decay bend.
    recorder.events.clear();
    curve.beginBendDrag(peak);
    curve.bendTo(-0.8);
    CHECK(curve.keyPressed(key(juce::KeyPress::escapeKey)));
    curve.endDrag();
    REQUIRE(recorder.events.size() == 2);
    CHECK(recorder.events[1].gesture == ControlGesture::Cancel);
    CHECK(envelopeWithBend(bent, peak, recorder.events[1].bend).decaySlope == doctest::Approx(0.3));

    // Home on the selected release handle resets only the release slope.
    recorder.events.clear();
    auto curved = bent;
    curved.releaseSlope = -0.4;
    graph.setModel(curved);
    curve.selectBend(sustainEnd);
    CHECK(curve.keyPressed(key(juce::KeyPress::homeKey)));
    REQUIRE(recorder.events.size() == 1);
    const auto reset = envelopeWithBend(curved, recorder.events[0].node, recorder.events[0].bend);
    CHECK(reset.releaseSlope == 0.0);
    CHECK(reset.attackSlope == curved.attackSlope);
    CHECK(reset.decaySlope == curved.decaySlope);

    // A read-only slope and a zero-time stage give no handle.
    curved.attackSlopeAccess = EnvelopeAccess::ReadOnly;
    curved.decay = 0.0;
    graph.setModel(curved);
    CHECK_FALSE(curve.hasBendHandle(start));
    CHECK_FALSE(curve.hasBendHandle(peak));
    CHECK(curve.hasBendHandle(sustainEnd));
    // An incomplete envelope has no handle.
    curved.complete = false;
    graph.setModel(curved);
    CHECK_FALSE(curve.hasBendHandle(sustainEnd));
}

TEST_CASE("An envelope stage bends with the Equator2 handle position and drag scale")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    EnvelopeModel model;
    model.id = "Amp Envelope";
    model.attack = 0.4;
    model.decay = 0.4;
    model.sustain = 0.4;
    model.release = 0.5;
    model.decaySlope = 0.3;
    EnvelopeGraph graph;
    Recorder recorder;
    graph.setModel(model);
    graph.setEventCallback(recorder.callback());
    graph.setSize(400, graph.preferredHeight());
    auto& curve = graph.graph();
    const auto nodes = envelopeCurve(model).nodes;
    const auto start = static_cast<int>(EnvelopeNode::Start);
    const auto peak = static_cast<int>(EnvelopeNode::Attack);
    const auto at = [&](int node) { return nodes[static_cast<std::size_t>(node)].position; };
    const auto height = curve.toLocal({ 0.0, 0.0 }).y - curve.toLocal({ 0.0, 1.0 }).y;

    // A straight stage keeps its handle at the time midpoint.
    CHECK(curve.toGraph(curve.bendHandlePosition(start)).x
          == doctest::Approx((at(start).x + at(peak).x) * 0.5).epsilon(0.01));

    // A press over the decay stage away from its handle, then a move up by 1/10 of the plot, adds 0.2 slope.
    const auto press = curve.toLocal({ at(peak).x + (at(peak + 1).x - at(peak).x) * 0.2, 0.05 });
    const juce::Point<float> up { press.x, press.y - height * 0.1f };
    curve.mouseDown(mouseEvent(curve, press, press));
    curve.mouseDrag(mouseEvent(curve, up, press));
    curve.mouseUp(mouseEvent(curve, up, press));
    REQUIRE(recorder.events.size() == 2);
    CHECK(recorder.events[1].node == peak);
    CHECK(envelopeWithBend(model, peak, recorder.events[1].bend).decaySlope == doctest::Approx(0.5).epsilon(0.01));

    // The same move on the rising attack stage also raises its curve: a positive Attack Slope.
    recorder.events.clear();
    const auto handle = curve.bendHandlePosition(start);
    const juce::Point<float> raised { handle.x, handle.y - height * 0.1f };
    curve.mouseDown(mouseEvent(curve, handle, handle));
    curve.mouseDrag(mouseEvent(curve, raised, handle));
    curve.mouseUp(mouseEvent(curve, raised, handle));
    REQUIRE(recorder.events.size() == 2);
    CHECK(envelopeWithBend(model, start, recorder.events[1].bend).attackSlope == doctest::Approx(0.2).epsilon(0.01));

    // At full decay slope the handle sits at the middle of the curve length, near the late drop.
    model.decaySlope = 1.0;
    graph.setModel(model);
    const auto bent = curve.toGraph(curve.bendHandlePosition(peak));
    const auto fraction = (bent.x - at(peak).x) / (at(peak + 1).x - at(peak).x);
    CHECK(fraction > 0.75);
    CHECK(fraction < 0.9);
    CHECK(bent.y == doctest::Approx(envelopeSegment(at(peak).y, at(peak + 1).y, fraction, 1.0)).epsilon(0.01));
}

TEST_CASE("An LFO preview shows two cycles with the Equator2 start phase")
{
    const auto valueAt = [](const CurveModel& curve, double x)
    {
        const auto point = std::find_if(curve.trace.begin(), curve.trace.end(),
                                        [x](const GraphPoint& p) { return std::abs(p.x - x) < 1.0e-9; });
        REQUIRE(point != curve.trace.end());
        return point->y;
    };

    LfoModel model;
    model.shape = LfoShape::Triangle;
    auto curve = lfoCurve(model);
    CHECK(valueAt(curve, 0.0) == doctest::Approx(0.0));
    CHECK(valueAt(curve, 0.25) == doctest::Approx(1.0));
    CHECK(valueAt(curve, 0.5) == doctest::Approx(0.0));
    CHECK(valueAt(curve, 0.75) == doctest::Approx(1.0));
    CHECK(valueAt(curve, 1.0) == doctest::Approx(0.0));

    model.shape = LfoShape::Sine;
    curve = lfoCurve(model);
    CHECK(valueAt(curve, 0.0) == doctest::Approx(0.5));
    CHECK(valueAt(curve, 0.125) == doctest::Approx(1.0));
    CHECK(valueAt(curve, 0.625) == doctest::Approx(1.0));
    CHECK(valueAt(curve, 0.875) == doctest::Approx(0.0));
}

TEST_CASE("An LFO phase node moves on X and sets the phase")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    LfoModel model;
    model.id = "LFO 1 Wave Shape";
    model.shape = LfoShape::RampUp;
    model.phase = 0.25;

    const auto curve = lfoCurve(model);
    REQUIRE(curve.nodes.size() == 1);
    CHECK(near(curve.nodes[0].position, { 0.125, 0.0 }));
    CHECK(lfoWithNode(model, 0, { 0.3, 0.9 }).phase == doctest::Approx(0.6));

    // The ramp jumps at the phase. The trace has a vertical edge there.
    auto jumps = 0;
    for (std::size_t index = 1; index < curve.trace.size(); ++index)
        jumps += curve.trace[index].x == curve.trace[index - 1].x ? 1 : 0;
    CHECK(jumps >= 1);

    model.shape = LfoShape::None;
    CHECK(lfoCurve(model).trace.empty());
    CHECK(lfoCurve(model).nodes.empty());

    model.points = { { 0.0, 0.5 }, { 0.5, 1.0 }, { 1.0, 0.5 } };
    const auto custom = lfoCurve(model);
    REQUIRE(custom.nodes.size() == 3);
    CHECK(custom.nodes[1].minimum.x == 0.0);
    CHECK(custom.nodes[1].maximum.x == 1.0);
    CHECK(lfoWithNode(model, 1, { 0.4, 0.2 }).points[1] == GraphPoint { 0.4, 0.2 });
}
