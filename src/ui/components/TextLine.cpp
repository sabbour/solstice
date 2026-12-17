#include "components/TextLine.h"

#include "theme/SolsticeTheme.h"

#include <algorithm>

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

void TextLine::setMaximumLines(int lines)
{
    maximumLines_ = std::max(1, lines);
    repaint();
}

const juce::String& TextLine::getText() const
{
    return text_;
}

void TextLine::paint(juce::Graphics& graphics)
{
    if (maximumLines_ == 1)
    {
        drawText(graphics, text_, getLocalBounds(), role_, justification_);
        return;
    }
    graphics.setFont(font(role_));
    graphics.setColour(colour(role_.colour));
    // A horizontal scale of 1 keeps the type size. Text that does not fit gets an ellipsis.
    graphics.drawFittedText(text_, getLocalBounds(), justification_, maximumLines_, 1.0f);
}

std::unique_ptr<juce::AccessibilityHandler> TextLine::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::staticText);
}
} // namespace solstice::ui
