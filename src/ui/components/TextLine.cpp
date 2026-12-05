#include "components/TextLine.h"

#include "theme/SolsticeTheme.h"

namespace solstice::ui
{
TextLine::TextLine(const tokens::TypeRole& role, juce::Justification justification)
    : role_(role),
      justification_(justification)
{
    // Static text must not intercept input from a surrounding row or tile.
    setInterceptsMouseClicks(false, false);
}

void TextLine::setText(juce::String text)
{
    text_ = std::move(text);
    setTitle(text_);
    repaint();
}

const juce::String& TextLine::getText() const
{
    return text_;
}

void TextLine::paint(juce::Graphics& graphics)
{
    drawText(graphics, text_, getLocalBounds(), role_, justification_);
}

std::unique_ptr<juce::AccessibilityHandler> TextLine::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::staticText);
}
} // namespace solstice::ui
