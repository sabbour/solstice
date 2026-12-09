#pragma once

#include "components/HelpModel.h"
#include "theme/SolsticeTheme.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace solstice::ui
{
/**
 * A text link, for example "Licenses". It shows its text underlined in
 * primary ink. A click, Return, or Space runs onClick. The owner opens the
 * link target. The button never opens a browser itself. Its accessibility
 * role is a hyperlink.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. It cannot fail and writes no disk state.
 */
class LinkButton final : public juce::Button, public SettableHelpTarget
{
public:
    /** Copies the text and the type role. The text is the accessible name. */
    LinkButton(juce::String text, const tokens::TypeRole& role);

    /** Returns the width that fits the text. */
    int preferredWidth() const;

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paintButton(juce::Graphics&, bool isMouseOver, bool isButtonDown) override;
    /** JUCE calls this method on the message thread. It returns a hyperlink handler. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    tokens::TypeRole role_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LinkButton)
};
} // namespace solstice::ui
