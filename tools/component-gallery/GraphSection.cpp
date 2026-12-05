#include "GallerySection.h"

#include "components/CurveGraph.h"
#include "components/EnvelopeGraph.h"
#include "components/LfoGraph.h"

#include <array>

namespace solstice::gallery
{
namespace
{
using ui::GraphPoint;

enum class GraphState
{
    Normal,
    Focus,
    Selected,
    Dragging,
    Disabled,
    ReadOnly,
    Empty
};

juce::String stateId(GraphState state)
{
    switch (state)
    {
        case GraphState::Normal:
            return "normal";
        case GraphState::Focus:
            return "focus";
        case GraphState::Selected:
            return "selected";
        case GraphState::Dragging:
            return "dragging";
        case GraphState::Disabled:
            return "disabled";
        case GraphState::ReadOnly:
            return "read-only";
        case GraphState::Empty:
            return "empty";
    }

    return {};
}

std::unique_ptr<StateCell> makeStateCell(GraphState state, std::unique_ptr<juce::Component> graph, std::function<int()> height)
{
    switch (state)
    {
        case GraphState::Focus:
            return std::make_unique<StateCell>(CellState::Focus, std::move(graph), std::move(height));
        case GraphState::Selected:
            return std::make_unique<StateCell>("Selected node", std::move(graph), std::move(height));
        case GraphState::Dragging:
            return std::make_unique<StateCell>("Dragging", std::move(graph), std::move(height));
        case GraphState::Disabled:
            return std::make_unique<StateCell>(CellState::Disabled, std::move(graph), std::move(height));
        case GraphState::ReadOnly:
            return std::make_unique<StateCell>(CellState::ReadOnly, std::move(graph), std::move(height));
        case GraphState::Empty:
            return std::make_unique<StateCell>("Empty", std::move(graph), std::move(height));
        case GraphState::Normal:
            break;
    }

    return std::make_unique<StateCell>(CellState::Normal, std::move(graph), std::move(height));
}

// The focus cell shows the first node selected, the same as a graph that gets the focus from Tab.
// The drag cell starts a drag through the graph-space gesture API, so the fixture needs no mouse.
void showState(ui::CurveGraph& graph, GraphState state, int node, GraphPoint dragTarget)
{
    if (state == GraphState::Focus)
        graph.selectNode(0);
    else if (state == GraphState::Selected)
        graph.selectNode(node);
    else if (state == GraphState::Dragging)
    {
        graph.beginDrag(node);
        graph.dragTo(dragTarget);
    }
}

// Each point can move only between its neighbours, so the curve keeps its X order.
ui::CurveModel pointCurve(juce::String id, const std::vector<GraphPoint>& points)
{
    ui::CurveModel model;
    model.id = std::move(id);
    model.label = "Keytracking curve";
    model.xLabels = { { 0.0, "C-2" }, { 0.5, "C3" }, { 1.0, "C8" } };
    model.yLabels = { { 0.0, "0.0" }, { 0.5, "0.5" }, { 1.0, "1.0" } };

    for (std::size_t index = 0; index < points.size(); ++index)
        model.nodes.push_back({ "Point " + juce::String(static_cast<int>(index) + 1),
                                points[index],
                                { index > 0 ? points[index - 1].x : 0.0, 0.0 },
                                { index + 1 < points.size() ? points[index + 1].x : 1.0, 1.0 } });

    return model;
}

std::vector<GraphPoint> nodePoints(const ui::CurveModel& model)
{
    std::vector<GraphPoint> points;
    for (const auto& node : model.nodes)
        points.push_back(node.position);
    return points;
}

// The gallery is the owner of each graph. It stores each committed node and sends the new model back.
std::unique_ptr<StateCell> curveCell(GraphState state)
{
    const std::vector<GraphPoint> points { { 0.0, 0.1 }, { 0.3, 0.25 }, { 0.65, 0.7 }, { 1.0, 0.85 } };
    auto model = pointCurve("graphs.curve." + stateId(state), state == GraphState::Empty ? std::vector<GraphPoint> {} : points);
    model.enabled = state != GraphState::Disabled;

    auto graph = std::make_unique<ui::CurveGraph>();
    auto* raw = graph.get();
    raw->setModel(model);
    raw->setEventCallback([raw](const ui::NodeEvent& event)
    {
        if (event.gesture != ui::ControlGesture::Commit)
            return;

        auto next = nodePoints(raw->model());
        next[static_cast<std::size_t>(event.node)] = event.position;
        raw->setModel(pointCurve(raw->model().id, next));
    });
    showState(*raw, state, 2, { 0.55, 0.45 });
    return makeStateCell(state, std::move(graph), [raw] { return raw->preferredHeight(); });
}

std::unique_ptr<StateCell> envelopeCell(GraphState state)
{
    ui::EnvelopeModel model;
    model.id = "graphs.envelope." + stateId(state);
    model.label = "Amp Envelope";
    model.attack = 0.3;
    model.decay = 0.6;
    model.sustain = 0.6;
    model.release = 0.7;
    model.decaySlope = -0.5;
    model.releaseSlope = -0.5;
    model.enabled = state != GraphState::Disabled;
    model.readOnly = state == GraphState::ReadOnly;

    auto graph = std::make_unique<ui::EnvelopeGraph>();
    auto* raw = graph.get();
    raw->setModel(model);
    raw->setEventCallback([raw](const ui::NodeEvent& event)
    {
        if (event.gesture == ui::ControlGesture::Commit)
            raw->setModel(ui::envelopeWithNode(raw->model(), event.node, event.position));
    });
    const auto decay = raw->graph().model().nodes[static_cast<std::size_t>(ui::EnvelopeNode::Decay)].position;
    showState(raw->graph(), state, static_cast<int>(ui::EnvelopeNode::Decay), { decay.x + 0.06, decay.y - 0.25 });
    return makeStateCell(state, std::move(graph), [raw] { return raw->preferredHeight(); });
}

std::unique_ptr<StateCell> lfoCell(GraphState state)
{
    ui::LfoModel model;
    model.id = "graphs.lfo." + stateId(state);
    model.label = "LFO 1";
    // Each cell shows another base shape. The selected cell shows a custom cycle.
    model.shape = state == GraphState::Dragging   ? ui::LfoShape::Sine
                : state == GraphState::Disabled ? ui::LfoShape::RampDown
                : state == GraphState::Empty    ? ui::LfoShape::None
                                                : ui::LfoShape::Triangle;
    if (state == GraphState::Selected)
        model.points = { { 0.0, 0.5 }, { 0.2, 0.95 }, { 0.5, 0.3 }, { 0.8, 0.7 }, { 1.0, 0.5 } };
    model.enabled = state != GraphState::Disabled;

    auto graph = std::make_unique<ui::LfoGraph>();
    auto* raw = graph.get();
    raw->setModel(model);
    raw->setEventCallback([raw](const ui::NodeEvent& event)
    {
        if (event.gesture == ui::ControlGesture::Commit)
            raw->setModel(ui::lfoWithNode(raw->model(), event.node, event.position));
    });
    showState(raw->graph(), state, state == GraphState::Selected ? 2 : 0, { 0.25, 0.0 });
    return makeStateCell(state, std::move(graph), [raw] { return raw->preferredHeight(); });
}

template <std::size_t Count>
std::unique_ptr<StateTile> makeTile(juce::String title,
                                    const std::array<GraphState, Count>& states,
                                    std::unique_ptr<StateCell> (*makeCell)(GraphState))
{
    auto tile = std::make_unique<StateTile>(std::move(title));

    for (const auto state : states)
        tile->addCell(makeCell(state));

    return tile;
}
} // namespace

std::unique_ptr<GallerySection> makeGraphSection()
{
    // An envelope always has a shape, so its tile shows the read-only state in place of the empty state.
    constexpr std::array withEmpty { GraphState::Normal,   GraphState::Focus,    GraphState::Selected,
                                     GraphState::Dragging, GraphState::Disabled, GraphState::Empty };
    constexpr std::array withReadOnly { GraphState::Normal,   GraphState::Focus,    GraphState::Selected,
                                        GraphState::Dragging, GraphState::Disabled, GraphState::ReadOnly };

    auto section = std::make_unique<TileSection>("Curve graphs");
    section->addTile(makeTile("Curve graph", withEmpty, &curveCell));
    section->addTile(makeTile("Envelope graph", withReadOnly, &envelopeCell));
    section->addTile(makeTile("LFO graph", withEmpty, &lfoCell));
    return section;
}
} // namespace solstice::gallery
