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
    updateTitle();
    repaint();
}

void TextLine::setAccessibleName(juce::String name)
{
    name_ = std::move(name);
    updateTitle();
}

void TextLine::updateTitle()
{
    setTitle(name_.isEmpty() ? text_ : name_);
    setDescription(name_.isEmpty() ? juce::String() : text_);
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
