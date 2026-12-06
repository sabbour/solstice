#include "components/RoutingGraph.h"

#include "components/Announcement.h"

#include <cmath>

namespace solstice::ui
{
namespace
{
constexpr double amountStep { 0.05 };
const juce::String emptyText { "No routes" };

const tokens::TypeRole& rowRole(bool compact)
{
    return compact ? tokens::type::caption : tokens::type::detail;
}

int footerHeight(bool compact)
{
    return compact ? 0 : tokens::space::xs + tokens::type::detail.lineHeight;
}

bool isPlus(const juce::KeyPress& key)
{
    const auto character = key.getTextCharacter();
    return character == '+' || character == '=' || key.getKeyCode() == juce::KeyPress::numberPadAdd;
}

bool isMinus(const juce::KeyPress& key)
{
    const auto character = key.getTextCharacter();
    return character == '-' || character == '_' || key.getKeyCode() == juce::KeyPress::numberPadSubtract;
}
} // namespace

RoutingCell RoutingGraphModel::cell(int source, int destination) const
{
    if (source < 0 || destination < 0 || source >= sources.size() || destination >= destinations.size())
        return {};

    const auto index = static_cast<std::size_t>(source) * static_cast<std::size_t>(destinations.size())
                     + static_cast<std::size_t>(destination);
    return index < cells.size() ? cells[index] : RoutingCell {};
}

RoutingGraph::RoutingGraph()
{
    setWantsKeyboardFocus(true);
    setModel({});
}

void RoutingGraph::setModel(RoutingGraphModel model)
{
    model_ = std::move(model);
    measureHeaders();
    setComponentID(model_.id);
    setTitle(model_.label);
    setEnabled(model_.enabled);
    setSelectedCell(selected_);

    // A drag on a cell that the new grid removed has no target. Drop it without an event.
    if (pressed_.isValid() && (pressed_.source >= model_.sources.size() || pressed_.destination >= model_.destinations.size()))
        clearPress();

    if (!acceptsInput())
        hovered_ = {};

    repaint();
}

void RoutingGraph::setEventCallback(RoutingEventCallback callback)
{
    callback_ = std::move(callback);
}

void RoutingGraph::setSelectedCell(RoutingIndex index)
{
    RoutingIndex next;

    if (!isEmpty())
        next = { juce::jlimit(0, model_.sources.size() - 1, index.source),
                 juce::jlimit(0, model_.destinations.size() - 1, index.destination) };

    if (next == selected_)
        return;

    selected_ = next;
    repaint();
    announceStateChange(*this);
}

juce::String RoutingGraph::announcement() const
{
    return selected_.isValid() ? cellText(selected_) : emptyText;
}

bool RoutingGraph::acceptsInput() const noexcept
{
    return model_.enabled && !model_.readOnly;
}

bool RoutingGraph::cellAcceptsInput(RoutingIndex index) const
{
    const auto cell = model_.cell(index.source, index.destination);
    return acceptsInput() && index.isValid() && cell.available && !cell.readOnly;
}

bool RoutingGraph::isEmpty() const noexcept
{
    return model_.sources.isEmpty() || model_.destinations.isEmpty();
}

int RoutingGraph::pitch() const noexcept
{
    return model_.compact ? tokens::size::compactRoutingCell : tokens::size::routingCell;
}

// Text measurement is slow, so setModel measures the headers once. Paint and hit tests read the cached widths.
void RoutingGraph::measureHeaders()
{
    auto widestSource = 0.0f;
    for (const auto& source : model_.sources)
        widestSource = juce::jmax(widestSource, textWidth(source, rowRole(model_.compact)));
    rowHeaderWidth_ = static_cast<int>(std::ceil(widestSource)) + tokens::space::sm;

    // A column grows past the cell pitch when its header text is wider, so no header clips.
    auto widestDestination = 0.0f;
    for (const auto& destination : model_.destinations)
        widestDestination = juce::jmax(widestDestination, textWidth(destination, tokens::type::caption));
    columnWidth_ = juce::jmax(pitch(), static_cast<int>(std::ceil(widestDestination)) + tokens::space::sm);
}

int RoutingGraph::rowHeaderWidth() const noexcept
{
    return rowHeaderWidth_;
}

int RoutingGraph::columnWidth() const noexcept
{
    return columnWidth_;
}

juce::Rectangle<int> RoutingGraph::slotBounds(RoutingIndex index) const
{
    return { rowHeaderWidth() + index.destination * columnWidth(),
             tokens::type::caption.lineHeight + index.source * pitch(),
             columnWidth(),
             pitch() };
}

RoutingIndex RoutingGraph::cellAt(juce::Point<float> position) const
{
    if (isEmpty())
        return {};

    // The full slot around each square takes the click, so the gaps between squares are not dead zones.
    const auto x = position.x - static_cast<float>(rowHeaderWidth());
    const auto y = position.y - static_cast<float>(tokens::type::caption.lineHeight);

    if (x < 0.0f || y < 0.0f)
        return {};

    const auto destination = static_cast<int>(x / static_cast<float>(columnWidth()));
    const auto source = static_cast<int>(y / static_cast<float>(pitch()));

    if (source >= model_.sources.size() || destination >= model_.destinations.size())
        return {};

    return { source, destination };
}

juce::Rectangle<float> RoutingGraph::cellBounds(RoutingIndex index) const
{
    const auto side = static_cast<float>(pitch() - tokens::space::xs);
    return juce::Rectangle<float>(side, side).withCentre(slotBounds(index).toFloat().getCentre());
}

RoutingCell RoutingGraph::shownCell(RoutingIndex index) const
{
    auto cell = model_.cell(index.source, index.destination);

    // During an open drag the pressed cell shows the preview, not the model.
    if (dragging_ && !cancelled_ && index == pressed_)
    {
        cell.active = true;
        cell.amount = previewAmount_;
    }

    return cell;
}

juce::String RoutingGraph::cellText(RoutingIndex index) const
{
    const auto cell = shownCell(index);
    auto state = !cell.available ? juce::String("no route")
               : cell.active     ? juce::String(cell.amount, 2)
                                 : juce::String("off");
    if (cell.available && cell.readOnly)
        state << ", read-only";
    return model_.sources[index.source] + " to " + model_.destinations[index.destination] + ", " + state;
}

int RoutingGraph::preferredWidth() const
{
    if (isEmpty())
        return static_cast<int>(std::ceil(textWidth(emptyText, tokens::type::detail)));

    return rowHeaderWidth() + model_.destinations.size() * columnWidth();
}

int RoutingGraph::preferredHeight() const
{
    if (isEmpty())
        return model_.compact ? tokens::size::compactControlHeight : tokens::size::controlHeight;

    return tokens::type::caption.lineHeight + model_.sources.size() * pitch() + footerHeight(model_.compact);
}

void RoutingGraph::paint(juce::Graphics& graphics)
{
    const auto enabled = model_.enabled;
    const auto disabledInk = colour(tokens::colour::disabledInk);

    if (isEmpty())
    {
        drawText(graphics, emptyText, getLocalBounds().withHeight(preferredHeight()), tokens::type::detail,
                 colour(tokens::colour::caption), juce::Justification::centredLeft);
        return;
    }

    const auto& role = rowRole(model_.compact);

    for (int destination = 0; destination < model_.destinations.size(); ++destination)
    {
        const auto slot = slotBounds({ 0, destination });
        const auto ink = !enabled ? disabledInk
                       : destination == selected_.destination ? colour(tokens::colour::primaryInk)
                                                              : colour(tokens::type::caption.colour);
        drawText(graphics, model_.destinations[destination], slot.withY(0).withHeight(tokens::type::caption.lineHeight),
                 tokens::type::caption, ink, juce::Justification::centred);
    }

    for (int source = 0; source < model_.sources.size(); ++source)
    {
        const auto slot = slotBounds({ source, 0 });
        const auto ink = !enabled ? disabledInk
                       : source == selected_.source ? colour(tokens::colour::primaryInk)
                                                    : colour(role.colour);
        drawText(graphics, model_.sources[source], slot.withX(0).withWidth(rowHeaderWidth()), role, ink,
                 juce::Justification::centredLeft);
    }

    for (int source = 0; source < model_.sources.size(); ++source)
    {
        for (int destination = 0; destination < model_.destinations.size(); ++destination)
        {
            const RoutingIndex index { source, destination };
            const auto cell = shownCell(index);
            const auto square = cellBounds(index);

            if (!cell.available)
            {
                // A cell without a route is only an outline, so it does not look like a route that is off.
                graphics.setColour(colour(enabled ? tokens::colour::activeTrack : tokens::colour::hairline));
                graphics.drawRoundedRectangle(square.reduced(tokens::size::hairline * 0.5f), tokens::size::controlRadius,
                                              tokens::size::hairline);

                if (index == selected_)
                {
                    graphics.setColour(enabled ? colour(tokens::colour::primaryInk) : disabledInk);
                    graphics.drawRoundedRectangle(square.expanded(tokens::size::hairline), tokens::size::controlRadius,
                                                  tokens::size::hairline);
                }

                continue;
            }

            const auto hovered = index == hovered_ && cellAcceptsInput(index);
            // A disabled grid drops the hues, so the color does not suggest an active route.
            // A read-only cell uses the read-only palette: a control well body and a caption fill.
            const auto hue = !enabled      ? disabledInk
                           : cell.readOnly ? colour(tokens::colour::caption)
                                           : colour(dimensionColour(cell.dimension));

            graphics.setColour(colour(!enabled || cell.readOnly ? tokens::colour::controlWell
                                      : hovered                 ? tokens::colour::activeTrack
                                                                : tokens::colour::raisedControl));
            graphics.fillRoundedRectangle(square, tokens::size::controlRadius);

            if (cell.active)
            {
                // The fill rises from the bottom in proportion to the amount. The clip keeps the rounded corners.
                juce::Path shape;
                shape.addRoundedRectangle(square, tokens::size::controlRadius);
                juce::Graphics::ScopedSaveState state(graphics);
                graphics.reduceClipRegion(shape);
                graphics.setColour(hue);
                graphics.fillRect(square.withTrimmedTop(square.getHeight()
                                                        * static_cast<float>(1.0 - juce::jlimit(0.0, 1.0, cell.amount))));
            }

            if (cell.active || hovered)
            {
                graphics.setColour(cell.active ? hue : colour(tokens::colour::caption));
                graphics.drawRoundedRectangle(square.reduced(tokens::size::hairline * 0.5f), tokens::size::controlRadius,
                                              tokens::size::hairline);
            }

            if (index == selected_ || (dragging_ && index == pressed_))
            {
                graphics.setColour(enabled ? colour(tokens::colour::primaryInk) : disabledInk);
                graphics.drawRoundedRectangle(square.expanded(tokens::size::hairline), tokens::size::controlRadius,
                                              tokens::size::hairline);
            }
        }
    }

    if (!model_.compact)
    {
        const auto footer = getLocalBounds()
                                .withTop(slotBounds({ model_.sources.size(), 0 }).getY() + tokens::space::xs)
                                .withHeight(tokens::type::detail.lineHeight);
        drawText(graphics, announcement(), footer, tokens::type::detail,
                 enabled ? colour(tokens::type::detail.colour) : disabledInk, juce::Justification::centredLeft);
    }
}

void RoutingGraph::mouseMove(const juce::MouseEvent& event)
{
    auto next = cellAt(event.position);
    if (!cellAcceptsInput(next))
        next = {};

    if (next != hovered_)
    {
        hovered_ = next;
        repaint();
    }
}

void RoutingGraph::mouseExit(const juce::MouseEvent&)
{
    hovered_ = {};
    repaint();
}

void RoutingGraph::mouseDown(const juce::MouseEvent& event)
{
    const auto index = cellAt(event.position);

    if (!index.isValid())
        return;

    setSelectedCell(index);

    if (!cellAcceptsInput(index))
        return;

    clearPress();
    pressed_ = index;
    // The start state stays fixed for the drag. The owner can follow the previews and the release still commits.
    start_ = model_.cell(index.source, index.destination);
    previewAmount_ = start_.amount;
}

void RoutingGraph::mouseDrag(const juce::MouseEvent& event)
{
    if (!pressed_.isValid() || cancelled_ || !acceptsInput())
        return;

    // A small move stays a click. The JUCE threshold decides when the press becomes a drag.
    if (!dragging_ && !event.mouseWasDraggedSinceMouseDown())
        return;

    const auto first = !dragging_;
    dragging_ = true;
    // One vertical slider length of travel covers the full amount range. Up increases the amount.
    const auto travel = -static_cast<double>(event.getDistanceFromDragStartY())
                      / static_cast<double>(tokens::size::verticalSliderLength);
    const auto next = juce::jlimit(0.0, 1.0, start_.amount + travel);

    if (first || next != previewAmount_)
    {
        previewAmount_ = next;
        send(ControlGesture::Preview, pressed_, true, previewAmount_);
    }

    repaint();
}

void RoutingGraph::mouseUp(const juce::MouseEvent&)
{
    if (!pressed_.isValid())
        return;

    const auto index = pressed_;
    const auto cell = start_;
    const auto wasDragging = dragging_;
    const auto wasCancelled = cancelled_;
    const auto amount = previewAmount_;
    clearPress();

    if (wasCancelled || !acceptsInput())
        return;

    // A press without a drag is a click, so it toggles the cell. A drag commits its last preview amount.
    if (!wasDragging)
        send(ControlGesture::Commit, index, !cell.active, cell.amount);
    else if (amount != cell.amount || !cell.active)
        send(ControlGesture::Commit, index, true, amount);

    repaint();
}

bool RoutingGraph::keyPressed(const juce::KeyPress& key)
{
    const auto code = key.getKeyCode();

    if (code == juce::KeyPress::escapeKey)
    {
        // Cancel closes the drag. The cell keeps its press until the release, but later moves send nothing.
        if (!dragging_ || cancelled_)
            return false;

        cancelled_ = true;
        send(ControlGesture::Cancel, pressed_, start_.active, start_.amount);
        repaint();
        return true;
    }

    if (isEmpty() || !model_.enabled)
        return false;

    auto next = selected_;

    if (code == juce::KeyPress::leftKey)
        --next.destination;
    else if (code == juce::KeyPress::rightKey)
        ++next.destination;
    else if (code == juce::KeyPress::upKey)
        --next.source;
    else if (code == juce::KeyPress::downKey)
        ++next.source;

    if (next != selected_)
    {
        setSelectedCell(next);
        return true;
    }

    if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey || code == juce::KeyPress::upKey
        || code == juce::KeyPress::downKey)
        return true;

