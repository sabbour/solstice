#include <doctest/doctest.h>

#include "components/CurveGraph.h"
#include "components/EnvelopeGraph.h"
#include "components/LfoGraph.h"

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
    REQUIRE(curve.nodes.size() == 4);
    const auto decay = curve.nodes[static_cast<std::size_t>(EnvelopeNode::Decay)].position;
    CHECK(near(decay, { 0.2, 0.6 }));

    const auto moved = envelopeWithNode(model, static_cast<int>(EnvelopeNode::Decay), { 0.175, 0.2 });
    CHECK(moved.decay == doctest::Approx(0.3));
    CHECK(moved.sustain == doctest::Approx(0.2));
    CHECK(moved.attack == model.attack);
    const auto next = envelopeCurve(moved);
    CHECK(next.nodes[static_cast<std::size_t>(EnvelopeNode::Sustain)].position.y == doctest::Approx(0.2));

    model.attackSlope = -1.0;
    const auto slow = envelopeCurve(model);
    CHECK(slow.trace[8].y == doctest::Approx (0.01).epsilon (0.01));
    model.attackSlope = 1.0;
    const auto fast = envelopeCurve(model);
    CHECK(fast.trace[8].y == doctest::Approx (0.99).epsilon (0.01));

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

TEST_CASE("An LFO phase node moves on X and sets the phase")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    LfoModel model;
    model.id = "LFO 1 Wave Shape";
    model.shape = LfoShape::RampUp;
    model.phase = 0.25;

    const auto curve = lfoCurve(model);
    REQUIRE(curve.nodes.size() == 1);
    CHECK(near(curve.nodes[0].position, { 0.25, 0.0 }));
    CHECK(lfoWithNode(model, 0, { 0.6, 0.9 }).phase == doctest::Approx(0.6));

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
