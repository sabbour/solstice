#include "components/Tooltip.h"

namespace solstice::ui
{
juce::String tooltipText(const ControlModel& model, const juce::String& valueText)
{
    auto text = model.label + ": " + valueText;

    if (model.unit.isNotEmpty())
        text << " " << model.unit;

    if (model.invalid && model.errorText.isNotEmpty())
        text << "\n" << model.errorText;

    return text;
}

Tooltip::Tooltip()
{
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
    return getLookAndFeel().getTooltipBounds(text_, {}, unbounded).withPosition(0, 0);
}

void Tooltip::paint(juce::Graphics& graphics)
{
    getLookAndFeel().drawTooltip(graphics, text_, getWidth(), getHeight());
}

std::unique_ptr<juce::AccessibilityHandler> Tooltip::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::tooltip);
}
} // namespace solstice::ui
