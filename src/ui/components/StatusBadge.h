#pragma once

#include "components/HelpModel.h"
#include "theme/Tokens.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace solstice::ui
{
/**
 * One status line: a tone dot and plain text. Its parent owns it. Construct,
 * update, and paint it on the JUCE message thread. It cannot fail and writes
 * no disk state.
 */
class StatusBadge : public juce::Component, public juce::SettableTooltipClient, public SettableHelpTarget
{
public:
    /** Construction cannot fail. */
    StatusBadge();

    /** Replaces the text and tone and repaints. The text is also the accessibility title. */
    void setStatus(juce::String text, StatusTone tone);
    /** Returns the text. */
    const juce::String& text() const noexcept { return text_; }
    /** Returns the tone. */
    StatusTone tone() const noexcept { return tone_; }
    /**
     * Sets the hover tooltip and the accessibility help text. A badge with a
     * tooltip receives the mouse, so the tooltip window can find it. An empty
     * text removes the tooltip. It cannot fail.
     */
    void setTooltip(const juce::String& tooltip) override;
    /** Returns the width that fits the dot and the text. It cannot fail. */
    int preferredWidth() const;
    /** Returns the text start from the left edge of the dot. */
    static int textOffset();

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread. It returns a static text handler. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    juce::String text_;
    StatusTone tone_ { StatusTone::Caption };
};
} // namespace solstice::ui
