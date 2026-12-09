#pragma once

#include "components/ControlModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <optional>
#include <vector>

namespace solstice::ui
{
/**
 * Returns the tooltip text of a value primitive: the label, the value, and the
 * unit. An invalid model adds its error text on a second line. Any thread can
 * call it. It cannot fail.
 */
juce::String tooltipText(const ControlModel& model, const juce::String& valueText);

/**
 * Returns the bounds of a tooltip bubble of a size next to its anchor. It
 * tries below, above, right of, and left of the anchor, in that order. A
 * position must be inside the area and must not intersect the anchor or a
 * rectangle in avoid. It returns nothing if no position fits. All values use
 * one coordinate space. Any thread can call it. It cannot fail.
 */
std::optional<juce::Rectangle<int>> placeTooltip(juce::Point<int> size,
                                                 juce::Rectangle<int> anchor,
                                                 juce::Rectangle<int> area,
                                                 const std::vector<juce::Rectangle<int>>& avoid);

/**
 * Tooltip bubble. It draws text with the look and feel tooltip style and
 * wraps it at tokens::size::tooltipMaxWidth. AppShell owns one bubble on the
 * canvas for hover and focus tooltips. The gallery shows static bubbles. The
 * bubble takes no clicks and no keyboard focus. It is not in the
 * accessibility tree, because the control description already has the same
 * text. Construct, update, and paint it on the JUCE message thread. It cannot
 * fail and writes no disk state.
 */
class Tooltip : public juce::Component
{
public:
    /** Construction cannot fail. */
    Tooltip();

    /** Replaces the text and repaints. */
    void setText(juce::String text);
    /** Returns the text. */
    const juce::String& text() const noexcept { return text_; }
    /** Returns the bubble size for the text, with the token maximum width. */
    juce::Rectangle<int> preferredBounds();

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;

private:
    juce::String text_;
};
} // namespace solstice::ui
