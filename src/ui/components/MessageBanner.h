#pragma once

#include "theme/Tokens.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace solstice::ui
{
/**
 * Message frame with a tone dot, text, and one trailing control.
 * Its parent owns it and the trailing control. Construct and use it on the
 * JUCE message thread. It cannot fail and writes no disk state.
 */
class MessageBanner : public juce::Component
{
public:
    /** Construction cannot fail. */
    MessageBanner();

    /** Replaces the text and tone and repaints. The text is also the accessibility title. */
    void setMessage(juce::String text, StatusTone tone);
    /**
     * Shows a control at the right end, or no control for nullptr. The caller
     * keeps ownership. The control must stay alive while the banner shows it.
     */
    void setTrailing(juce::Component* trailing, int width);
    /** Returns the banner height. */
    static int preferredHeight();
    /** Returns the height for all lines at this width. Use on the message thread. */
    int wrappedHeight(int width) const;

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** JUCE calls this method on the message thread. It returns a group handler. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    juce::TextLayout wrappedText(int width) const;
    juce::String text_;
    StatusTone tone_ { StatusTone::Caption };
    juce::Component::SafePointer<juce::Component> trailing_;
    int trailingWidth_ { 0 };
};
} // namespace solstice::ui
