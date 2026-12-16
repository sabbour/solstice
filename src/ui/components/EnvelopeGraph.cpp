#include "components/EnvelopeGraph.h"

#include <cmath>

namespace solstice::ui
{
namespace
{
// Attack, decay, and release each use up to 1/4 of the width at their maximum time.
// The sustain segment has a fixed width, so the sustain node stays visible at zero times.
constexpr double stageWidth { 0.25 };
constexpr double sustainWidth { 0.25 };
// Each slope segment uses this count of straight parts. More parts give no visible change at the graph size.
constexpr int segmentParts { 16 };

double unit(double value)
{
    return juce::jlimit(0.0, 1.0, value);
}

// Bends the progress of a segment with the same curve as the audio engine.
double bend(double t, double slope)
{
    const auto rate = 10.0 * juce::jlimit(-1.0, 1.0, slope);
    return std::abs(rate) <= 1.0e-12
        ? t
        : std::expm1(rate * t) / std::expm1(rate);
}

void addSegment(std::vector<GraphPoint>& trace, GraphPoint from, GraphPoint to, double slope)
{
    for (int part = 1; part <= segmentParts; ++part)
    {
        const auto t = static_cast<double>(part) / segmentParts;
        trace.push_back({ from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * bend(t, slope) });
    }
}

struct Corners
{
    GraphPoint peak;
    GraphPoint decayEnd;
    GraphPoint sustainEnd;
    GraphPoint releaseEnd;
};

Corners corners(const EnvelopeModel& model)
{
    const auto sustain = unit(model.sustain);
    const auto peakX = unit(model.attack) * stageWidth;
    const auto decayX = peakX + unit(model.decay) * stageWidth;
    const auto sustainX = decayX + sustainWidth;
    return { { peakX, 1.0 },
             { decayX, sustain },
             { sustainX, sustain },
             { sustainX + unit(model.release) * stageWidth, 0.0 } };
}

CurveNode node(juce::String label, GraphPoint position, GraphPoint minimum, GraphPoint maximum, bool movesX, bool movesY)
{
    return { std::move(label), position, minimum, maximum, movesX, movesY };
}
} // namespace

CurveModel envelopeCurve(const EnvelopeModel& model)
{
    const auto c = corners(model);
    CurveModel curve;
    curve.id = model.id;
    curve.label = model.label;
    curve.enabled = model.enabled;
    curve.readOnly = model.readOnly;
    curve.fillUnderTrace = true;

    curve.trace.push_back({ 0.0, 0.0 });
    addSegment(curve.trace, { 0.0, 0.0 }, c.peak, -model.attackSlope);
    addSegment(curve.trace, c.peak, c.decayEnd, model.decaySlope);
    curve.trace.push_back(c.sustainEnd);
    addSegment(curve.trace, c.sustainEnd, c.releaseEnd, model.releaseSlope);

    const auto editable = [](EnvelopeAccess access) { return access == EnvelopeAccess::Editable; };
    const auto attack = editable(model.attackAccess);
    const auto decay = editable(model.decayAccess);
    const auto sustain = editable(model.sustainAccess);
    const auto release = editable(model.releaseAccess);

    // Each node can move only inside its own stage, so the stages keep their order.
    curve.nodes = {
        node("Attack", c.peak, { 0.0, 1.0 }, { stageWidth, 1.0 }, true, false),
        node("Decay", c.decayEnd, { c.peak.x, 0.0 }, { c.peak.x + stageWidth, 1.0 }, decay, sustain),
        node("Sustain", c.sustainEnd, { c.sustainEnd.x, 0.0 }, { c.sustainEnd.x, 1.0 }, false, true),
        node("Release", c.releaseEnd, { c.sustainEnd.x, 0.0 }, { c.sustainEnd.x + stageWidth, 0.0 }, true, false),
    };
    curve.nodes[static_cast<std::size_t>(EnvelopeNode::Attack)].readOnly = !attack;
    curve.nodes[static_cast<std::size_t>(EnvelopeNode::Decay)].readOnly = !decay && !sustain;
    curve.nodes[static_cast<std::size_t>(EnvelopeNode::Sustain)].readOnly = !sustain;
    curve.nodes[static_cast<std::size_t>(EnvelopeNode::Release)].readOnly = !release;

    if (!model.complete)
    {
        // Each node position depends on the earlier stages, so a missing value leaves no true shape to draw.
        curve.trace.clear();
        curve.xLabels.clear();
        for (auto& item : curve.nodes)
            item.hidden = true;
    }

    // Each stage letter is at the centre of its segment.
    curve.xLabels = { { c.peak.x * 0.5, "A" },
                      { (c.peak.x + c.decayEnd.x) * 0.5, "D" },
                      { (c.decayEnd.x + c.sustainEnd.x) * 0.5, "S" },
                      { (c.sustainEnd.x + c.releaseEnd.x) * 0.5, "R" } };
    return curve;
}

EnvelopeModel envelopeWithNode(EnvelopeModel model, int node, GraphPoint position)
{
    const auto c = corners(model);

    switch (node)
    {
        case static_cast<int>(EnvelopeNode::Attack):
            model.attack = unit(position.x / stageWidth);
            break;
        case static_cast<int>(EnvelopeNode::Decay):
            model.decay = unit((position.x - c.peak.x) / stageWidth);
            model.sustain = unit(position.y);
            break;
        case static_cast<int>(EnvelopeNode::Sustain):
            model.sustain = unit(position.y);
            break;
        case static_cast<int>(EnvelopeNode::Release):
            model.release = unit((position.x - c.sustainEnd.x) / stageWidth);
            break;
        default:
            break;
    }

    return model;
}

EnvelopeGraph::EnvelopeGraph()
{
    // During a drag the graph shows the full envelope for the moved node, so the other nodes follow.
    graph_.setNodeMover([this](int node, GraphPoint position)
                        { return envelopeCurve(envelopeWithNode(model_, node, position)); });
    addAndMakeVisible(graph_);
    setModel({});
}

void EnvelopeGraph::setModel(EnvelopeModel model)
{
    model_ = std::move(model);
    graph_.setModel(envelopeCurve(model_));
    resized();
}

void EnvelopeGraph::setEventCallback(NodeEventCallback callback)
{
    graph_.setEventCallback(std::move(callback));
}

int EnvelopeGraph::preferredHeight() const
{
    return graph_.preferredHeight();
}

void EnvelopeGraph::resized()
{
    graph_.setBounds(getLocalBounds());
}

std::unique_ptr<juce::AccessibilityHandler> EnvelopeGraph::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::ignored);
}
} // namespace solstice::ui
