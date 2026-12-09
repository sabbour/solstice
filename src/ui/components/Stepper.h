#pragma once

#include "components/ValueControl.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>

namespace solstice::ui
{
/**
 * Integer value control with decrease and increase buttons. It shows the
 * label, the buttons around the value and unit, and the error text. A button
 * click or an arrow key steps the value by 1 and sends Commit. A double-click
 * on the value or Delete sends Reset. A read-only model shows only the value
 * well, with no buttons.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. A disabled, read-only, or busy model sends no event. It does not
 * store the committed value. The owner sends a new model. It cannot fail and
 * writes no disk state.
 */
class Stepper final : public juce::Component, public juce::SettableTooltipClient, public HelpTarget
{
public:
    /** Construction cannot fail. */
    Stepper();
    /** Destruction cannot fail. */
    ~Stepper() override;

    /** Shows a model. The model ID is the component ID. The label is the accessible title. */
    void setModel(ControlModel model);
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
    /** Handles the value keys. JUCE and the inner row call it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;
    /** JUCE calls this method on the message thread. The inner row holds the accessible value. A disabled control gives its help here (see makePrimitiveAccessibility). */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    /** Returns the help of the model with the current value text. Call it on the JUCE message thread. It sends no event. */
    std::optional<HelpModel> helpModel() const override;

private:
    class Row;

    juce::String valueText() const;
    void stepBy(double delta);
    void sync();

    ValueControl control_;
    std::unique_ptr<Row> row_;
    std::unique_ptr<KeyForwarder> keys_;

    HoverRepaint hover_ { *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Stepper)
};
} // namespace solstice::ui
