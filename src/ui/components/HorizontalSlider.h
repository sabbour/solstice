#pragma once

#include "components/ValueControl.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace solstice::ui
{
/**
 * Horizontal linear value control. It shows the label and the value on one
 * line, the track under them, and the error text. A bipolar range fills from zero.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. It sends Preview during a drag and one Commit on release. Escape
 * during a drag sends Cancel. A double-click or Delete sends Reset. The arrow
 * keys send Commit. A disabled, read-only, or busy model sends no event. It
 * does not store the committed value. The owner sends a new model. It cannot
 * fail and writes no disk state.
 */
class HorizontalSlider final : public juce::Component, public juce::SettableTooltipClient, public HelpTarget
{
public:
    /** Construction cannot fail. */
    HorizontalSlider();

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
    /** A double-click on the control sends Reset. JUCE calls it on the message thread. */
    void mouseDoubleClick(const juce::MouseEvent&) override;
    /** Passes a wheel event to the parent unless the inner control sent it. JUCE calls it on the message thread. */
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    /** Handles the value keys. JUCE and the inner slider call it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;
    /** JUCE calls this method on the message thread. The inner slider holds the accessible value. A disabled control gives its help here (see makePrimitiveAccessibility). */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    /** Returns the help of the model with the current value text. Call it on the JUCE message thread. It sends no event. */
    std::optional<HelpModel> helpModel() const override;

private:
    ValueControl control_;
    juce::Slider slider_;
    SliderBinding binding_ { slider_, control_, *this };

    HoverRepaint hover_ { *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(HorizontalSlider)
};
} // namespace solstice::ui
