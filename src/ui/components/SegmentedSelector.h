#pragma once

#include "components/ValueControl.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>

namespace solstice::ui
{
/**
 * Discrete value control with one segment for each option. The value is the
 * model minimum plus the option index. It shows the label, the segments, and
 * the error text. A click on a segment sends Commit. The arrow keys move the
 * selection and send Commit. Delete sends Reset.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. A disabled, read-only, or busy model sends no event. It does not
 * store the committed value. The owner sends a new model. It cannot fail and
 * writes no disk state.
 */
class SegmentedSelector final : public juce::Component, public juce::SettableTooltipClient, public HelpTarget
{
public:
    /** Construction cannot fail. */
    SegmentedSelector();
    /** Destruction cannot fail. */
    ~SegmentedSelector() override;

    /** Shows a model. The model ID is the component ID. The label is the accessible title. */
    void setModel(ControlModel model);
    /** Sets the option labels. If the list is empty, each segment shows its integer value. */
    void setOptions(juce::StringArray options);
    /** Keeps focus on a playing surface during clicks. Tab still enters the strip. */
    void keepFocusOnClick();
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
    /** Handles the value keys. JUCE and the segment strip call it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;
    /** JUCE calls this method on the message thread. The segment strip holds the accessible value. A disabled control gives its help here (see makePrimitiveAccessibility). */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    /** Returns the help of the model with the current value text. Call it on the JUCE message thread. It sends no event. */
    std::optional<HelpModel> helpModel() const override;

private:
    class Strip;

    int optionCount() const;
    int selectedIndex() const;
    juce::String optionText(int index) const;
    void select(int index);
    void sync();

    ValueControl control_;
    juce::StringArray options_;
    std::unique_ptr<Strip> strip_;
    std::unique_ptr<KeyForwarder> keys_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SegmentedSelector)
};
} // namespace solstice::ui
