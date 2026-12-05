#include "components/IconButton.h"

#include "theme/SolsticeTheme.h"

namespace solstice::ui
{
namespace
{
void drawSpinner(juce::Graphics& graphics, juce::Rectangle<float> area)
{
    // A fixed three-quarter arc marks work in progress. It does not animate, so snapshots stay stable.
    const auto radius = area.getWidth() * 0.5f - tokens::size::hairline;
    juce::Path arc;
    arc.addCentredArc(area.getCentreX(), area.getCentreY(), radius, radius, 0.0f, 0.0f,
                      juce::MathConstants<float>::pi * 1.5f, true);
    graphics.setColour(colour(tokens::colour::information));
    graphics.strokePath(arc, { tokens::size::indicatorWidth * 0.75f, juce::PathStrokeType::curved,
                               juce::PathStrokeType::rounded });
}
} // namespace

IconButton::IconButton() : juce::Button({})
{
    setWantsKeyboardFocus(true);
    // A mouse click does not show the focus ring. The ring is for keyboard use, as with ActionButton.
    setMouseClickGrabsKeyboardFocus(false);
    setModel({});
}

void IconButton::setModel(IconButtonModel model)
{
    model_ = std::move(model);
    setComponentID(model_.id);
    setTitle(model_.label);
    setTooltip(model_.label);
    setEnabled(model_.enabled);
    setToggleState(model_.selected, juce::dontSendNotification);
    setControlFlags(*this, false, false, model_.busy, model_.compact);
    repaint();
}

void IconButton::setEventCallback(ItemEventCallback callback)
{
    callback_ = std::move(callback);
}

int IconButton::preferredSize() const
{
    return model_.compact ? tokens::size::compactControlHeight : tokens::size::controlHeight;
}

bool IconButton::acceptsInput() const noexcept
{
    return model_.enabled && !model_.busy;
}

void IconButton::press()
{
    if (acceptsInput() && callback_)
        callback_({ model_.id, ItemGesture::Press, false });
}

void IconButton::paintButton(juce::Graphics& graphics, bool, bool isButtonDown)
{
    auto state = controlState(*this);
    state.active = state.active || (isButtonDown && state.enabled);
    const auto hover = state.hover && acceptsInput();
    const auto area = getLocalBounds().toFloat().reduced(tokens::size::hairline * 0.5f);

    // A framed button always shows its body. A field button shows a body only for hover, press, or selection.
    if (model_.framed || hover || model_.selected)
    {
        auto fill = colour(model_.framed ? tokens::colour::raisedControl : tokens::colour::controlWell);

        if (!state.enabled)
            fill = colour(tokens::colour::controlWell);
        else if (state.active || model_.selected)
            fill = colour(tokens::colour::selected);
        else if (hover)
            fill = colour(model_.framed ? tokens::colour::activeTrack : tokens::colour::raisedControl);

        graphics.setColour(fill);
        graphics.fillRoundedRectangle(area, tokens::size::controlRadius);

        if (model_.framed)
        {
            const auto outline = model_.selected && state.enabled ? tokens::colour::primaryInk
                                 : hover                          ? tokens::colour::caption
                                                                  : tokens::colour::hairline;
            graphics.setColour(colour(outline));
            graphics.drawRoundedRectangle(area, tokens::size::controlRadius, tokens::size::hairline);
        }
    }

    const auto size = static_cast<float>(iconSize(model_.compact));
    const auto iconArea = area.withSizeKeepingCentre(size, size);

    if (model_.busy)
    {
        drawSpinner(graphics, iconArea);
        return;
    }

    const auto ink = !state.enabled                  ? tokens::colour::disabledInk
                     : hover || model_.selected      ? tokens::colour::primaryInk
                                                     : tokens::colour::secondaryInk;
    drawIcon(graphics, model_.icon, iconArea, colour(ink));
}

void IconButton::clicked()
{
    press();
}

bool IconButton::keyPressed(const juce::KeyPress& key)
{
    // juce::Button posts Return as an asynchronous click and ignores Space. Both keys press synchronously here.
    if (key.isKeyCode(juce::KeyPress::returnKey) || key.isKeyCode(juce::KeyPress::spaceKey))
    {
        press();
        return true;
    }

    return false;
}
} // namespace solstice::ui
