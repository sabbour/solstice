#include "components/EnvelopeGraph.h"

#include <cmath>

namespace solstice::ui
{
namespace
{
double unit(double value)
{
    return juce::jlimit(0.0, 1.0, value);
}

double slope(double value)
{
    return juce::jlimit(-1.0, 1.0, value);
}

bool holds(EnvelopeMode mode)
{
    return mode == EnvelopeMode::AdsR || mode == EnvelopeMode::AdsPr;
}

// Each timed stage uses up to this part of the width at its maximum time. The sustain segment has a fixed width, so
// the sustain node stays visible at zero times. ADR and ADADR have no sustain segment, so their three stages get a
// third each. ADS-PR adds the pluck stage, so its five parts get a fifth each.
struct Widths
{
    double stage;
    double sustain;
};

Widths widths(EnvelopeMode mode)
{
    if (!holds(mode))
        return { 1.0 / 3.0, 0.0 };
    if (mode == EnvelopeMode::AdsPr)
        return { 0.2, 0.2 };
    return { 0.25, 0.25 };
}

struct Corners
{
    GraphPoint peak;
    GraphPoint decayEnd;
    GraphPoint sustainEnd;
    GraphPoint pluckPeak;
    GraphPoint pluckEnd;
    GraphPoint releaseEnd;
};

// In ADR and ADADR, the sustain, pluck, and release start corners are at the decay end. Outside ADS-PR, the pluck
// corners are at the sustain end.
Corners corners(const EnvelopeModel& model)
{
    const auto width = widths(model.mode);
    const auto sustain = unit(model.sustain);
    const GraphPoint peak { unit(model.attack) * width.stage, 1.0 };
    const GraphPoint decayEnd { peak.x + unit(model.decay) * width.stage, sustain };
    const GraphPoint sustainEnd { decayEnd.x + width.sustain, sustain };
    auto pluckPeak = sustainEnd;
    auto pluckEnd = sustainEnd;

    if (model.mode == EnvelopeMode::AdsPr)
    {
        // The engine moves the pluck peak from the sustain level toward full level by the pluck level.
        const auto pluckWidth = unit(model.pluckWidth) * width.stage;
        pluckPeak = { sustainEnd.x + pluckWidth * 0.5, sustain + (1.0 - sustain) * unit(model.pluckLevel) };
        pluckEnd = { sustainEnd.x + pluckWidth, sustain };
    }

    return { peak, decayEnd, sustainEnd, pluckPeak, pluckEnd,
             { pluckEnd.x + unit(model.release) * width.stage, 0.0 } };
}

CurveNode node(juce::String label, GraphPoint position, GraphPoint minimum, GraphPoint maximum, bool movesX, bool movesY)
{
    return { std::move(label), position, minimum, maximum, movesX, movesY };
}

CurveNode& at(CurveModel& curve, EnvelopeNode node)
{
    return curve.nodes[static_cast<std::size_t>(node)];
}
} // namespace

EnvelopeMode envelopeMode(double raw) noexcept
{
    if (raw == 1.0)
        return EnvelopeMode::Adr;
    if (raw == 2.0)
        return EnvelopeMode::AdAdr;
    if (raw == 3.0)
        return EnvelopeMode::AdsPr;
    return EnvelopeMode::AdsR;
}

CurveModel envelopeCurve(const EnvelopeModel& model)
{
    const auto c = corners(model);
    const auto stage = widths(model.mode).stage;
    const auto hold = holds(model.mode);
    const auto pluck = model.mode == EnvelopeMode::AdsPr;
    CurveModel curve;
    curve.id = model.id;
    curve.label = model.label;
    curve.enabled = model.enabled;
    curve.readOnly = model.readOnly;
    curve.fillUnderTrace = true;
    curve.bends = true;
    curve.envelope = true;
    curve.traceColour = tokens::colour::envelopeTrace;

    const auto editable = [](EnvelopeAccess access) { return access == EnvelopeAccess::Editable; };
    const auto attack = editable(model.attackAccess);
    const auto decay = editable(model.decayAccess);
    const auto sustain = editable(model.sustainAccess);
    const auto release = editable(model.releaseAccess);
    const auto pluckLevel = editable(model.pluckLevelAccess) && c.sustainEnd.y < 1.0;
    const auto pluckWidth = editable(model.pluckWidthAccess);

    // Each node can move only inside its own stage, so the stages keep their order.
    curve.nodes = {
        node("Start", { 0.0, 0.0 }, { 0.0, 0.0 }, { 0.0, 0.0 }, false, false),
        node("Attack", c.peak, { 0.0, 1.0 }, { stage, 1.0 }, true, false),
        node("Decay", c.decayEnd, { c.peak.x, 0.0 }, { c.peak.x + stage, 1.0 }, decay, sustain),
        node("Sustain", c.sustainEnd, { c.sustainEnd.x, 0.0 }, { c.sustainEnd.x, 1.0 }, false, true),
        node("Pluck", c.pluckPeak, { c.sustainEnd.x, c.sustainEnd.y }, { c.sustainEnd.x + stage * 0.5, 1.0 }, pluckWidth,
             pluckLevel),
        node("Pluck End", c.pluckEnd, c.pluckEnd, c.pluckEnd, false, false),
        node("Release", c.releaseEnd, { c.pluckEnd.x, 0.0 }, { c.pluckEnd.x + stage, 0.0 }, true, false),
    };
    auto& start = at(curve, EnvelopeNode::Start);
    auto& peak = at(curve, EnvelopeNode::Attack);
    auto& decayEnd = at(curve, EnvelopeNode::Decay);
    auto& sustainEnd = at(curve, EnvelopeNode::Sustain);
    auto& pluckPeak = at(curve, EnvelopeNode::Pluck);
    auto& pluckEnd = at(curve, EnvelopeNode::PluckEnd);
    start.readOnly = true;
    peak.readOnly = !attack;
    decayEnd.readOnly = !decay && !sustain;
    sustainEnd.readOnly = !sustain;
    pluckPeak.readOnly = !pluckLevel && !pluckWidth;
    pluckEnd.readOnly = true;
    at(curve, EnvelopeNode::Release).readOnly = !release;

    // A rise bends the other way from a fall, so the attack bend is the negative slope. The release bend is on the
    // node where Release starts. The sustain and pluck segments have no slope field.
    const auto releaseFrom = !hold ? EnvelopeNode::Decay : pluck ? EnvelopeNode::PluckEnd : EnvelopeNode::Sustain;
    start.bend = -slope(model.attackSlope);
    peak.bend = slope(model.decaySlope);
    start.fixedBend = !editable(model.attackSlopeAccess);
    peak.fixedBend = !editable(model.decaySlopeAccess);
    for (auto& item : curve.nodes)
        if (&item != &start && &item != &peak)
            item.fixedBend = true;
    at(curve, releaseFrom).bend = slope(model.releaseSlope);
    at(curve, releaseFrom).fixedBend = !editable(model.releaseSlopeAccess);

    sustainEnd.hidden = !hold;
    pluckPeak.hidden = !pluck;
    pluckEnd.hidden = !pluck;

    if (!model.complete)
    {
        // Each node position depends on the earlier stages, so a missing value leaves no true shape to draw.
        for (auto& item : curve.nodes)
            item.hidden = true;
    }

    // Each stage letter is at the centre of its segment.
    curve.xLabels = { { c.peak.x * 0.5, "A" }, { (c.peak.x + c.decayEnd.x) * 0.5, "D" } };
    if (hold)
        curve.xLabels.push_back({ (c.decayEnd.x + c.sustainEnd.x) * 0.5, "S" });
    curve.xLabels.push_back({ (c.pluckEnd.x + c.releaseEnd.x) * 0.5, "R" });
    return curve;
}

EnvelopeModel envelopeWithNode(EnvelopeModel model, int node, GraphPoint position)
{
    const auto c = corners(model);
    const auto stage = widths(model.mode).stage;

    switch (node)
    {
        case static_cast<int>(EnvelopeNode::Attack):
            model.attack = unit(position.x / stage);
            break;
        case static_cast<int>(EnvelopeNode::Decay):
            model.decay = unit((position.x - c.peak.x) / stage);
            model.sustain = unit(position.y);
            break;
        case static_cast<int>(EnvelopeNode::Sustain):
            model.sustain = unit(position.y);
            break;
        case static_cast<int>(EnvelopeNode::Pluck):
            model.pluckWidth = unit((position.x - c.sustainEnd.x) * 2.0 / stage);
            if (c.sustainEnd.y < 1.0)
                model.pluckLevel = unit((position.y - c.sustainEnd.y) / (1.0 - c.sustainEnd.y));
            break;
        case static_cast<int>(EnvelopeNode::Release):
            model.release = unit((position.x - c.pluckEnd.x) / stage);
            break;
        default:
            break;
    }

    return model;
}

std::string_view envelopeSlopeField(int node, EnvelopeMode mode) noexcept
{
    const auto releaseFrom = !holds(mode)                 ? EnvelopeNode::Decay
                             : mode == EnvelopeMode::AdsPr ? EnvelopeNode::PluckEnd
                                                           : EnvelopeNode::Sustain;

    if (node == static_cast<int>(EnvelopeNode::Start))
        return "Attack Slope";
    if (node == static_cast<int>(EnvelopeNode::Attack))
        return "Decay Slope";
    if (node == static_cast<int>(releaseFrom))
        return "Release Slope";
    return {};
}

EnvelopeModel envelopeWithBend(EnvelopeModel model, int node, double bend)
{
    const auto field = envelopeSlopeField(node, model.mode);

    if (field == "Attack Slope")
        model.attackSlope = -slope(bend);
    else if (field == "Decay Slope")
        model.decaySlope = slope(bend);
    else if (field == "Release Slope")
        model.releaseSlope = slope(bend);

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
