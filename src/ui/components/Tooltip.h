#pragma once

#include "components/ControlModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace solstice::ui
{
/**
 * Returns the tooltip text of a value primitive: the label, the value, and the
 * unit. An invalid model adds its error text on a second line. Any thread can
 * call it. It cannot fail.
 */
juce::String tooltipText(const ControlModel& model, const juce::String& valueText);

/**
 * Static tooltip bubble. It draws text with the look and feel tooltip style,
 * the same style that juce::TooltipWindow uses on hover. Its parent owns it.
 * Construct, update, and paint it on the JUCE message thread. It cannot fail
 * and writes no disk state.
 */
class Tooltip : public juce::Component
{
public:
    /** Construction cannot fail. */
    Tooltip();

    /** Replaces the text and repaints. The text is also the accessibility title. */
    void setText(juce::String text);
    /** Returns the bubble size for the text, with the token maximum width. */
    juce::Rectangle<int> preferredBounds();

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread. It returns a tooltip handler. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    juce::String text_;
};
} // namespace solstice::ui
