#pragma once

#include "components/ValueControl.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace solstice::ui
{
/**
 * Rotary value control. It shows a knob, one text line, and the error text.
 * The line shows the label. While the user points at, drags, or focuses the
 * knob, the line shows the value. A click grabs the knob and keeps the value.
 * A vertical drag changes the value. A drag of tokens::size::knobDragTravel
 * px in the knob coordinates covers the full range at each canvas scale.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. It sends Preview during a drag and one Commit on release. Escape
 * during a drag sends Cancel. A double-click or Delete sends Reset. The arrow
 * keys and each wheel step send Commit. A disabled, read-only, or busy model
 * sends no event. It does not store the committed value. The owner sends a
 * new model. It cannot fail and writes no disk state.
 */
class Knob final : public juce::Component, public juce::SettableTooltipClient
{
public:
    /** Construction cannot fail. */
    Knob();

    /** Shows a model. The model ID is the component ID. The label is the accessible title. */
    void setModel(ControlModel model);
    /** Returns the last model. */
    const ControlModel& model() const noexcept { return control_.model(); }
    /** Sets the one callback for all events. */
    void setEventCallback(ControlEventCallback callback);
    /** Returns the height for the current model. */
    int preferredHeight() const;
    /** Returns true if the text line shows the value in place of the label. */
    bool showsValue() const;

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Repaints, so the value replaces the label. JUCE calls it on the message thread. */
    void mouseEnter(const juce::MouseEvent&) override;
    /** Repaints, so the label shows again. JUCE calls it on the message thread. */
    void mouseExit(const juce::MouseEvent&) override;
    /** A double-click on the control sends Reset. JUCE calls it on the message thread. */
    void mouseDoubleClick(const juce::MouseEvent&) override;
    /**
     * One wheel step sends Commit with the arrow-key step: coarseStep of the
     * model, or 1/10 of it with Shift. A knob that refuses input passes the
     * wheel to its parent. JUCE calls it on the message thread.
     */
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    /** Handles the value keys. JUCE and the inner slider call it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;
    /** Repaints when the inner slider gets or loses focus. JUCE calls it on the message thread. */
    void focusOfChildComponentChanged(FocusChangeType) override;
    /** JUCE calls this method on the message thread. The inner slider holds the accessible value. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    int diameter() const;

    ValueControl control_;
    juce::Slider slider_;
    SliderBinding binding_ { slider_, control_, *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Knob)
};
} // namespace solstice::ui
