#pragma once

#include "components/HelpModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace solstice::ui
{
/**
 * Native text button. Its parent owns it. Construct, configure, and use it on
 * the JUCE message thread. Configuration cannot fail and writes no disk state.
 * A mouse click does not take keyboard focus, so the focus ring shows only for
 * keyboard use.
 */
class ActionButton : public juce::TextButton, public SettableHelpTarget
{
public:
    /** Visual weight of the button. */
    enum class Variant
    {
        Primary,
        Secondary
    };

    /** Copies the strings. The text is also the component ID and the accessibility title. */
    explicit ActionButton(juce::String text, Variant variant = Variant::Primary);

    /** Sets the visual weight and repaints. It cannot fail. */
    void setVariant(Variant variant);
    /** Selects the compact label role and height for buttons inside rows. It cannot fail. */
    void setCompact(bool compact);
    /** Returns the token control height for the current density. It cannot fail. */
    int preferredHeight() const;
    /** Returns the width that fits the label with the token padding. It cannot fail. */
    int preferredWidth(int horizontalPadding) const;
};
} // namespace solstice::ui
