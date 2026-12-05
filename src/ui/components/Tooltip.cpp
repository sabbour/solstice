#include "components/Tooltip.h"

namespace solstice::ui
{
juce::String tooltipText(const ControlModel& model, const juce::String& valueText)
{
    auto text = model.label + ": " + valueText;

    if (model.unit.isNotEmpty())
        text << " " << model.unit;

    // The error goes on a second line, so the value stays on the first line.
    if (model.invalid && model.errorText.isNotEmpty())
        text << "\n" << model.errorText;

    return text;
}

Tooltip::Tooltip()
{
    // A static bubble must not block the mouse for the controls under it.
    setInterceptsMouseClicks(false, false);
}

void Tooltip::setText(juce::String text)
{
    text_ = std::move(text);
    setTitle(text_);
    repaint();
}

juce::Rectangle<int> Tooltip::preferredBounds()
{
    const auto unbounded = juce::Rectangle<int>(0, 0, std::numeric_limits<int>::max() / 4, std::numeric_limits<int>::max() / 4);
    // getTooltipBounds also puts the bubble near the mouse. This method uses only its size.
    return getLookAndFeel().getTooltipBounds(text_, {}, unbounded).withPosition(0, 0);
}

void Tooltip::paint(juce::Graphics& graphics)
{
    // juce::TooltipWindow uses the same method, so a static bubble and a hover tooltip look the same.
    getLookAndFeel().drawTooltip(graphics, text_, getWidth(), getHeight());
}

std::unique_ptr<juce::AccessibilityHandler> Tooltip::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::tooltip);
}
} // namespace solstice::ui
