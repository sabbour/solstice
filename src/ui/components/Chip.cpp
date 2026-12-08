#include "components/Chip.h"

#include "theme/SolsticeTheme.h"

#include <cmath>
#include <utility>

namespace solstice::ui
{
Chip::Chip(juce::String label) : juce::Button(label)
{
    setButtonText(label);
    setTitle(label);
    setClickingTogglesState(false);
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(false);
}

void Chip::setSelected(bool selected)
{
    setToggleState(selected, juce::dontSendNotification);
}

void Chip::setSelectCallback(std::function<void(bool)> callback)
{
    callback_ = std::move(callback);
}

int Chip::preferredWidth() const
{
    return static_cast<int>(std::ceil(textWidth(getButtonText(), tokens::type::detail))) + tokens::space::sm * 2;
}

void Chip::paintButton(juce::Graphics& graphics, bool isMouseOver, bool isButtonDown)
{
    const auto area = getLocalBounds().toFloat().reduced(tokens::size::hairline * 0.5f);
    auto fill = colour(tokens::colour::controlWell);
    if (isSelected())
        fill = colour(tokens::colour::selected);
    else if (isEnabled() && (isMouseOver || isButtonDown))
        fill = colour(tokens::colour::raisedControl);

    graphics.setColour(fill);
    graphics.fillRoundedRectangle(area, tokens::size::controlRadius);
    graphics.setColour(colour(isSelected() ? tokens::colour::secondaryInk : tokens::colour::hairline));
    graphics.drawRoundedRectangle(area, tokens::size::controlRadius, tokens::size::hairline);

    const auto ink = !isEnabled()   ? tokens::colour::disabledInk
                     : isSelected() ? tokens::colour::primaryInk
                                    : tokens::colour::secondaryInk;
    drawText(graphics, getButtonText(), getLocalBounds(), tokens::type::detail, colour(ink), juce::Justification::centred);
}

void Chip::clicked()
{
    if (isEnabled() && callback_)
        callback_(!isSelected());
}
} // namespace solstice::ui
