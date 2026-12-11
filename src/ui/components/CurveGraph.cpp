#include "components/CurveGraph.h"

#include "components/ValueControl.h"
#include "theme/SolsticeTheme.h"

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

std::vector<GraphPoint> lineOf(const CurveModel& model)
{
    if (!model.trace.empty())
        return model.trace;

    std::vector<GraphPoint> points;
    for (const auto& node : model.nodes)
        if (!node.hidden)
            points.push_back(node.position);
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

    sync();
}

void CurveGraph::setTrace(std::vector<GraphPoint> trace)
{
    model_.trace = std::move(trace);
    repaint();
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

    if (next == selected_)
        return;

    selected_ = next;
    repaint();
    announce();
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
    if (drag_.node < 0 || drag_.closed)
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

    if (!ended.closed && ended.shown != ended.start)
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
    repaint();
    send(drag_.node, ControlGesture::Cancel, drag_.start);
    return true;
}

bool CurveGraph::moveSelected(double dx, double dy)
{
    if (selected_ < 0)
        return false;

    if (drag_.node >= 0 || !nodeAcceptsInput(selected_))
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
    const auto position = drag_.node == selected_ ? drag_.shown : node.position;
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

    if (mover_)
        return mover_(drag_.node, drag_.shown);

    auto shown = model_;
    shown.nodes[static_cast<std::size_t>(drag_.node)].position = drag_.shown;
    return shown;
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
    const auto hue = shown.dimension != MpeDimension::None && state.enabled
                         ? std::optional<juce::Colour>(colour(dimensionColour(shown.dimension)))
                         : std::nullopt;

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

        if (drag_.node >= 0 && !drag_.closed)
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
        return;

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
    if (drag_.node >= 0)
        dragTo(toGraph(event.position + drag_.grabOffset));
}

void CurveGraph::mouseUp(const juce::MouseEvent&)
{
    endDrag();
}

void CurveGraph::mouseDoubleClick(const juce::MouseEvent& event)
{
    if (!acceptsInput() || !model_.editsNodes || !callback_ || nodeAt(event.position) >= 0)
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
                        { (selected.position.x + after.x) * 0.5, (selected.position.y + after.y) * 0.5 },
                        NodeChange::Add });
            return true;
        }
        if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey)
        {
            if (!nodeAcceptsInput(selected_))
                return false;
            callback_({ model_.id, selected_, ControlGesture::Commit, selected.position, NodeChange::Remove });
            return true;
        }
    }

    if (code == juce::KeyPress::tabKey)
    {
        // Tab moves through the nodes. After the last node, JUCE moves the focus to the next control.
        const auto next = nextShownNode(selected_, modifiers.isShiftDown() ? -1 : 1);

        if (next < 0)
            return false;

        selectNode(next);
        return true;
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
