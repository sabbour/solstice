#pragma once

#include "components/ValueControl.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace solstice::ui
{
/**
 * Vertical linear value control. It shows the value, a vertical track, the
 * label, and the error text. A bipolar range fills from zero. These are the
 * Equator2 fader gestures:
 *
 * - A click, a double-click, and an Alt+click keep the value.
 * - A vertical drag changes the value by the drag distance, not the start
 *   point. A drag of tokens::size::faderDragTravel px in the fader
 *   coordinates covers the full range at each canvas scale. Shift+drag has
 *   the same rate.
 * - Ctrl+drag hides the pointer and changes the value by the drag speed, for
 *   fine steps.
 * - One wheel notch moves tokens::size::faderWheelStep of the range, with or
 *   without Shift or Ctrl.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. It sends Preview during a drag and one Commit on release. Escape
 * during a drag sends Cancel. Delete sends Reset. The arrow keys and each
 * wheel notch send Commit. A disabled, read-only, or busy model sends no
 * event. It does not store the committed value. The owner sends a new model.
 * It cannot fail and writes no disk state.
 */
class VerticalSlider final : public juce::Component, public juce::SettableTooltipClient, public HelpTarget
{
public:
    /** Construction cannot fail. */
    VerticalSlider();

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
    /**
     * One wheel notch sends Commit with faderWheelStep of the range. A fader
     * that refuses input passes the wheel to its parent. JUCE calls it on the
     * message thread.
     */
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

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VerticalSlider)
};
} // namespace solstice::ui
