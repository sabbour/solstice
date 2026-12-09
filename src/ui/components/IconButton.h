#pragma once

#include "components/HelpModel.h"
#include "components/WorkflowModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace solstice::ui
{
/**
 * Native button that shows one fixed SVG icon. The model label is the
 * accessible name and the tooltip. A click, Return, or Space sends one Press
 * event. A busy button shows a spinner arc in place of the icon.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. A disabled or busy model sends no event. It cannot fail and writes
 * no disk state.
 */
class IconButton final : public juce::Button, public SettableHelpTarget
{
public:
    /** Construction cannot fail. */
    IconButton();

    /** Shows a model. The model ID is the component ID. */
    void setModel(IconButtonModel model);
    /** Returns the last model. */
    const IconButtonModel& model() const noexcept { return model_; }
    /** Sets the one callback for Press events. An empty callback drops each event. */
    void setEventCallback(ItemEventCallback callback);
    /** Returns the square size for the current model: the control height, or the compact height. */
    int preferredSize() const;
    /** Returns preferredSize. The gallery uses this name for every primitive. */
    int preferredHeight() const { return preferredSize(); }
    /** Sends Press if the model accepts input. */
    void press();

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paintButton(juce::Graphics&, bool isMouseOver, bool isButtonDown) override;
    /** JUCE calls this method on the message thread after a mouse click. */
    void clicked() override;
    /** Handles Return and Space. JUCE calls it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;

private:
    bool acceptsInput() const noexcept;

    IconButtonModel model_;
    ItemEventCallback callback_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(IconButton)
};
} // namespace solstice::ui
