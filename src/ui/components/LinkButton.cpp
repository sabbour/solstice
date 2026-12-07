#include "components/LinkButton.h"

#include <cmath>

namespace solstice::ui
{
LinkButton::LinkButton(juce::String text, const tokens::TypeRole& role) : juce::Button(text), role_(role)
{
    setTitle(text);
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(false);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

int LinkButton::preferredWidth() const
{
    return static_cast<int>(std::ceil(textWidth(getButtonText(), role_)));
}

void LinkButton::paintButton(juce::Graphics& graphics, bool isMouseOver, bool)
{
    const auto ink = colour(isMouseOver ? tokens::colour::press : tokens::colour::primaryInk);
    drawText(graphics, getButtonText(), getLocalBounds(), role_, ink, juce::Justification::centredLeft);

    // The underline sits under the text baseline, so the link does not rely on color alone.
    const auto letters = font(role_);
    const auto baseline = (static_cast<float>(getHeight()) - letters.getHeight()) * 0.5f + letters.getAscent();
    graphics.setColour(ink);
    graphics.fillRect(juce::Rectangle<float>(0.0f, baseline + tokens::size::hairline, static_cast<float>(preferredWidth()),
                                             tokens::size::hairline));
}

std::unique_ptr<juce::AccessibilityHandler> LinkButton::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(
        *this, juce::AccessibilityRole::hyperlink,
        juce::AccessibilityActions {}.addAction(juce::AccessibilityActionType::press, [this] { triggerClick(); }));
}
} // namespace solstice::ui
