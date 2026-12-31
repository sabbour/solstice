#include "components/LfoGraph.h"

#include <algorithm>
#include <cmath>

namespace solstice::ui
{
namespace
{
// 128 samples keep each straight part under 2 px at the widest graph.
constexpr int cycleSamples { 128 };
// Equator2 draws two cycles of each base shape in the LFO preview.
constexpr int previewCycles { 2 };

// Graph Y 0 is an output of -1 and graph Y 1 is +1.
double toGraphY(double output)
{
    return (output + 1.0) * 0.5;
}

std::vector<GraphPoint> baseTrace(LfoShape shape, double phase)
{
    const auto at = [shape](double position) { return toGraphY(lfoShapeValue(shape, position)); };
    std::vector<GraphPoint> trace;

    // A jump gets two points at the same X, so the edge is vertical. The left value comes first.
    // The cycle wraps at X = phase. The square also jumps at the middle of its cycle.
    if (phase > 0.0 && phase < 1.0)
    {
        trace.push_back({ phase, at(1.0) });
        trace.push_back({ phase, at(0.0) });
    }

    if (shape == LfoShape::Square)
    {
        const auto middle = phase + 0.5 >= 1.0 ? phase - 0.5 : phase + 0.5;
        if (middle > 0.0 && middle < 1.0)
        {
            trace.push_back({ middle, at(0.25) });
            trace.push_back({ middle, at(0.5) });
        }
    }

    for (int index = 0; index <= cycleSamples; ++index)
    {
        const auto x = static_cast<double>(index) / cycleSamples;
        auto position = x - phase;
        if (position < 0.0)
            position += 1.0;
        // The last sample ends the cycle, so it uses the end value, not the start value.
        if (index == cycleSamples && position == 0.0)
            position = 1.0;
        trace.push_back({ x, at(position) });
    }

    // A stable sort keeps the jump points before a sample at the same X.
    std::stable_sort(trace.begin(), trace.end(), [](const GraphPoint& a, const GraphPoint& b) { return a.x < b.x; });
    return trace;
}
} // namespace

double lfoShapeValue(LfoShape shape, double position)
{
    switch (shape)
    {
        case LfoShape::Sine:
            return std::sin(juce::MathConstants<double>::twoPi * position);
        case LfoShape::Triangle:
            return 1.0 - 4.0 * std::abs(position - 0.5);
        case LfoShape::RampUp:
            return 2.0 * position - 1.0;
        case LfoShape::RampDown:
            return 1.0 - 2.0 * position;
        case LfoShape::Square:
            return position < 0.5 ? 1.0 : -1.0;
        case LfoShape::None:
            break;
    }

    return 0.0;
}

CurveModel lfoCurve(const LfoModel& model)
{
    CurveModel curve;
    curve.id = model.id;
    curve.label = model.label;
    curve.traceColour = tokens::colour::lfoTrace;
    curve.enabled = model.enabled;
    curve.readOnly = model.readOnly;
    curve.xLabels = { { 0.0, "0" }, { 0.5, "1" }, { 1.0, "2" } };
    curve.yLabels = { { 0.0, "-1.0" }, { 0.5, "0.0" }, { 1.0, "1.0" } };

    if (!model.points.empty())
    {
        // A point can move only between its neighbours, so the cycle keeps its X order.
        for (std::size_t index = 0; index < model.points.size(); ++index)
        {
            const auto low = index > 0 ? model.points[index - 1].x : 0.0;
            const auto high = index + 1 < model.points.size() ? model.points[index + 1].x : 1.0;
            curve.nodes.push_back({ "Point " + juce::String(static_cast<int>(index) + 1),
                                    model.points[index],
                                    { low, 0.0 },
                                    { high, 1.0 },
                                    true,
                                    true });
        }
        curve.xLabels = { { 0.0, "0" }, { 1.0, "1" } };
        return curve;
    }

    if (model.shape == LfoShape::None)
        return curve;

    const auto phase = juce::jlimit(0.0, 1.0, model.phase);
    const auto cycle = baseTrace(model.shape, phase);
    for (int repeat = 0; repeat < previewCycles; ++repeat)
        for (const auto& point : cycle)
            curve.trace.push_back({ (point.x + repeat) / previewCycles, point.y });
    // The node marks the phase in the first cycle.
    curve.nodes.push_back({ "Phase",
                            { phase / previewCycles, toGraphY(lfoShapeValue(model.shape, 0.0)) },
                            {},
                            { 1.0 / previewCycles, 1.0 },
                            true,
                            false });
    return curve;
}

LfoModel lfoWithNode(LfoModel model, int node, GraphPoint position)
{
    if (!model.points.empty())
    {
        if (node >= 0 && node < static_cast<int>(model.points.size()))
            model.points[static_cast<std::size_t>(node)] = { juce::jlimit(0.0, 1.0, position.x),
                                                             juce::jlimit(0.0, 1.0, position.y) };
        return model;
    }

    if (node == 0 && model.shape != LfoShape::None)
        model.phase = juce::jlimit(0.0, 1.0, position.x * previewCycles);

    return model;
}

LfoGraph::LfoGraph()
{
    graph_.setNodeMover([this](int node, GraphPoint position) { return lfoCurve(lfoWithNode(model_, node, position)); });
    addAndMakeVisible(graph_);
    setModel({});
}

void LfoGraph::setModel(LfoModel model)
{
    model_ = std::move(model);
    graph_.setModel(lfoCurve(model_));
    resized();
}

void LfoGraph::setEventCallback(NodeEventCallback callback)
{
    graph_.setEventCallback(std::move(callback));
}

int LfoGraph::preferredHeight() const
{
    return graph_.preferredHeight();
}

void LfoGraph::resized()
{
    graph_.setBounds(getLocalBounds());
}

std::unique_ptr<juce::AccessibilityHandler> LfoGraph::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::ignored);
}
} // namespace solstice::ui
