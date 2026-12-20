#include "components/XyPad.h"

#include "components/Announcement.h"

#include <cmath>

namespace solstice::ui
{
namespace
{
constexpr double coarseStep { 0.05 };
constexpr double fineStep { 0.01 };
// The grid divides each axis into quarters. The middle lines are brighter.
constexpr int gridDivisions { 4 };

juce::String valueText(double value)
{
    return juce::String(value, 2);
}

void drawReadout(juce::Graphics& graphics, const juce::String& name, double value, juce::Rectangle<int> area,
                 juce::Colour ink)
{
    const auto nameWidth = static_cast<int>(std::ceil(textWidth(name, tokens::type::caption)));
    drawText(graphics, name, area.removeFromLeft(nameWidth), tokens::type::caption);
    area.removeFromLeft(tokens::space::xs);
    drawText(graphics, valueText(value), area, tokens::type::controlValue, ink, juce::Justification::centredLeft);
}
} // namespace

XyPad::XyPad()
{
    setWantsKeyboardFocus(true);
    setModel({});
}

void XyPad::setModel(XyPadModel model)
{
    model_ = std::move(model);
    setComponentID(model_.id);
    setTitle(model_.label);
    setEnabled(model_.enabled);

    if (!acceptsInput())
        dragging_ = false;

    repaint();
}

void XyPad::setEventCallback(XyEventCallback callback)
{
    callback_ = std::move(callback);
}

bool XyPad::acceptsInput() const noexcept
{
    return model_.enabled && !model_.readOnly;
}

juce::String XyPad::announcement() const
{
    const auto value = shownValue();
    return model_.xLabel + " " + valueText(value.x) + ", " + model_.yLabel + " " + valueText(value.y);
}

int XyPad::axisColumnWidth() const noexcept
{
    // The vertical axis name turns 90 degrees, so its column is one caption line wide.
    return model_.compact ? 0 : tokens::type::caption.lineHeight + tokens::space::xs;
}

juce::Rectangle<float> XyPad::padBounds() const
{
    auto side = static_cast<float>(model_.compact ? tokens::size::compactXyPad : tokens::size::xyPad);
    if (model_.fill)
    {
        const auto axisRow = model_.compact ? 0 : tokens::space::xs + tokens::type::caption.lineHeight;
        const auto textRows = axisRow + tokens::space::xs + tokens::type::controlValue.lineHeight;
        side = static_cast<float>(juce::jmax(0, juce::jmin(getWidth() - axisColumnWidth(), getHeight() - textRows)));
    }
    return { static_cast<float>(axisColumnWidth()), 0.0f, side, side };
}

juce::Rectangle<float> XyPad::valueArea() const
{
    // The values map to the well minus half a thumb on each side, so the point at 0 or 1 stays fully visible.
    return padBounds().reduced(tokens::size::thumbDiameter * 0.5f);
}

juce::Point<float> XyPad::pointForValue(double x, double y) const
{
    const auto area = valueArea();
    // Y grows up, so the value 1 is at the top edge of the well.
    return { area.getX() + area.getWidth() * static_cast<float>(juce::jlimit(0.0, 1.0, x)),
             area.getBottom() - area.getHeight() * static_cast<float>(juce::jlimit(0.0, 1.0, y)) };
}

juce::Point<double> XyPad::valueForPoint(juce::Point<float> position) const
{
    const auto area = valueArea();
    return { juce::jlimit(0.0, 1.0, static_cast<double>((position.x - area.getX()) / area.getWidth())),
             juce::jlimit(0.0, 1.0, static_cast<double>((area.getBottom() - position.y) / area.getHeight())) };
}

juce::Point<double> XyPad::shownValue() const
{
    return dragging_ && !cancelled_ ? preview_ : juce::Point<double>(model_.x, model_.y);
}

int XyPad::preferredWidth() const
{
    return axisColumnWidth() + static_cast<int>(padBounds().getWidth());
}

int XyPad::preferredHeight() const
{
    const auto axisRow = model_.compact ? 0 : tokens::space::xs + tokens::type::caption.lineHeight;
    return static_cast<int>(padBounds().getHeight()) + axisRow + tokens::space::xs + tokens::type::controlValue.lineHeight;
}

int XyPad::readoutWidth()
{
    // A value has one digit, a point, and two digits. The widest digit gives the widest value.
    auto digit = 0.0f;
    for (int value = 0; value <= 9; ++value)
        digit = juce::jmax(digit, textWidth(juce::String(value), tokens::type::controlValue));
    const auto number = static_cast<int>(std::ceil(digit * 3.0f + textWidth(".", tokens::type::controlValue)));
    auto half = 0;
    for (const auto* name : { "X", "Y" })
        half = juce::jmax(half, static_cast<int>(std::ceil(textWidth(name, tokens::type::caption))) + tokens::space::xs + number);
    return half * 2;
}

int XyPad::minimumFillHeight() const
{
    const auto axisRow = model_.compact ? 0 : tokens::space::xs + tokens::type::caption.lineHeight;
    return readoutWidth() + axisRow + tokens::space::xs + tokens::type::controlValue.lineHeight;
}
void XyPad::paint(juce::Graphics& graphics)
{
    auto state = controlState(*this);
    state.readOnly = model_.readOnly;
    state.active = state.active || (dragging_ && !cancelled_);
    state.hover = state.hover || state.active;
    const auto palette = controlPalette(state);
    const auto pad = padBounds();
    const auto well = pad.reduced(tokens::size::hairline * 0.5f);

    graphics.setColour(colour(tokens::colour::display));
    graphics.fillRoundedRectangle(well, tokens::size::insetRadius);

    for (int line = 1; line < gridDivisions; ++line)
    {
        const auto fraction = static_cast<float>(line) / static_cast<float>(gridDivisions);
        graphics.setColour(colour(line * 2 == gridDivisions ? tokens::colour::activeTrack : tokens::colour::hairline));
        graphics.fillRect(juce::Rectangle<float>(pad.getX() + pad.getWidth() * fraction, pad.getY(), tokens::size::hairline,
                                                 pad.getHeight()));
        graphics.fillRect(juce::Rectangle<float>(pad.getX(), pad.getY() + pad.getHeight() * fraction, pad.getWidth(),
                                                 tokens::size::hairline));
    }

    graphics.setColour(state.hover && state.enabled ? colour(tokens::colour::caption) : palette.outline);
    graphics.drawRoundedRectangle(well, tokens::size::insetRadius, tokens::size::hairline);

    const auto value = shownValue();
    const auto point = pointForValue(value.x, value.y);
    const auto thumb = juce::Rectangle<float>(tokens::size::thumbDiameter, tokens::size::thumbDiameter).withCentre(point);

    if (state.hover && state.enabled && !state.readOnly)
    {
        // A ring around the thumb marks the hover and drag states without a second color.
        graphics.setColour(state.active ? palette.thumb : colour(tokens::colour::caption));
        graphics.drawEllipse(thumb.expanded(static_cast<float>(tokens::space::xs)), tokens::size::hairline);
    }

    graphics.setColour(palette.thumb);
    graphics.fillEllipse(thumb);

    auto below = getLocalBounds().withTrimmedTop(static_cast<int>(pad.getBottom())).withTrimmedLeft(axisColumnWidth());
    below.setWidth(static_cast<int>(pad.getWidth()));
    const auto labelInk = state.enabled ? colour(tokens::type::caption.colour) : colour(tokens::colour::disabledInk);

    if (!model_.compact)
    {
        below.removeFromTop(tokens::space::xs);
        drawText(graphics, model_.xLabel, below.removeFromTop(tokens::type::caption.lineHeight), tokens::type::caption,
                 labelInk, juce::Justification::centred);

        // Draw the vertical axis name in a rotated frame, so it reads from bottom to top.
        const auto column = juce::Rectangle<float>(0.0f, pad.getY(), static_cast<float>(tokens::type::caption.lineHeight),
                                                   pad.getHeight());
        juce::Graphics::ScopedSaveState saved(graphics);
        graphics.addTransform(juce::AffineTransform::rotation(-juce::MathConstants<float>::halfPi, column.getCentreX(),
                                                              column.getCentreY()));
        const auto turned = juce::Rectangle<float>(column.getHeight(), column.getWidth()).withCentre(column.getCentre());
        drawText(graphics, model_.yLabel, turned.getSmallestIntegerContainer(), tokens::type::caption, labelInk,
                 juce::Justification::centred);
    }

    below.removeFromTop(tokens::space::xs);
    auto readout = below.removeFromTop(tokens::type::controlValue.lineHeight);
    const auto half = readout.getWidth() / 2;
    drawReadout(graphics, "X", value.x, readout.removeFromLeft(half), palette.ink);
    drawReadout(graphics, "Y", value.y, readout, palette.ink);
}

void XyPad::mouseEnter(const juce::MouseEvent&)
{
    repaint();
}

void XyPad::mouseExit(const juce::MouseEvent&)
{
    repaint();
}

void XyPad::mouseDown(const juce::MouseEvent& event)
{
    if (!acceptsInput() || !padBounds().contains(event.position))
        return;

    dragging_ = true;
    cancelled_ = false;
    start_ = { model_.x, model_.y };
    preview_ = valueForPoint(event.position);
    send(ControlGesture::Preview, preview_);
    repaint();
}

void XyPad::mouseDrag(const juce::MouseEvent& event)
{
    if (!dragging_ || cancelled_)
        return;

    // A drag outside the well keeps the point on the nearest edge.
    const auto next = valueForPoint(event.position);

    if (next != preview_)
    {
        preview_ = next;
        send(ControlGesture::Preview, preview_);
        repaint();
    }
}

void XyPad::mouseUp(const juce::MouseEvent&)
{
    if (!dragging_)
        return;

    // The release commits only a moved point. An unmoved press ends its gesture with Cancel at the old value, so the
    // owner always sees the end of each Preview. A press that Escape cancelled sent its Cancel already.
    const auto wasCancelled = cancelled_;
    const auto commit = !cancelled_ && preview_ != start_;
    dragging_ = false;
    cancelled_ = false;

    if (commit)
        send(ControlGesture::Commit, preview_);
    else if (!wasCancelled)
        send(ControlGesture::Cancel, start_);

    repaint();
}

bool XyPad::keyPressed(const juce::KeyPress& key)
{
    const auto code = key.getKeyCode();

    if (code == juce::KeyPress::escapeKey)
    {
        if (!dragging_ || cancelled_)
            return false;

        cancelled_ = true;
        send(ControlGesture::Cancel, start_);
        repaint();
        return true;
    }

    const auto arrow = code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey
                    || code == juce::KeyPress::upKey || code == juce::KeyPress::downKey;
    const auto erase = code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey;

    if (!arrow && !erase)
        return false;

    // A drag owns the point. A read-only pad uses the key and sends no event.
    if (dragging_ || !acceptsInput())
        return true;

    if (erase)
    {
        send(ControlGesture::Reset, { model_.defaultX, model_.defaultY });
        return true;
    }

    const auto step = key.getModifiers().isShiftDown() ? fineStep : coarseStep;
    auto next = juce::Point<double>(model_.x, model_.y);

    if (code == juce::KeyPress::leftKey)
        next.x -= step;
    else if (code == juce::KeyPress::rightKey)
        next.x += step;
    else if (code == juce::KeyPress::upKey)
        next.y += step;
    else
        next.y -= step;

    next = { juce::jlimit(0.0, 1.0, next.x), juce::jlimit(0.0, 1.0, next.y) };

    if (next != juce::Point<double>(model_.x, model_.y))
        send(ControlGesture::Commit, next);

    return true;
}

std::unique_ptr<juce::AccessibilityHandler> XyPad::createAccessibilityHandler()
{
    return makeAnnouncedHandler(*this, juce::AccessibilityRole::group, [this] { return announcement(); });
}

void XyPad::send(ControlGesture gesture, juce::Point<double> value)
{
    if (!acceptsInput() || !callback_)
        return;

    callback_({ model_.id, gesture, value.x, value.y });

    if (gesture != ControlGesture::Preview)
        announceStateChange(*this);
}
} // namespace solstice::ui
