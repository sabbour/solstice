#pragma once

#include "components/ValueControl.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace solstice::ui
{
/**
 * Discrete value control in a drop-down list. The value is the model minimum
 * plus the option index. It shows the label, the selected option, and the
 * error text. A list selection sends Commit. The arrow keys move the
 * selection and send Commit. Return opens the list. Delete sends Reset.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. A disabled, read-only, or busy model sends no event. It does not
 * store the committed value. The owner sends a new model. It cannot fail and
 * writes no disk state.
 */
class ComboBox final : public juce::Component, public juce::SettableTooltipClient
{
public:
    /** Construction cannot fail. */
    ComboBox();

    /** Shows a model. The model ID is the component ID. The label is the accessible title. */
    void setModel(ControlModel model);
    /** Sets the option labels. If the list is empty, each item shows its integer value. */
    void setOptions(juce::StringArray options);
    /** Returns the last model. */
    const ControlModel& model() const noexcept { return control_.model(); }
    /** Sets the one callback for all events. */
    void setEventCallback(ControlEventCallback callback);
    /** Returns the height for the current model. */
    int preferredHeight() const;

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Handles the value keys. JUCE and the inner box call it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;
    /** JUCE calls this method on the message thread. The inner box holds the accessible value. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    int optionCount() const;
    int selectedIndex() const;
    void rebuildItems();
    void sync();

    ValueControl control_;
    juce::StringArray options_;
    juce::ComboBox box_;
    KeyForwarder keys_ { box_, *this };

    HoverRepaint hover_ { *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ComboBox)
};
} // namespace solstice::ui
