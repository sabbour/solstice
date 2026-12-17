#pragma once

#include "theme/Tokens.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace solstice::ui
{
/**
 * One line of read-only text in a token type role. Its parent owns it.
 * Construct, update, and paint it on the JUCE message thread. It cannot fail
 * and writes no disk state.
 */
class TextLine : public juce::Component
{
public:
    /** Copies the role. The text is empty. */
    explicit TextLine(const tokens::TypeRole& role,
                      juce::Justification justification = juce::Justification::centredLeft);

    /** Replaces the text and repaints. Without an accessible name, the text is also the accessibility title. */
    void setText(juce::String text);
    /**
     * Gives the line a fixed accessible name, for example "Version". The name
     * becomes the accessibility title, and the text becomes the description.
     * An empty name makes the text the title again.
     */
    void setAccessibleName(juce::String name);
    /**
     * Lets long text wrap at word breaks to this number of lines. The default
     * is one line. Text that does not fit ends with an ellipsis. Values less
     * than one are one.
     */
    void setMaximumLines(int lines);
    /** Returns the current text. */
    const juce::String& getText() const;

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread. It returns a static text handler. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    tokens::TypeRole role_;
    juce::Justification justification_;
    juce::String text_;
    juce::String name_;
    int maximumLines_ { 1 };

    void updateTitle();
};
} // namespace solstice::ui
