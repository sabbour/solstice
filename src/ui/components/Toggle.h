#pragma once

#include "components/ValueControl.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace solstice::ui
{
/**
 * Two-state value control. It shows a switch, the label at its right, and
 * the error text. The value is on when it is at or above the middle of the
 * range. A click, Space, or Return sends Commit with the other end of the
 * range. Delete sends Reset.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. A disabled, read-only, or busy model sends no event. It does not
 * store the committed value. The owner sends a new model. It cannot fail and
 * writes no disk state.
 */
class Toggle : public juce::Component, public juce::SettableTooltipClient, public HelpTarget
{
public:
    /** Shape of the two-state control. */
    enum class Style
    {
        Switch,
        Checkbox
    };

    /** Construction cannot fail. */
    explicit Toggle(Style style = Style::Switch);

    /** Shows a model. The model ID is the component ID. The label is the accessible title. */
    void setModel(ControlModel model);
    /** Returns the last model. */
    const ControlModel& model() const noexcept { return control_.model(); }
    /** Sets the one callback for all events. */
    void setEventCallback(ControlEventCallback callback);
    /** Returns true if the model value is on. */
    bool isOn() const;
    /** Returns the height for the current model. */
    int preferredHeight() const;

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** A click on the label toggles the value. JUCE calls it on the message thread. */
    void mouseUp(const juce::MouseEvent&) override;
    /** Handles Space, Return, Delete, and Backspace. JUCE and the inner button call it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;
    /** JUCE calls this method on the message thread. The inner button holds the accessible state. A disabled control gives its help here (see makePrimitiveAccessibility). */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    /** Returns the help of the model with the current value text. Call it on the JUCE message thread. It sends no event. */
    std::optional<HelpModel> helpModel() const override;

private:
    void toggle();
    void sync();
    juce::String valueText() const;
    int rowHeight() const;

    Style style_;
    ValueControl control_;
    juce::ToggleButton button_;
    KeyForwarder keys_ { button_, *this };

    HoverRepaint hover_ { *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Toggle)
};

} // namespace solstice::ui