    const auto editKey = code == juce::KeyPress::spaceKey || code == juce::KeyPress::returnKey || isPlus(key) || isMinus(key);

    // A drag owns the pressed cell. Keys that edit a cell wait until the drag ends.
    if (pressed_.isValid())
        return editKey;

    // A cell without a route or with a read-only field uses the edit keys, so they do not reach the parent.
    // It sends nothing.
    if (editKey && !cellAcceptsInput(selected_))
        return true;

    if (code == juce::KeyPress::spaceKey || code == juce::KeyPress::returnKey)
    {
        const auto cell = model_.cell(selected_.source, selected_.destination);
        send(ControlGesture::Commit, selected_, !cell.active, cell.amount);
        return true;
    }

    if (isPlus(key) || isMinus(key))
    {
        changeAmount(isPlus(key) ? amountStep : -amountStep);
        return true;
    }

    return false;
}

void RoutingGraph::changeAmount(double delta)
{
    const auto cell = model_.cell(selected_.source, selected_.destination);
    const auto next = juce::jlimit(0.0, 1.0, cell.amount + delta);

    if (next != cell.amount || !cell.active)
        send(ControlGesture::Commit, selected_, true, next);
}

juce::String RoutingGraph::getTooltip()
{
    return hovered_.isValid() ? cellText(hovered_) : model_.label;
}

std::unique_ptr<juce::AccessibilityHandler> RoutingGraph::createAccessibilityHandler()
{
    return makeAnnouncedHandler(*this, juce::AccessibilityRole::group, [this] { return announcement(); });
}

void RoutingGraph::send(ControlGesture gesture, RoutingIndex index, bool active, double amount)
{
    if (!cellAcceptsInput(index) || !callback_)
        return;

    callback_({ model_.id, gesture, index.source, index.destination, active, amount });
    announceStateChange(*this);
}

void RoutingGraph::clearPress()
{
    pressed_ = {};
    dragging_ = false;
    cancelled_ = false;
}
} // namespace solstice::ui
