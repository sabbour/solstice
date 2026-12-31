#include "components/CurveGraph.h"
#include "ExpressionBend.h"

#include "components/ValueControl.h"
#include "theme/SolsticeTheme.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace solstice::ui
{
namespace
{
// Arrow keys move a node by 1/100 of the graph. Shift gives 1/1000. ValueControl uses the same ratio for a 0 to 1 range.
constexpr double nodeStep { 0.01 };
constexpr double fineNodeStep { 0.001 };
constexpr double bendStep { 0.05 };
constexpr double fineBendStep { 0.01 };
// A bent segment without a trace is drawn with this many straight pieces.
constexpr int bendPieces { 24 };

double limitBend(double bend)
{
    // Three decimals keep the preset text short. The engine cannot hear a smaller change.
    return juce::jlimit(-1.0, 1.0, std::round(bend * 1000.0) / 1000.0);
}

int nextShown(const CurveModel& model, int from, int direction)
{
    for (auto node = from + direction; node >= 0 && node < static_cast<int>(model.nodes.size()); node += direction)
        if (!model.nodes[static_cast<std::size_t>(node)].hidden)
            return node;

    return -1;
}

double segment(const CurveModel& model, const CurveNode& from, double to, double fraction)
{
    const auto bend = model.bends ? from.bend : 0.0;
    if (model.envelope)
        return envelopeSegment(from.position.y, to, fraction, bend);
    return model.expression ? preset::expressionSegment(from.position.y, to, fraction, bend)
                            : bendSegment(from.position.y, to, fraction, bend);
}

// Returns the stage fraction of the Equator2 bend handle: the middle of the curve length. The length is measured
// with the stage time and the stage change both scaled to 1.
double envelopeHandleFraction(double from, double to, double bend)
{
    if (std::abs(to - from) < 1.0e-9 || bend == 0.0)
        return 0.5;

    constexpr int pieces { 64 };
    std::array<double, pieces + 1> length {};
    auto last = 0.0;

    for (auto piece = 1; piece <= pieces; ++piece)
    {
        const auto fraction = static_cast<double>(piece) / pieces;
        const auto progress = (envelopeSegment(from, to, fraction, bend) - from) / (to - from);
        length[static_cast<std::size_t>(piece)] = length[static_cast<std::size_t>(piece - 1)]
                                                  + std::hypot(1.0 / pieces, progress - last);
        last = progress;
    }

    const auto half = length.back() * 0.5;
    auto piece = 1;
    while (length[static_cast<std::size_t>(piece)] < half)
        ++piece;

    const auto before = length[static_cast<std::size_t>(piece - 1)];
    const auto within = (half - before) / (length[static_cast<std::size_t>(piece)] - before);
    return (piece - 1 + within) / pieces;
}

// Returns the graph point of the bend handle of a segment, or nothing if the segment has no width.
std::optional<GraphPoint> handlePoint(const CurveModel& model, int node)
{
    if (!model.bends || node < 0 || node >= static_cast<int>(model.nodes.size()))
        return std::nullopt;

    const auto& from = model.nodes[static_cast<std::size_t>(node)];
    const auto next = nextShown(model, node, 1);

    if (from.hidden || from.fixedBend || next < 0)
        return std::nullopt;

    const auto& to = model.nodes[static_cast<std::size_t>(next)].position;

    if (to.x <= from.position.x)
        return std::nullopt;

    const auto fraction = model.envelope ? envelopeHandleFraction(from.position.y, to.y, from.bend) : 0.5;
    return GraphPoint { from.position.x + fraction * (to.x - from.position.x), segment(model, from, to.y, fraction) };
}

std::vector<GraphPoint> lineOf(const CurveModel& model)
{
    if (!model.trace.empty())
        return model.trace;

    std::vector<GraphPoint> points;
    for (std::size_t index = 0; index < model.nodes.size(); ++index)
    {
        const auto& node = model.nodes[index];
        if (node.hidden)
            continue;

        points.push_back(node.position);
        const auto next = nextShown(model, static_cast<int>(index), 1);

        if (!model.bends || node.bend == 0.0 || next < 0)
            continue;

        const auto& to = model.nodes[static_cast<std::size_t>(next)].position;

        if (to.x <= node.position.x)
            continue;

        for (auto piece = 1; piece < bendPieces; ++piece)
        {
            const auto fraction = static_cast<double>(piece) / bendPieces;
            points.push_back({ node.position.x + fraction * (to.x - node.position.x),
                               segment(model, node, to.y, fraction) });
        }
    }
    return points;
}

int axisWidth(const CurveModel& model)
{
    return model.yLabels.empty() ? 0 : tokens::space::xl;
}

int labelRowHeight(const CurveModel& model)
{
    return model.xLabels.empty() ? 0 : tokens::space::xs + tokens::type::caption.lineHeight;
}

juce::Rectangle<float> wellBounds(const juce::Component& graph, const CurveModel& model)
{
    // The well fills the height over the label row, so a measured graph rectangle shows its full well.
    return graph.getLocalBounds()
        .withTrimmedLeft(axisWidth(model))
        .withTrimmedBottom(labelRowHeight(model))
        .toFloat();
}

// A quarter grid stays fixed when the labels move, for example the envelope stage letters.
constexpr std::array<double, 3> gridPositions { 0.25, 0.5, 0.75 };

class NodeValue final : public juce::AccessibilityTextValueInterface
{
public:
    explicit NodeValue(const CurveGraph& graph) : graph_(graph) {}

    // The keyboard moves nodes. A client cannot type a node position.
    bool isReadOnly() const override { return true; }
    juce::String getCurrentValueAsString() const override { return graph_.selectedNodeText(); }
    void setValueAsString(const juce::String&) override {}

private:
    const CurveGraph& graph_;
};
} // namespace

bool operator==(const GraphPoint& a, const GraphPoint& b) noexcept
{
    return a.x == b.x && a.y == b.y;
}

bool operator!=(const GraphPoint& a, const GraphPoint& b) noexcept
{
    return !(a == b);
}

GraphPoint limitNode(const CurveNode& node, GraphPoint position)
{
    const auto limit = [](double value, double minimum, double maximum)
    {
        const auto low = juce::jlimit(0.0, 1.0, minimum);
        return juce::jlimit(low, juce::jmax(low, juce::jlimit(0.0, 1.0, maximum)), value);
    };

    return { node.movesX ? limit(position.x, node.minimum.x, node.maximum.x) : node.position.x,
             node.movesY ? limit(position.y, node.minimum.y, node.maximum.y) : node.position.y };
}

double bendSegment(double from, double to, double fraction, double bend) noexcept
{
    const auto at = std::clamp(fraction, 0.0, 1.0);
    // The sound engine uses the same power: pow(fraction, 2 ^ (2 * bend)).
    return from + std::pow(at, std::exp2(2.0 * std::clamp(bend, -1.0, 1.0))) * (to - from);
}

double envelopeSegment(double from, double to, double fraction, double bend) noexcept
{
    const auto at = std::clamp(fraction, 0.0, 1.0);
    const auto rate = 10.0 * std::clamp(bend, -1.0, 1.0);
    const auto progress = std::abs(rate) <= 1.0e-12 ? at : std::expm1(rate * at) / std::expm1(rate);
    return from + progress * (to - from);
}

CurveGraph::CurveGraph()
{
    setWantsKeyboardFocus(true);
    setModel({});
}

void CurveGraph::setModel(CurveModel model)
{
    model_ = std::move(model);
    const auto count = static_cast<int>(model_.nodes.size());

    if (drag_.node >= count)
        drag_ = {};

    if (selected_ >= count || (selected_ >= 0 && model_.nodes[static_cast<std::size_t>(selected_)].hidden))
        selected_ = -1;

    if (selectedBend_ && !hasBendHandle(selected_))
        selectedBend_ = false;

    if (drag_.bend && !hasBendHandle(drag_.node))
        drag_ = {};

    sync();
}

void CurveGraph::setTrace(std::vector<GraphPoint> trace)
{
    model_.trace = std::move(trace);
    repaint();
}

void CurveGraph::setMarker(std::optional<double> input)
{
    if (input)
        input = juce::jlimit(0.0, 1.0, *input);
    if (input == marker_)
        return;
    marker_ = input;
    repaint();
}

std::optional<GraphPoint> CurveGraph::markerPoint() const
{
    if (!marker_)
        return std::nullopt;
    const auto shown = shownModel();
    const auto x = *marker_;
    auto from = nextShown(shown, -1, 1);
    if (from < 0 || nextShown(shown, from, 1) < 0)
        return std::nullopt;
    if (x <= shown.nodes[static_cast<std::size_t>(from)].position.x)
        return GraphPoint { x, shown.nodes[static_cast<std::size_t>(from)].position.y };
    // The first segment that reaches the input gives the output, so a vertical step gives its first point.
    for (auto to = nextShown(shown, from, 1); to >= 0; from = to, to = nextShown(shown, to, 1))
    {
        const auto& start = shown.nodes[static_cast<std::size_t>(from)];
        const auto& end = shown.nodes[static_cast<std::size_t>(to)].position;
        if (end.x <= start.position.x || x > end.x)
            continue;
        const auto fraction = (x - start.position.x) / (end.x - start.position.x);
        return GraphPoint { x, segment(shown, start, end.y, fraction) };
    }
    return GraphPoint { x, shown.nodes[static_cast<std::size_t>(from)].position.y };
}

void CurveGraph::setEventCallback(NodeEventCallback callback)
{
    callback_ = std::move(callback);
}

void CurveGraph::setNodeMover(NodeMover mover)
{
    mover_ = std::move(mover);
    repaint();
}

int CurveGraph::preferredHeight() const
{
    return tokens::size::graphHeight + labelRowHeight(model_);
}

bool CurveGraph::acceptsInput() const noexcept
{
    return model_.enabled && !model_.readOnly;
}

bool CurveGraph::nodeAcceptsInput(int node) const noexcept
{
    if (!acceptsInput() || node < 0 || node >= static_cast<int>(model_.nodes.size()))
        return false;

    const auto& item = model_.nodes[static_cast<std::size_t>(node)];
    return !item.readOnly && !item.hidden;
}

void CurveGraph::selectNode(int node)
{
    const auto exists = node >= 0 && node < static_cast<int>(model_.nodes.size());
    const auto next = exists && !model_.nodes[static_cast<std::size_t>(node)].hidden ? node : -1;

    if (next == selected_ && !selectedBend_)
        return;

    selected_ = next;
    selectedBend_ = false;
    repaint();
    announce();
}

void CurveGraph::selectBend(int node)
{
    if (!hasBendHandle(node))
    {
        selectNode(-1);
        return;
    }

    if (node == selected_ && selectedBend_)
        return;

    selected_ = node;
    selectedBend_ = true;
    repaint();
    announce();
}

bool CurveGraph::hasBendHandle(int node) const noexcept
{
    // The bend belongs to the segment, so a read-only end node keeps the bend handle of its segment.
    return acceptsInput() && handlePoint(model_, node).has_value();
}

juce::Point<float> CurveGraph::bendHandlePosition(int node) const
{
    const auto point = handlePoint(shownModel(), node);
    return point ? toLocal(*point) : juce::Point<float> {};
}

void CurveGraph::beginBendDrag(int node)
{
    if (!hasBendHandle(node))
        return;

    const auto start = *handlePoint(model_, node);
    const auto bend = model_.nodes[static_cast<std::size_t>(node)].bend;
    drag_ = { node, false, start, start, {} };
    drag_.bend = true;
    drag_.startBend = bend;
    drag_.shownBend = bend;
    selectBend(node);
    repaint();
}

void CurveGraph::bendTo(double bend)
{
    if (drag_.node < 0 || drag_.closed || !drag_.bend)
        return;

    const auto next = limitBend(bend);

    if (next == drag_.shownBend)
        return;

    drag_.shownBend = next;
    repaint();
    sendBend(drag_.node, ControlGesture::Preview, next);
}

bool CurveGraph::setSelectedBend(double bend)
{
    if (selected_ < 0 || !selectedBend_)
        return false;

    if (drag_.node >= 0 || !hasBendHandle(selected_))
        return true;

    const auto next = limitBend(bend);

    if (next != model_.nodes[static_cast<std::size_t>(selected_)].bend)
        sendBend(selected_, ControlGesture::Commit, next);

    return true;
}

void CurveGraph::beginDrag(int node)
{
    if (!nodeAcceptsInput(node))
        return;

    const auto start = model_.nodes[static_cast<std::size_t>(node)].position;
    drag_ = { node, false, start, start, {} };
    selectNode(node);
    repaint();
}

void CurveGraph::dragTo(GraphPoint position)
{
    if (drag_.node < 0 || drag_.closed || drag_.bend)
        return;

    const auto next = limitNode(model_.nodes[static_cast<std::size_t>(drag_.node)], position);

    if (next == drag_.shown)
        return;

    drag_.shown = next;
    repaint();
    send(drag_.node, ControlGesture::Preview, next);
}

void CurveGraph::endDrag()
{
    if (drag_.node < 0)
        return;

    // Clear the drag before the callback, so a new model from the owner shows at once.
    const auto ended = drag_;
    drag_ = {};
    repaint();

    if (!ended.closed && ended.bend && ended.shownBend != ended.startBend)
        sendBend(ended.node, ControlGesture::Commit, ended.shownBend);
    else if (!ended.closed && !ended.bend && ended.shown != ended.start)
        send(ended.node, ControlGesture::Commit, ended.shown);

    announce();
}

bool CurveGraph::cancelDrag()
{
    if (drag_.node < 0 || drag_.closed)
        return false;

    // The drag stays active but closed, so the release after Escape sends no Commit.
    drag_.closed = true;
    drag_.shown = drag_.start;
    drag_.shownBend = drag_.startBend;
    repaint();

    if (drag_.bend)
        sendBend(drag_.node, ControlGesture::Cancel, drag_.startBend);
    else
        send(drag_.node, ControlGesture::Cancel, drag_.start);
    return true;
}

bool CurveGraph::moveSelected(double dx, double dy)
{
    if (selected_ < 0)
        return false;

    if (drag_.node >= 0 || selectedBend_ || !nodeAcceptsInput(selected_))
        return true;

    const auto& node = model_.nodes[static_cast<std::size_t>(selected_)];
    const auto next = limitNode(node, { node.position.x + dx, node.position.y + dy });

    if (next != node.position)
        send(selected_, ControlGesture::Commit, next);

    return true;
}

juce::Rectangle<float> CurveGraph::plotBounds() const
{
    // Inset by half a selected node and the outline, so a node at an edge stays inside the well.
    return wellBounds(*this, model_).reduced(tokens::size::thumbDiameter * 0.5f + tokens::size::hairline);
}

juce::Point<float> CurveGraph::toLocal(GraphPoint point) const
{
    const auto plot = plotBounds();
    // Graph Y goes up. Pixel Y goes down.
    return { plot.getX() + static_cast<float>(point.x) * plot.getWidth(),
             plot.getBottom() - static_cast<float>(point.y) * plot.getHeight() };
}

GraphPoint CurveGraph::toGraph(juce::Point<float> position) const
{
    const auto plot = plotBounds();

    if (plot.getWidth() <= 0.0f || plot.getHeight() <= 0.0f)
        return {};

    return { static_cast<double>((position.x - plot.getX()) / plot.getWidth()),
             static_cast<double>((plot.getBottom() - position.y) / plot.getHeight()) };
}

juce::String CurveGraph::selectedNodeText() const
{
    if (selected_ < 0)
        return {};

    const auto& node = model_.nodes[static_cast<std::size_t>(selected_)];

    if (selectedBend_)
    {
        const auto bend = drag_.bend && drag_.node == selected_ ? drag_.shownBend : node.bend;
        return node.label + " bend: " + formatValue(bend, 2);
    }

    const auto position = drag_.node == selected_ && !drag_.bend ? drag_.shown : node.position;
    juce::StringArray values;

    // A node that moves on one axis announces only that axis.
    if (node.movesX || !node.movesY)
        values.add(formatValue(position.x, 2));
    if (node.movesY)
        values.add(formatValue(position.y, 2));

    return node.label + ": " + values.joinIntoString(", ") + (node.readOnly ? ", read-only" : "");
}

CurveModel CurveGraph::shownModel() const
{
    if (drag_.node < 0)
        return model_;

    if (drag_.bend)
    {
        // The trace shows the committed curve. During a bend drag the graph draws the bent segments.
        auto shown = model_;
        shown.trace.clear();
        shown.nodes[static_cast<std::size_t>(drag_.node)].bend = drag_.shownBend;
        return shown;
    }

    auto shown = mover_ ? mover_(drag_.node, drag_.shown) : model_;

    if (!mover_)
        shown.nodes[static_cast<std::size_t>(drag_.node)].position = drag_.shown;
    if (shown.bends)
        shown.trace.clear();
    return shown;
}

int CurveGraph::bendHandleAt(juce::Point<float> position) const
{
    auto best = -1;
    auto bestDistance = tokens::size::graphNodeHitRadius;

    for (auto node = 0; node < static_cast<int>(model_.nodes.size()); ++node)
    {
        if (!hasBendHandle(node))
            continue;

        const auto distance = toLocal(*handlePoint(model_, node)).getDistanceFrom(position);

        if (distance <= bestDistance)
        {
            best = node;
            bestDistance = distance;
        }
    }

    return best;
}

void CurveGraph::sendBend(int node, ControlGesture gesture, double bend)
{
    if (callback_ && hasBendHandle(node))
        callback_({ model_.id, node, gesture, model_.nodes[static_cast<std::size_t>(node)].position, NodeChange::Bend, bend });

    announce();
}

int CurveGraph::nodeAt(juce::Point<float> position) const
{
    auto best = -1;
    auto bestDistance = tokens::size::graphNodeHitRadius;

    // The nearest node wins, so close nodes stay reachable.
    for (std::size_t index = 0; index < model_.nodes.size(); ++index)
    {
        if (model_.nodes[index].hidden)
            continue;

        const auto distance = toLocal(model_.nodes[index].position).getDistanceFrom(position);

        if (distance <= bestDistance)
        {
            best = static_cast<int>(index);
            bestDistance = distance;
        }
    }

    return best;
}

int CurveGraph::nextShownNode(int from, int direction) const
{
    for (auto node = from + direction; node >= 0 && node < static_cast<int>(model_.nodes.size()); node += direction)
        if (!model_.nodes[static_cast<std::size_t>(node)].hidden)
            return node;

    return -1;
}

void CurveGraph::send(int node, ControlGesture gesture, GraphPoint position)
{
    if (callback_ && nodeAcceptsInput(node))
        callback_({ model_.id, node, gesture, position });

    announce();
}

void CurveGraph::sync()
{
    setComponentID(model_.id);
    setTitle(model_.label);
    setTooltip(model_.label);
    setEnabled(model_.enabled);
    setControlFlags(*this, model_.readOnly, false, false, false);
    repaint();
    announce();
}

void CurveGraph::announce()
{
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
}

void CurveGraph::paint(juce::Graphics& graphics)
{
    const auto shown = shownModel();
    const auto state = controlState(*this);
    const auto palette = controlPalette(state);
    const auto well = wellBounds(*this, shown);
    const auto plot = plotBounds();
    const auto frame = well.reduced(tokens::size::hairline * 0.5f);
    // A 5D curve keeps its dimension hue while it is enabled. A disabled curve uses the state colors.
    std::optional<juce::Colour> hue;
    if (state.enabled && shown.dimension != MpeDimension::None)
        hue = colour(dimensionColour(shown.dimension));
    else if (state.enabled && shown.traceColour)
        hue = colour(*shown.traceColour);

    graphics.setColour(colour(tokens::colour::display));
    graphics.fillRoundedRectangle(frame, tokens::size::insetRadius);

    // Draw from back to front: grid, fill, guides, trace, nodes. The well outline goes last so a fill cannot cover it.
    {
        juce::Graphics::ScopedSaveState clip(graphics);
        graphics.reduceClipRegion(frame.toNearestIntEdges());
        graphics.setColour(colour(tokens::colour::hairline));

        for (const auto at : gridPositions)
        {
            graphics.drawVerticalLine(juce::roundToInt(toLocal({ at, 0.0 }).x), well.getY(), well.getBottom());
            graphics.drawHorizontalLine(juce::roundToInt(toLocal({ 0.0, at }).y), well.getX(), well.getRight());
        }

        const auto line = lineOf(shown);
        juce::Path path;

        if (!line.empty())
        {
            path.startNewSubPath(toLocal(line.front()));
            for (std::size_t index = 1; index < line.size(); ++index)
                path.lineTo(toLocal(line[index]));
        }

        if (shown.fillUnderTrace && !line.empty())
        {
            auto area = path;
            area.lineTo(toLocal({ line.back().x, 0.0 }));
            area.lineTo(toLocal({ line.front().x, 0.0 }));
            area.closeSubPath();
            graphics.setColour(colour(state.enabled ? tokens::colour::panel : tokens::colour::controlWell));
            graphics.fillPath(area);
        }

        if (drag_.node >= 0 && !drag_.closed && !drag_.bend)
        {
            // Guides show the dragged position on both axes.
            const auto at = toLocal(drag_.shown);
            graphics.setColour(colour(tokens::colour::caption));
            graphics.drawVerticalLine(juce::roundToInt(at.x), at.y, plot.getBottom());
            graphics.drawHorizontalLine(juce::roundToInt(at.y), plot.getX(), at.x);
        }

        if (!line.empty())
        {
            const auto active = drag_.node >= 0 && state.enabled;
            graphics.setColour(hue.value_or(active ? colour(tokens::colour::primaryInk) : palette.fill));
            graphics.strokePath(path,
                                juce::PathStrokeType(tokens::size::graphTraceWidth,
                                                     juce::PathStrokeType::curved,
                                                     juce::PathStrokeType::rounded));
        }

        if (const auto marker = markerPoint())
        {
            // The live marker: a guide from the input axis and a dot on the curve at the live input.
            const auto at = toLocal(*marker);
            graphics.setColour(colour(tokens::colour::caption));
            graphics.drawVerticalLine(juce::roundToInt(at.x), at.y, plot.getBottom());
            const auto dot = juce::Rectangle<float>(tokens::size::modulationMarkerDiameter,
                                                    tokens::size::modulationMarkerDiameter).withCentre(at);
            graphics.setColour(colour(tokens::colour::primaryInk));
            graphics.fillEllipse(dot);
        }
    }

    for (std::size_t index = 0; index < shown.nodes.size(); ++index)
    {
        if (shown.nodes[index].hidden)
            continue;

        const auto selected = static_cast<int>(index) == selected_;
        // A selected node is larger, so the selection does not depend on color.
        const auto diameter = selected ? tokens::size::thumbDiameter : tokens::size::graphNodeDiameter;
        const auto dot = juce::Rectangle<float>(diameter, diameter).withCentre(toLocal(shown.nodes[index].position));

        if (nodeAcceptsInput(static_cast<int>(index)))
        {
            graphics.setColour(hue.value_or(palette.thumb));
            graphics.fillEllipse(dot);
            graphics.setColour(colour(tokens::colour::display));
            graphics.drawEllipse(dot, tokens::size::hairline);
        }
        else
        {
            // A node that cannot move is hollow. A read-only node in a graph that takes input uses the read-only fill.
            graphics.setColour(colour(tokens::colour::display));
            graphics.fillEllipse(dot);
            graphics.setColour(acceptsInput() ? colour(tokens::colour::caption) : hue.value_or(palette.fill));
            graphics.drawEllipse(dot.reduced(tokens::size::hairline * 0.5f), tokens::size::hairline);
        }
    }

    for (auto node = 0; node < static_cast<int>(shown.nodes.size()); ++node)
    {
        const auto point = hasBendHandle(node) ? handlePoint(shown, node) : std::nullopt;

        if (!point)
            continue;

        // A bend handle is a square, so it reads apart from the round nodes. A selected handle is larger.
        const auto selected = selectedBend_ && node == selected_;
        const auto size = selected ? tokens::size::thumbDiameter : tokens::size::graphNodeDiameter;
        const auto box = juce::Rectangle<float>(size, size).withCentre(toLocal(*point));
        graphics.setColour(colour(tokens::colour::display));
        graphics.fillRoundedRectangle(box, tokens::size::hairline);
        graphics.setColour(hue.value_or(palette.thumb));
        graphics.drawRoundedRectangle(box.reduced(tokens::size::hairline * 0.5f), tokens::size::hairline,
                                      selected ? tokens::size::hairline * 2.0f : tokens::size::hairline);
    }

    graphics.setColour(palette.outline);
    graphics.drawRoundedRectangle(frame, tokens::size::insetRadius, tokens::size::hairline);

    if (lineOf(shown).empty())
        drawText(graphics, "No points", well.toNearestInt(), tokens::type::caption, juce::Justification::centred);

    const auto& role = tokens::type::caption;
    const auto ink = colour(role.colour);

    for (const auto& label : shown.yLabels)
    {
        const auto y = juce::roundToInt(toLocal({ 0.0, label.position }).y);
        const auto box = juce::Rectangle<int>(0, y - role.lineHeight / 2, axisWidth(shown) - tokens::space::xs, role.lineHeight)
                             .constrainedWithin(getLocalBounds());
        drawText(graphics, label.text, box, role, ink, juce::Justification::centredRight);
    }

    for (const auto& label : shown.xLabels)
    {
        // The box is as wide as the text, so a label at an edge moves inside by a few pixels only.
        const auto width = static_cast<int>(std::ceil(textWidth(label.text, role))) + 2;
        const auto box = juce::Rectangle<int>(width, role.lineHeight)
                             .withCentre({ juce::roundToInt(toLocal({ label.position, 0.0 }).x),
                                           juce::roundToInt(well.getBottom()) + tokens::space::xs + role.lineHeight / 2 })
                             .constrainedWithin(getLocalBounds());
        drawText(graphics, label.text, box, role, ink, juce::Justification::centred);
    }
}

void CurveGraph::mouseDown(const juce::MouseEvent& event)
{
    if (!acceptsInput())
        return;

    const auto node = nodeAt(event.position);

    if (node < 0)
    {
        // A node wins over a bend handle at the same point, so a short segment keeps its nodes reachable.
        auto handle = bendHandleAt(event.position);

        // As in Equator2, a press anywhere over an envelope stage bends that stage.
        if (handle < 0 && model_.envelope)
        {
            const auto x = toGraph(event.position).x;

            for (auto from = 0; from < static_cast<int>(model_.nodes.size()) && handle < 0; ++from)
            {
                const auto next = nextShownNode(from, 1);

                if (hasBendHandle(from) && next >= 0 && x >= model_.nodes[static_cast<std::size_t>(from)].position.x
                    && x <= model_.nodes[static_cast<std::size_t>(next)].position.x)
                    handle = from;
            }
        }

        if (handle >= 0)
        {
            beginBendDrag(handle);
            drag_.grabOffset = toLocal(drag_.start) - event.position;
        }
        return;
    }

    // A click on a read-only node selects it, so its value is announced. It does not start a drag.
    if (!nodeAcceptsInput(node))
    {
        selectNode(node);
        return;
    }

    beginDrag(node);
    // Keep the grab offset, so the node does not jump to the pointer.
    drag_.grabOffset = toLocal(model_.nodes[static_cast<std::size_t>(node)].position) - event.position;
}

void CurveGraph::mouseDrag(const juce::MouseEvent& event)
{
    if (drag_.node < 0)
        return;

    if (!drag_.bend)
    {
        dragTo(toGraph(event.position + drag_.grabOffset));
        return;
    }

    const auto& from = model_.nodes[static_cast<std::size_t>(drag_.node)].position.y;
    const auto& to = model_.nodes[static_cast<std::size_t>(nextShownNode(drag_.node, 1))].position.y;
    const auto y = toGraph(event.position + drag_.grabOffset).y;

    if (model_.envelope)
    {
        // Equator2 adds 2 to the slope for each graph height that the pointer moves up. Up raises every stage.
        // The rise bend is the negative slope.
        bendTo(drag_.startBend + (y - drag_.start.y) * (to > from ? -2.0 : 2.0));
        return;
    }

    // A flat segment has no middle value to match.
    if (std::abs(to - from) < 1.0e-6)
    {
        bendTo(drag_.startBend + (y - drag_.start.y) * (model_.expression ? 2.0 : -2.0));
        return;
    }

    if (model_.expression)
    {
        // Invert the Expression segment at its midpoint.
        const auto offset = (2.0 * y - from - to) / std::abs(to - from);
        bendTo(2.0 * offset / (1.9 - 0.1 * std::min(1.0, std::abs(offset))));
        return;
    }

    const auto fraction = juce::jlimit(1.0e-4, 1.0 - 1.0e-4, (y - from) / (to - from));

    // Find the bend that puts the middle of the segment at the pointer: 0.5 ^ (2 ^ (2 * bend)) = fraction.
    bendTo(std::log2(std::log(fraction) / std::log(0.5)) * 0.5);
}

void CurveGraph::mouseUp(const juce::MouseEvent&)
{
    endDrag();
}

void CurveGraph::mouseDoubleClick(const juce::MouseEvent& event)
{
    if (!acceptsInput() || nodeAt(event.position) >= 0)
        return;

    if (const auto handle = bendHandleAt(event.position); handle >= 0)
    {
        selectBend(handle);
        setSelectedBend(0.0);
        return;
    }

    if (!model_.editsNodes || !callback_)
        return;

    const auto at = toGraph(event.position);
    callback_({ model_.id, -1, ControlGesture::Commit,
                { juce::jlimit(0.0, 1.0, at.x), juce::jlimit(0.0, 1.0, at.y) }, NodeChange::Add });
}

void CurveGraph::mouseEnter(const juce::MouseEvent&)
{
    repaint();
}

void CurveGraph::mouseExit(const juce::MouseEvent&)
{
    repaint();
}

bool CurveGraph::keyPressed(const juce::KeyPress& key)
{
    const auto code = key.getKeyCode();
    const auto modifiers = key.getModifiers();

    if (code == juce::KeyPress::escapeKey)
        return cancelDrag();

    if (modifiers.isCtrlDown() || modifiers.isAltDown() || modifiers.isCommandDown())
        return false;

    if (model_.editsNodes && acceptsInput() && callback_ && selected_ >= 0
        && selected_ < static_cast<int>(model_.nodes.size()))
    {
        const auto& selected = model_.nodes[static_cast<std::size_t>(selected_)];
        if (code == juce::KeyPress::insertKey)
        {
            const auto next = nextShownNode(selected_, 1);
            if (next < 0)
                return false;
            const auto& after = model_.nodes[static_cast<std::size_t>(next)].position;
            callback_({ model_.id, -1, ControlGesture::Commit,
                        { (selected.position.x + after.x) * 0.5,
                          segment(model_, selected, after.y, 0.5) },
                        NodeChange::Add });
            return true;
        }
        if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey)
        {
            // A bend handle cannot go. Home sets its bend to zero.
            if (selectedBend_)
                return true;
            if (!nodeAcceptsInput(selected_))
                return false;
            callback_({ model_.id, selected_, ControlGesture::Commit, selected.position, NodeChange::Remove });
            return true;
        }
    }

    if (code == juce::KeyPress::tabKey)
    {
        // Tab moves through the nodes and the bend handles. After the last one, JUCE moves the focus to the next control.
        if (!modifiers.isShiftDown())
        {
            if (selected_ >= 0 && !selectedBend_ && hasBendHandle(selected_))
            {
                selectBend(selected_);
                return true;
            }

            const auto next = nextShownNode(selected_, 1);
            if (next < 0)
                return false;
            selectNode(next);
            return true;
        }

        if (selectedBend_)
        {
            selectNode(selected_);
            return true;
        }

        const auto previous = nextShownNode(selected_, -1);
        if (previous < 0)
            return false;
        if (hasBendHandle(previous))
            selectBend(previous);
        else
            selectNode(previous);
        return true;
    }

    if (selectedBend_)
    {
        const auto& node = model_.nodes[static_cast<std::size_t>(selected_)];
        const auto next = nextShownNode(selected_, 1);
        // An Expression bend always moves up with a positive coefficient. A flat envelope stage keeps the slope sign.
        const auto falling = next >= 0
                             && (model_.envelope ? model_.nodes[static_cast<std::size_t>(next)].position.y <= node.position.y
                                                 : model_.nodes[static_cast<std::size_t>(next)].position.y < node.position.y);
        const auto step = (modifiers.isShiftDown() ? fineBendStep : bendStep) * (model_.expression || falling ? 1.0 : -1.0);

        if (code == juce::KeyPress::upKey)
            return setSelectedBend(node.bend + step);
        if (code == juce::KeyPress::downKey)
            return setSelectedBend(node.bend - step);
        if (code == juce::KeyPress::homeKey)
            return setSelectedBend(0.0);
        if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)
            return true;
        return false;
    }

    const auto step = modifiers.isShiftDown() ? fineNodeStep : nodeStep;

    if (code == juce::KeyPress::leftKey)
        return moveSelected(-step, 0.0);
    if (code == juce::KeyPress::rightKey)
        return moveSelected(step, 0.0);
    if (code == juce::KeyPress::upKey)
        return moveSelected(0.0, step);
    if (code == juce::KeyPress::downKey)
        return moveSelected(0.0, -step);

    return false;
}

void CurveGraph::focusGained(FocusChangeType)
{
    if (selected_ < 0)
        selectNode(nextShownNode(-1, 1));

    repaint();
}

std::unique_ptr<juce::AccessibilityHandler> CurveGraph::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(
        *this,
        juce::AccessibilityRole::slider,
        juce::AccessibilityActions {},
        juce::AccessibilityHandler::Interfaces { std::make_unique<NodeValue>(*this) });
}
} // namespace solstice::ui
