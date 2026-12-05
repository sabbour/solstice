#include "components/StatusBadge.h"

#include "theme/SolsticeTheme.h"

namespace solstice::ui
{
StatusBadge::StatusBadge()
{
    setInterceptsMouseClicks(false, false);
}

void StatusBadge::setStatus(juce::String text, StatusTone tone)
{
    text_ = std::move(text);
    tone_ = tone;
    setTitle(text_);
    repaint();
}

int StatusBadge::textOffset()
{
    // The text starts after the dot diameter and the standard small gap.
    return static_cast<int>(tokens::size::statusDot) + tokens::space::sm;
}

void StatusBadge::paint(juce::Graphics& graphics)
{
    const auto bounds = getLocalBounds();
    drawStatusDot(graphics,
                  { tokens::size::statusDot * 0.5f, static_cast<float>(bounds.getCentreY()) },
                  tone_);
    drawText(graphics, text_, bounds.withTrimmedLeft(textOffset()), tokens::type::detail);
}

std::unique_ptr<juce::AccessibilityHandler> StatusBadge::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::staticText);
}
} // namespace solstice::ui
