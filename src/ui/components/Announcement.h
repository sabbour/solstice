#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>

namespace solstice::ui
{
/**
 * Makes an accessibility handler that reads the state of a structural control
 * as text, for example "Env 1 to Osc 2, 0.45". Screen readers can read the
 * text. They cannot set it. The control changes its state with its own keys.
 *
 * The target owns the handler. The text function must stay valid while the
 * target lives. Call it on the JUCE message thread. It cannot fail.
 */
std::unique_ptr<juce::AccessibilityHandler> makeAnnouncedHandler(juce::Component& target,
                                                                 juce::AccessibilityRole role,
                                                                 std::function<juce::String()> text);

/**
 * Tells screen readers that the state text of the target changed. If the
 * target has no accessibility handler, the call does nothing. Call it on the
 * JUCE message thread. It cannot fail.
 */
void announceStateChange(juce::Component& target);
} // namespace solstice::ui
