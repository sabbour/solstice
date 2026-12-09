#pragma once

#include "components/HelpModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace solstice::ui
{
/**
 * A filter or tag chip. The chip shows one short label in a rounded frame. A
 * selected chip has the selected fill and the primary ink.
 *
 * A click, Space, or Return sends the new selected state to the callback. The
 * chip does not change its own state. The owner sends the state with
 * setSelected. A disabled chip sends nothing. The owner sets its help with
 * attachHelp.
 *
 * Its parent owns it. Construct and use it on the JUCE message thread. It
 * writes no disk state and cannot fail. Allocation can throw an exception.
 */
class Chip final : public juce::Button, public SettableHelpTarget
{
public:
    /** Copies the label. The label is also the button text and the accessibility title. */
    explicit Chip(juce::String label);

    /** Shows the selected state without a callback. */
    void setSelected(bool selected);
    /** Returns the state that the owner set. */
    bool isSelected() const noexcept { return getToggleState(); }
    /** Sets the one callback. It gets the requested state. An empty callback drops each request. */
    void setSelectCallback(std::function<void(bool)> callback);
    /** Returns the width that fits the label with the token padding. It cannot fail. */
    int preferredWidth() const;

    /** Draws the chip. JUCE calls it on the message thread. */
    void paintButton(juce::Graphics&, bool isMouseOver, bool isButtonDown) override;
    /** Sends the requested state. JUCE calls it on the message thread. */
    void clicked() override;

private:
    std::function<void(bool)> callback_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Chip)
};
} // namespace solstice::ui
